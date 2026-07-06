#include "ximea_camera.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>

#include <opencv2/core.hpp>
#include <opencv2/imgcodecs.hpp>
#include <opencv2/imgproc.hpp>

namespace
{

void require(XI_RETURN rc, const char* what)
{
  if (rc != XI_OK)
  {
    throw std::runtime_error(std::string("xiAPI error ") + std::to_string(rc) +
                             " at " + what);
  }
}

int roundDownTo(int value, int increment)
{
  return (increment > 1) ? value - value % increment : value;
}

}  // namespace

void XimeaCamera::open(const XimeaConfig& cfg)
{
  if (cfg.serial.empty())
  {
    require(xiOpenDevice(0, &_cam), "xiOpenDevice");
  }
  else
  {
    require(xiOpenDeviceBy(XI_OPEN_BY_SN, cfg.serial.c_str(), &_cam),
            "xiOpenDeviceBy(SN)");
  }

  char buf[256] = {0};
  xiGetParamString(_cam, XI_PRM_DEVICE_NAME, buf, sizeof(buf));
  _name = buf;
  std::memset(buf, 0, sizeof(buf));
  xiGetParamString(_cam, XI_PRM_DEVICE_SN, buf, sizeof(buf));
  _serial = buf;

  require(xiSetParamInt(_cam, XI_PRM_IMAGE_DATA_FORMAT, XI_MONO8), "format");

  // Downsampling before the ROI — ROI coordinates are in downsampled pixels.
  if (cfg.binning_vertical > 1)
  {
    const XI_RETURN rc =
        xiSetParamInt(_cam, XI_PRM_BINNING_VERTICAL, cfg.binning_vertical);
    if (rc != XI_OK)
    {
      std::fprintf(stderr,
                   "[ximea] vertical binning %dx not accepted (error %d)\n",
                   cfg.binning_vertical, rc);
    }
  }
  if (cfg.decimation_horizontal > 1)
  {
    const XI_RETURN rc = xiSetParamInt(_cam, XI_PRM_DECIMATION_HORIZONTAL,
                                       cfg.decimation_horizontal);
    if (rc != XI_OK)
    {
      std::fprintf(stderr,
                   "[ximea] horizontal decimation %dx not accepted (error %d)\n",
                   cfg.decimation_horizontal, rc);
    }
  }

  // ROI: width/height first, then offsets (offsets depend on remaining space).
  // Everything is rounded down to the camera's allowed increments.
  int maxW = 0, maxH = 0, incW = 1, incH = 1, incX = 1, incY = 1;
  xiGetParamInt(_cam, XI_PRM_WIDTH XI_PRM_INFO_MAX, &maxW);
  xiGetParamInt(_cam, XI_PRM_HEIGHT XI_PRM_INFO_MAX, &maxH);
  xiGetParamInt(_cam, XI_PRM_WIDTH XI_PRM_INFO_INCREMENT, &incW);
  xiGetParamInt(_cam, XI_PRM_HEIGHT XI_PRM_INFO_INCREMENT, &incH);
  xiGetParamInt(_cam, XI_PRM_OFFSET_X XI_PRM_INFO_INCREMENT, &incX);
  xiGetParamInt(_cam, XI_PRM_OFFSET_Y XI_PRM_INFO_INCREMENT, &incY);

  const int w = roundDownTo(std::min(cfg.roi.width, maxW), incW);
  const int h = roundDownTo(std::min(cfg.roi.height, maxH), incH);
  require(xiSetParamInt(_cam, XI_PRM_WIDTH, w), "roi width");
  require(xiSetParamInt(_cam, XI_PRM_HEIGHT, h), "roi height");

  const int offX = cfg.roi.center ? roundDownTo((maxW - w) / 2, incX)
                                  : roundDownTo(cfg.roi.offset_x, incX);
  const int offY = cfg.roi.center ? roundDownTo((maxH - h) / 2, incY)
                                  : roundDownTo(cfg.roi.offset_y, incY);
  require(xiSetParamInt(_cam, XI_PRM_OFFSET_X, offX), "roi offset_x");
  require(xiSetParamInt(_cam, XI_PRM_OFFSET_Y, offY), "roi offset_y");

  xiGetParamInt(_cam, XI_PRM_WIDTH, &_width);
  xiGetParamInt(_cam, XI_PRM_HEIGHT, &_height);

  require(xiSetParamInt(_cam, XI_PRM_EXPOSURE, cfg.exposure_us), "exposure");
  xiSetParamFloat(_cam, XI_PRM_GAIN, cfg.gain_db);

  // Fixed frame rate mode; clamp the requested rate to what the ROI allows.
  if (xiSetParamInt(_cam, XI_PRM_ACQ_TIMING_MODE,
                    XI_ACQ_TIMING_MODE_FRAME_RATE) != XI_OK)
  {
    require(xiSetParamInt(_cam, XI_PRM_ACQ_TIMING_MODE,
                          XI_ACQ_TIMING_MODE_FRAME_RATE_LIMIT),
            "acq timing mode");
  }

  float maxFps = 0.0f;
  require(xiGetParamFloat(_cam, XI_PRM_FRAMERATE XI_PRM_INFO_MAX, &maxFps),
          "framerate max");
  std::printf("[ximea] maximum frame rate for this geometry/exposure: %.1f fps\n",
              maxFps);
  float fps = static_cast<float>(cfg.framerate);
  if (fps > maxFps)
  {
    std::printf("[ximea] requested %.0f fps — clamping to %.1f fps\n", fps,
                maxFps);
    fps = maxFps;
  }
  require(xiSetParamFloat(_cam, XI_PRM_FRAMERATE, fps), "framerate");
  float actual = fps;
  xiGetParamFloat(_cam, XI_PRM_FRAMERATE, &actual);
  _actualFps = actual;

  std::printf("[ximea] %s  serial %s  ROI %dx%d @ (%d,%d)  %.0f fps  exp %d us\n",
              _name.c_str(), _serial.c_str(), _width, _height, offX, offY,
              _actualFps, cfg.exposure_us);
}

void XimeaCamera::start(RingBuffer& ring, SharedState& state)
{
  require(xiStartAcquisition(_cam), "xiStartAcquisition");
  _running = true;
  _thread = std::thread(&XimeaCamera::acquisitionLoop, this, &ring, &state);
}

void XimeaCamera::acquisitionLoop(RingBuffer* ring, SharedState* state)
{
  XI_IMG img;
  std::memset(&img, 0, sizeof(img));
  img.size = sizeof(XI_IMG);

  const std::size_t expected = ring->frameBytes();

  char text[96];
  std::vector<std::uint8_t> jpeg;
  double nextPreview = 0.0;
  std::size_t nFrames = 0;
  double fpsWindowStart = nowSec();
  double measuredFps = 0.0;

  while (_running)
  {
    if (xiGetImage(_cam, 500, &img) != XI_OK)
    {
      continue;  // timeout — keep trying while running
    }
    if (static_cast<std::size_t>(img.width) * img.height != expected)
    {
      continue;  // unexpected geometry, skip
    }
    const double t = nowSec();
    ring->push(static_cast<const std::uint8_t*>(img.bp), t);

    ++nFrames;
    if (t - fpsWindowStart >= 1.0)
    {
      measuredFps = nFrames / (t - fpsWindowStart);
      nFrames = 0;
      fpsWindowStart = t;
    }

    // Web preview at ~25 fps — full acquisition rate stays in the ring only.
    if (t >= nextPreview)
    {
      nextPreview = t + 0.04;
      const cv::Mat gray(img.height, img.width, CV_8UC1, img.bp);
      cv::Mat bgr;
      cv::cvtColor(gray, bgr, cv::COLOR_GRAY2BGR);
      std::snprintf(text, sizeof(text), "%dx%d  %.0f fps", img.width,
                    img.height, measuredFps);
      cv::putText(bgr, text, {8, 22}, cv::FONT_HERSHEY_SIMPLEX, 0.55,
                  {0, 0, 0}, 3, cv::LINE_AA);
      cv::putText(bgr, text, {8, 22}, cv::FONT_HERSHEY_SIMPLEX, 0.55,
                  {255, 255, 255}, 1, cv::LINE_AA);
      cv::imencode(".jpg", bgr, jpeg, {cv::IMWRITE_JPEG_QUALITY, 80});
      state->ximeaJpeg.publish(std::move(jpeg));
    }
  }
}

void XimeaCamera::stop()
{
  if (_running.exchange(false) && _thread.joinable())
  {
    _thread.join();
  }
  if (_cam)
  {
    xiStopAcquisition(_cam);
    xiCloseDevice(_cam);
    _cam = nullptr;
  }
}
