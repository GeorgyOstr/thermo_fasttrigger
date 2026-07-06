// Minimal live IR viewer for the Optris PI 640 using the OTC SDK.
//
// Opens the first (or given) camera, converts each thermal frame to a false
// color image and shows it in an OpenCV window with min/max/center
// temperature overlays.
//
// Usage: ir_viewer [serial]   (no serial = first detected camera)
// Quit:  q / ESC / close the window

#include <atomic>
#include <csignal>
#include <cstdio>
#include <memory>
#include <mutex>
#include <string>

#include <opencv2/highgui.hpp>
#include <opencv2/imgproc.hpp>

#include "otcsdk/IRImager.h"
#include "otcsdk/IRImagerClient.h"
#include "otcsdk/IRImagerFactory.h"
#include "otcsdk/ImageBuilder.h"
#include "otcsdk/Sdk.h"

namespace
{

std::atomic<bool> g_stop{false};

class ViewerClient : public optris::IRImagerClient
{
public:
  ViewerClient()
    : _builder{optris::ColorFormat::BGR, optris::WidthAlignment::OneByte}
  {
    _builder.setTemperatureScalingMode(optris::TemperatureScalingMode::MinMax);
  }

  // Returns a copy of the latest false color frame, or an empty Mat if none
  // arrived yet.
  cv::Mat latestImage(float& centerTemp, float& minTemp, float& maxTemp,
                      cv::Point& minPos, cv::Point& maxPos)
  {
    std::lock_guard<std::mutex> lock(_mutex);
    centerTemp = _centerTemp;
    minTemp = _minTemp;
    maxTemp = _maxTemp;
    minPos = _minPos;
    maxPos = _maxPos;
    return _image.clone();
  }

private:
  void onFrame(const optris::FrameEvent& evt) noexcept override
  {
    // Thermal data is not valid while the shutter flag is initializing.
    if (evt.meta.getFlagState() == optris::FlagState::Initializing)
    {
      return;
    }

    _builder.setThermalFrame(evt.thermalFrame);
    _builder.convertTemperatureToPaletteImage();

    const int w = _builder.getWidth();
    const int h = _builder.getHeight();

    optris::TemperatureRegion minRegion;
    optris::TemperatureRegion maxRegion;
    const bool haveMinMax = _builder.getMinMaxRegions(2, minRegion, maxRegion);

    std::lock_guard<std::mutex> lock(_mutex);
    _image.create(h, w, CV_8UC3);
    _builder.copyImageDataTo(_image.data, static_cast<int>(_image.total() * _image.elemSize()));
    _centerTemp = _builder.getTemperature(w / 2, h / 2);
    if (haveMinMax)
    {
      _minTemp = minRegion.temperature;
      _maxTemp = maxRegion.temperature;
      _minPos = {(minRegion.x1 + minRegion.x2) / 2, (minRegion.y1 + minRegion.y2) / 2};
      _maxPos = {(maxRegion.x1 + maxRegion.x2) / 2, (maxRegion.y1 + maxRegion.y2) / 2};
    }
  }

  optris::ImageBuilder _builder;
  std::mutex _mutex;
  cv::Mat _image;
  float _centerTemp = 0.0f;
  float _minTemp = 0.0f;
  float _maxTemp = 0.0f;
  cv::Point _minPos{0, 0};
  cv::Point _maxPos{0, 0};
};

void drawOverlay(cv::Mat& frame, float centerTemp, float minTemp, float maxTemp,
                 const cv::Point& minPos, const cv::Point& maxPos)
{
  char text[128];
  std::snprintf(text, sizeof(text), "min %.1f C   center %.1f C   max %.1f C",
                minTemp, centerTemp, maxTemp);
  cv::putText(frame, text, {8, 22}, cv::FONT_HERSHEY_SIMPLEX, 0.55,
              {0, 0, 0}, 3, cv::LINE_AA);
  cv::putText(frame, text, {8, 22}, cv::FONT_HERSHEY_SIMPLEX, 0.55,
              {255, 255, 255}, 1, cv::LINE_AA);
  cv::drawMarker(frame, maxPos, {255, 255, 255}, cv::MARKER_CROSS, 14, 2);
  cv::drawMarker(frame, minPos, {0, 0, 0}, cv::MARKER_CROSS, 14, 2);
  const cv::Point center{frame.cols / 2, frame.rows / 2};
  cv::drawMarker(frame, center, {255, 255, 255}, cv::MARKER_TILTED_CROSS, 10, 1);
}

}  // namespace

int main(int argc, char** argv)
{
  optris::Sdk::init(optris::Verbosity::Info, optris::Verbosity::Off, argv[0]);

  unsigned long serial = 0;  // 0 = first compatible camera
  if (argc >= 2)
  {
    serial = std::stoul(argv[1]);
  }

  ViewerClient client;
  std::shared_ptr<optris::IRImager> imager;
  try
  {
    imager = optris::IRImagerFactory::getInstance().create("native");
    imager->addClient(&client);
    imager->connect(serial);
  }
  catch (const optris::SDKException& ex)
  {
    std::fprintf(stderr, "failed to open camera: %s\n", ex.what());
    return 1;
  }

  std::signal(SIGINT, [](int) { g_stop = true; });

  imager->runAsync();

  const std::string window = "Optris PI 640 - IR view (q to quit)";
  cv::namedWindow(window, cv::WINDOW_AUTOSIZE);

  while (!g_stop)
  {
    float centerTemp, minTemp, maxTemp;
    cv::Point minPos, maxPos;
    cv::Mat frame = client.latestImage(centerTemp, minTemp, maxTemp, minPos, maxPos);

    if (!frame.empty())
    {
      drawOverlay(frame, centerTemp, minTemp, maxTemp, minPos, maxPos);
      cv::imshow(window, frame);
    }

    const int key = cv::waitKey(15);
    if (key == 'q' || key == 27 ||
        cv::getWindowProperty(window, cv::WND_PROP_VISIBLE) < 1)
    {
      break;
    }
  }

  imager->stopRunning();
  imager->disconnect();
  return 0;
}
