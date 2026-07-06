#include "recorder.h"

#include <cmath>
#include <cstdio>
#include <ctime>
#include <fstream>

#include <opencv2/imgproc.hpp>
#include <opencv2/videoio.hpp>

Recorder::Recorder(const RecordingConfig& cfg, const TriggerConfig& trig,
                   RingBuffer& ring, SharedState& state, int frameWidth,
                   int frameHeight, double captureFps)
  : _cfg{cfg}
  , _trig{trig}
  , _ring{ring}
  , _state{state}
  , _width{frameWidth}
  , _height{frameHeight}
  , _captureFps{captureFps}
{
}

void Recorder::start()
{
  _running = true;
  _thread = std::thread(&Recorder::loop, this);
}

void Recorder::stop()
{
  if (_running.exchange(false))
  {
    _cv.notify_all();
    if (_thread.joinable()) _thread.join();
  }
}

void Recorder::trigger(double tSec, float temperature, int x, int y)
{
  // Disarm immediately so back-to-back thermal frames don't retrigger.
  SystemState expected = SystemState::Armed;
  if (!_state.state.compare_exchange_strong(expected, SystemState::Recording))
  {
    return;
  }

  std::printf("[trigger] %.1f C at pixel (%d,%d) — recording\n", temperature,
              x, y);
  {
    std::lock_guard<std::mutex> lock(_mutex);
    _pending = true;
    _trigTime = tSec;
    _trigTemp = temperature;
    _trigX = x;
    _trigY = y;
  }
  _cv.notify_all();
}

void Recorder::loop()
{
  while (_running)
  {
    double t0;
    float temp;
    int x, y;
    {
      std::unique_lock<std::mutex> lock(_mutex);
      _cv.wait(lock, [this] { return _pending || !_running; });
      if (!_running) return;
      _pending = false;
      t0 = _trigTime;
      temp = _trigTemp;
      x = _trigX;
      y = _trigY;
    }

    // Let the ring buffer fill with the post-trigger part of the window.
    const double waitUntil = t0 + _cfg.post_seconds + 0.15;
    while (_running && nowSec() < waitUntil)
    {
      std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    if (!_running) return;

    _state.state = SystemState::Writing;
    writeClip(t0, temp, x, y);

    _state.state = SystemState::Cooldown;
    const double rearmAt = nowSec() + _trig.cooldown_s;
    while (_running && nowSec() < rearmAt)
    {
      std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    _state.state = SystemState::Armed;
    std::printf("[trigger] re-armed\n");
  }
}

void Recorder::writeClip(double t0, float temperature, int x, int y)
{
  const auto snap =
      _ring.snapshot(t0 - _cfg.pre_seconds, t0 + _cfg.post_seconds);
  if (snap.frames.empty())
  {
    std::fprintf(stderr, "[recorder] no frames in trigger window!\n");
    _state.setLastEvent("trigger but no frames captured");
    return;
  }

  // Wall-clock timestamp for the file name.
  char stamp[32];
  std::time_t now = std::time(nullptr);
  std::strftime(stamp, sizeof(stamp), "%Y-%m-%d_%H-%M-%S",
                std::localtime(&now));
  char base[128];
  std::snprintf(base, sizeof(base), "%s_%.0fC", stamp, temperature);

  const std::string videoPath =
      _cfg.output_dir + "/" + base + ".avi";
  const std::string jsonPath = _cfg.output_dir + "/" + base + ".json";

  const double measuredFps =
      (snap.times.size() > 1)
          ? (snap.times.size() - 1) / (snap.times.back() - snap.times.front())
          : _captureFps;

  cv::VideoWriter writer(videoPath,
                         cv::VideoWriter::fourcc('M', 'J', 'P', 'G'),
                         _cfg.playback_fps, cv::Size(_width, _height), true);
  if (!writer.isOpened())
  {
    std::fprintf(stderr, "[recorder] cannot open %s for writing\n",
                 videoPath.c_str());
    return;
  }

  cv::Mat bgr;
  char overlay[96];
  for (std::size_t i = 0; i < snap.frames.size(); ++i)
  {
    const cv::Mat gray(_height, _width, CV_8UC1,
                       const_cast<std::uint8_t*>(snap.frames[i].data()));
    cv::cvtColor(gray, bgr, cv::COLOR_GRAY2BGR);
    const double rel = (snap.times[i] - t0) * 1000.0;
    std::snprintf(overlay, sizeof(overlay), "%+8.1f ms  frame %zu/%zu", rel,
                  i + 1, snap.frames.size());
    cv::putText(bgr, overlay, {8, _height - 10}, cv::FONT_HERSHEY_SIMPLEX,
                0.45, {0, 0, 0}, 3, cv::LINE_AA);
    cv::putText(bgr, overlay, {8, _height - 10}, cv::FONT_HERSHEY_SIMPLEX,
                0.45, {255, 255, 255}, 1, cv::LINE_AA);
    writer.write(bgr);
  }
  writer.release();

  std::ofstream json(jsonPath);
  json << "{\n"
       << "  \"trigger_time\": \"" << stamp << "\",\n"
       << "  \"trigger_temperature_c\": " << temperature << ",\n"
       << "  \"trigger_pixel\": [" << x << ", " << y << "],\n"
       << "  \"frames\": " << snap.frames.size() << ",\n"
       << "  \"capture_fps_measured\": " << std::round(measuredFps) << ",\n"
       << "  \"pre_seconds\": " << _cfg.pre_seconds << ",\n"
       << "  \"post_seconds\": " << _cfg.post_seconds << ",\n"
       << "  \"playback_fps\": " << _cfg.playback_fps << ",\n"
       << "  \"video\": \"" << base << ".avi\"\n"
       << "}\n";

  char msg[160];
  std::snprintf(msg, sizeof(msg), "%s: %.1f C at (%d,%d), %zu frames @ %.0f fps",
                stamp, temperature, x, y, snap.frames.size(), measuredFps);
  _state.setLastEvent(msg);
  std::printf("[recorder] wrote %s (%zu frames, measured %.0f fps)\n",
              videoPath.c_str(), snap.frames.size(), measuredFps);
}
