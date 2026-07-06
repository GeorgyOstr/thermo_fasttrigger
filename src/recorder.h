#pragma once

#include <atomic>
#include <condition_variable>
#include <mutex>
#include <string>
#include <thread>

#include "config.h"
#include "ring_buffer.h"
#include "state.h"

// Waits for triggers and dumps the ±window around them from the ring buffer
// to a video clip plus a metadata JSON.
class Recorder
{
public:
  Recorder(const RecordingConfig& cfg, const TriggerConfig& trig,
           RingBuffer& ring, SharedState& state, int frameWidth,
           int frameHeight, double captureFps);
  ~Recorder() { stop(); }

  void start();
  void stop();

  // Called from the thermal callback. Only acts when the system is armed.
  void trigger(double tSec, float temperature, int x, int y);

private:
  void loop();
  void writeClip(double t0, float temperature, int x, int y);

  RecordingConfig _cfg;
  TriggerConfig _trig;
  RingBuffer& _ring;
  SharedState& _state;
  int _width;
  int _height;
  double _captureFps;

  std::thread _thread;
  std::atomic<bool> _running{false};

  std::mutex _mutex;
  std::condition_variable _cv;
  bool _pending = false;
  double _trigTime = 0.0;
  float _trigTemp = 0.0f;
  int _trigX = 0;
  int _trigY = 0;
};
