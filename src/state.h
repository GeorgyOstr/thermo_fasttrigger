#pragma once

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

enum class SystemState
{
  Armed,
  Recording,
  Writing,
  Cooldown,
};

inline const char* toString(SystemState s)
{
  switch (s)
  {
    case SystemState::Armed:     return "ARMED";
    case SystemState::Recording: return "RECORDING";
    case SystemState::Writing:   return "WRITING";
    case SystemState::Cooldown:  return "COOLDOWN";
  }
  return "?";
}

// Latest frame of one camera as JPEG, for an MJPEG stream.
struct JpegChannel
{
  std::mutex mutex;
  std::condition_variable cv;
  std::vector<std::uint8_t> jpeg;
  std::uint64_t seq = 0;

  void publish(std::vector<std::uint8_t>&& data)
  {
    {
      std::lock_guard<std::mutex> lock(mutex);
      jpeg = std::move(data);
      ++seq;
    }
    cv.notify_all();
  }
};

// State shared between the cameras, the recorder and the web server.
struct SharedState
{
  JpegChannel thermalJpeg;
  JpegChannel ximeaJpeg;

  std::atomic<float> maxTemp{0.0f};
  std::atomic<SystemState> state{SystemState::Armed};

  std::mutex eventMutex;
  std::string lastEvent;  // human-readable description of the last trigger

  void setLastEvent(const std::string& text)
  {
    std::lock_guard<std::mutex> lock(eventMutex);
    lastEvent = text;
  }

  std::string getLastEvent()
  {
    std::lock_guard<std::mutex> lock(eventMutex);
    return lastEvent;
  }
};
