#pragma once

#include <chrono>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <vector>

inline double nowSec()
{
  return std::chrono::duration<double>(
             std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

// Preallocated ring buffer of fixed-size video frames with timestamps.
// push() is called by the camera thread; snapshot() copies a time window out
// frame by frame, taking the lock only briefly per frame so acquisition is
// never stalled.
class RingBuffer
{
public:
  struct Snapshot
  {
    std::vector<std::vector<std::uint8_t>> frames;
    std::vector<double> times;
  };

  void init(std::size_t frameBytes, std::size_t capacity)
  {
    _frameBytes = frameBytes;
    _capacity = capacity;
    _data.assign(frameBytes * capacity, 0);
    _times.assign(capacity, -1.0);
    _next = 0;
    _count = 0;
  }

  std::size_t capacity() const { return _capacity; }
  std::size_t frameBytes() const { return _frameBytes; }

  void push(const std::uint8_t* frame, double t)
  {
    std::lock_guard<std::mutex> lock(_mutex);
    std::memcpy(&_data[_next * _frameBytes], frame, _frameBytes);
    _times[_next] = t;
    _next = (_next + 1) % _capacity;
    if (_count < _capacity) ++_count;
  }

  // Copies all frames with timestamp in [t0, t1], oldest first.
  Snapshot snapshot(double t0, double t1)
  {
    Snapshot snap;
    for (std::size_t i = 0; i < _capacity; ++i)
    {
      std::lock_guard<std::mutex> lock(_mutex);
      if (i >= _count) break;
      // oldest frame lives at _next when full, at 0 otherwise
      const std::size_t idx =
          (_count == _capacity) ? (_next + i) % _capacity : i;
      const double t = _times[idx];
      if (t < t0 || t > t1) continue;
      snap.frames.emplace_back(_data.begin() + idx * _frameBytes,
                               _data.begin() + (idx + 1) * _frameBytes);
      snap.times.push_back(t);
    }
    return snap;
  }

private:
  std::mutex _mutex;
  std::vector<std::uint8_t> _data;
  std::vector<double> _times;
  std::size_t _frameBytes = 0;
  std::size_t _capacity = 0;
  std::size_t _next = 0;
  std::size_t _count = 0;
};
