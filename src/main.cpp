// thermo_fasttrigger — Optris PI 640 thermal trigger for a XIMEA high-speed
// camera. Streams the thermal view to a web page; on a temperature burst the
// ±window around the trigger is saved from the XIMEA ring buffer to disk.

#include <atomic>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <thread>

#include "otcsdk/Sdk.h"

#include "config.h"
#include "recorder.h"
#include "ring_buffer.h"
#include "state.h"
#include "thermal_camera.h"
#include "webserver.h"
#include "ximea_camera.h"

namespace
{
std::atomic<bool> gRun{true};
void onSignal(int) { gRun = false; }
}  // namespace

int main(int argc, char** argv)
{
  std::string configPath = "config.yaml";
  for (int i = 1; i < argc; ++i)
  {
    if (std::strcmp(argv[i], "--config") == 0 && i + 1 < argc)
    {
      configPath = argv[++i];
    }
    else
    {
      std::fprintf(stderr, "usage: %s [--config config.yaml]\n", argv[0]);
      return 1;
    }
  }

  Config cfg;
  try
  {
    cfg = Config::load(configPath);
  }
  catch (const std::exception& e)
  {
    std::fprintf(stderr, "failed to load %s: %s\n", configPath.c_str(),
                 e.what());
    return 1;
  }
  cfg.print();

  std::filesystem::create_directories(cfg.recording.output_dir);

  std::signal(SIGINT, onSignal);
  std::signal(SIGTERM, onSignal);

  optris::Sdk::init(optris::Verbosity::Info, optris::Verbosity::Off, argv[0]);

  SharedState state;
  RingBuffer ring;
  XimeaCamera ximea;

  try
  {
    ximea.open(cfg.ximea);
  }
  catch (const std::exception& e)
  {
    std::fprintf(stderr, "XIMEA: %s\n", e.what());
    return 1;
  }

  const double windowSec =
      cfg.recording.pre_seconds + cfg.recording.post_seconds;
  const std::size_t frames = static_cast<std::size_t>(
      std::ceil(windowSec * ximea.actualFps() * 1.5)) + 16;
  const std::size_t frameBytes =
      static_cast<std::size_t>(ximea.width()) * ximea.height();
  std::printf("[ring] %zu frames x %zu bytes = %.0f MB\n", frames, frameBytes,
              frames * frameBytes / 1048576.0);
  ring.init(frameBytes, frames);
  ximea.start(ring, state);

  Recorder recorder(cfg.recording, cfg.trigger, ring, state, ximea.width(),
                    ximea.height(), ximea.actualFps());
  recorder.start();

  ThermalCamera thermal(cfg.thermal, cfg.trigger, state,
                        [&recorder](double t, float temp, int x, int y) {
                          recorder.trigger(t, temp, x, y);
                        });
  try
  {
    thermal.start();
  }
  catch (const std::exception& e)
  {
    std::fprintf(stderr, "Optris: %s\n", e.what());
    recorder.stop();
    ximea.stop();
    return 1;
  }

  WebServer web(cfg.web, cfg.trigger, cfg.recording, state);
  web.start();

  std::printf("[main] running — Ctrl-C to stop\n");
  while (gRun)
  {
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
  }

  std::printf("\n[main] shutting down\n");
  web.stop();
  thermal.stop();
  recorder.stop();
  ximea.stop();
  return 0;
}
