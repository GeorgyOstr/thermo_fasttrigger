#pragma once

#include <memory>
#include <thread>

#include "config.h"
#include "state.h"

namespace httplib
{
class Server;
}

// Serves the live thermal MJPEG stream, system status and recorded clips.
//   GET /        — HTML page
//   GET /stream  — multipart/x-mixed-replace MJPEG of the thermal view
//   GET /status  — JSON: state, max temperature, last event, recordings
//   GET /rec/<f> — download a recorded clip / metadata file
class WebServer
{
public:
  WebServer(const WebConfig& cfg, const TriggerConfig& trig,
            const RecordingConfig& rec, SharedState& state);
  ~WebServer();

  void start();
  void stop();

private:
  WebConfig _cfg;
  TriggerConfig _trig;
  RecordingConfig _rec;
  SharedState& _state;

  std::unique_ptr<httplib::Server> _server;
  std::thread _thread;
};
