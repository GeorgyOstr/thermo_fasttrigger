#pragma once

#include <atomic>
#include <string>
#include <thread>

#include <m3api/xiApi.h>

#include "config.h"
#include "ring_buffer.h"
#include "state.h"

// Continuously acquires frames from the XIMEA camera into a ring buffer.
class XimeaCamera
{
public:
  ~XimeaCamera() { stop(); }

  // Opens and configures the camera. Throws std::runtime_error on failure.
  void open(const XimeaConfig& cfg);

  // Starts the acquisition thread, pushing frames into the ring buffer and
  // publishing a ~25 fps preview to the shared state's JPEG channel.
  void start(RingBuffer& ring, SharedState& state);

  void stop();

  int width() const { return _width; }
  int height() const { return _height; }
  double actualFps() const { return _actualFps; }
  const std::string& name() const { return _name; }
  const std::string& serial() const { return _serial; }

private:
  void acquisitionLoop(RingBuffer* ring, SharedState* state);

  HANDLE _cam = nullptr;
  std::thread _thread;
  std::atomic<bool> _running{false};
  int _width = 0;
  int _height = 0;
  double _actualFps = 0.0;
  std::string _name;
  std::string _serial;
};
