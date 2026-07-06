#include "webserver.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <sstream>
#include <vector>

#include "httplib.h"

namespace fs = std::filesystem;

namespace
{

const char* kPage = R"html(<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<title>thermo_fasttrigger</title>
<style>
  body { background:#111; color:#ddd; font-family:system-ui,sans-serif;
         margin:0; padding:20px; }
  h1 { font-size:1.3em; margin:0 0 12px; }
  .chips { display:flex; gap:10px; margin-bottom:14px; flex-wrap:wrap; }
  .chip { background:#222; border:1px solid #333; border-radius:6px;
          padding:6px 14px; font-size:0.95em; }
  .chip b { color:#fff; }
  #state.ARMED b { color:#4c4; }
  #state.RECORDING b, #state.WRITING b { color:#e44; }
  #state.COOLDOWN b { color:#ca4; }
  .cams { display:flex; gap:14px; flex-wrap:wrap; align-items:flex-start; }
  .cam { flex:1 1 420px; max-width:660px; }
  .cam h2 { margin:0 0 6px; }
  img { width:100%; border:1px solid #333; border-radius:6px; display:block; }
  table { border-collapse:collapse; margin-top:8px; width:100%;
          max-width:760px; }
  th, td { text-align:left; padding:6px 12px; border-bottom:1px solid #2a2a2a;
           font-size:0.92em; }
  th { color:#888; font-weight:normal; }
  a.dl { background:#265; color:#fff; text-decoration:none; padding:4px 12px;
         border-radius:5px; font-size:0.9em; }
  a.dl:hover { background:#387; }
  #event { color:#999; font-size:0.9em; margin:10px 0; }
  h2 { font-size:1.05em; margin:22px 0 4px; }
</style>
</head>
<body>
<h1>thermo_fasttrigger</h1>
<div class="chips">
  <div class="chip" id="state">state <b>&mdash;</b></div>
  <div class="chip">max temp <b id="temp">&mdash;</b></div>
  <div class="chip">trigger <b id="trig">&mdash;</b></div>
</div>
<div class="cams">
  <div class="cam">
    <h2>Optris PI 640 &mdash; thermal</h2>
    <img src="/stream/thermal" alt="thermal stream">
  </div>
  <div class="cam">
    <h2>XIMEA &mdash; high speed (preview)</h2>
    <img src="/stream/ximea" alt="ximea stream">
  </div>
</div>
<div id="event"></div>
<h2>Recordings</h2>
<table>
  <thead><tr><th>file</th><th>size</th><th></th></tr></thead>
  <tbody id="recs"><tr><td colspan="3">&mdash;</td></tr></tbody>
</table>
<script>
function fmtSize(b) {
  if (b > 1048576) return (b / 1048576).toFixed(1) + ' MB';
  if (b > 1024) return (b / 1024).toFixed(0) + ' kB';
  return b + ' B';
}
async function poll() {
  try {
    const s = await (await fetch('/status')).json();
    const st = document.getElementById('state');
    st.className = 'chip ' + s.state;
    st.innerHTML = 'state <b>' + s.state + '</b>';
    document.getElementById('temp').textContent = s.max_temp.toFixed(1) + ' °C';
    document.getElementById('trig').textContent = s.trigger;
    document.getElementById('event').textContent =
        s.last_event ? 'last event: ' + s.last_event : '';
    const rows = s.recordings.map(r =>
        '<tr><td>' + r.name + '</td><td>' + fmtSize(r.size) +
        '</td><td><a class="dl" download href="/rec/' +
        encodeURIComponent(r.name) + '">download</a></td></tr>');
    document.getElementById('recs').innerHTML =
        rows.length ? rows.join('') : '<tr><td colspan="3">none yet</td></tr>';
  } catch (e) { /* server restarting */ }
}
poll();
setInterval(poll, 1000);
</script>
</body>
</html>
)html";

std::string jsonEscape(const std::string& s)
{
  std::string out;
  out.reserve(s.size() + 8);
  for (char c : s)
  {
    if (c == '"' || c == '\\') { out += '\\'; out += c; }
    else if (c == '\n') { out += "\\n"; }
    else { out += c; }
  }
  return out;
}

}  // namespace

WebServer::WebServer(const WebConfig& cfg, const TriggerConfig& trig,
                     const RecordingConfig& rec, SharedState& state)
  : _cfg{cfg}
  , _trig{trig}
  , _rec{rec}
  , _state{state}
  , _server{std::make_unique<httplib::Server>()}
{
}

WebServer::~WebServer()
{
  stop();
}

void WebServer::start()
{
  auto& svr = *_server;

  svr.Get("/", [](const httplib::Request&, httplib::Response& res) {
    res.set_content(kPage, "text/html");
  });

  // Live MJPEG streams: each connection blocks on the channel's condition
  // variable and pushes every new frame as a multipart chunk.
  auto mjpeg = [](JpegChannel& channel) {
    return [&channel](const httplib::Request&, httplib::Response& res) {
      res.set_chunked_content_provider(
          "multipart/x-mixed-replace; boundary=frame",
          [&channel, seq = std::uint64_t{0}](std::size_t,
                                             httplib::DataSink& sink) mutable {
            std::vector<std::uint8_t> frame;
            {
              std::unique_lock<std::mutex> lock(channel.mutex);
              if (!channel.cv.wait_for(lock, std::chrono::seconds(2),
                                       [&] { return channel.seq != seq; }))
              {
                return true;  // no new frame yet — keep the connection alive
              }
              seq = channel.seq;
              frame = channel.jpeg;
            }
            char head[96];
            const int n = std::snprintf(
                head, sizeof(head),
                "--frame\r\nContent-Type: image/jpeg\r\nContent-Length: %zu\r\n\r\n",
                frame.size());
            if (!sink.write(head, n)) return false;
            if (!sink.write(reinterpret_cast<const char*>(frame.data()),
                            frame.size()))
            {
              return false;
            }
            return sink.write("\r\n", 2);
          });
    };
  };
  svr.Get("/stream/thermal", mjpeg(_state.thermalJpeg));
  svr.Get("/stream/ximea", mjpeg(_state.ximeaJpeg));

  svr.Get("/status", [this](const httplib::Request&, httplib::Response& res) {
    char trig[64];
    if (_trig.mode == "delta")
    {
      std::snprintf(trig, sizeof(trig), "+%.0f C over baseline", _trig.delta_c);
    }
    else
    {
      std::snprintf(trig, sizeof(trig), "> %.0f C", _trig.threshold_c);
    }

    struct Rec { std::string name; std::uintmax_t size; };
    std::vector<Rec> recs;
    std::error_code ec;
    for (const auto& e : fs::directory_iterator(_rec.output_dir, ec))
    {
      if (e.is_regular_file()) recs.push_back({e.path().filename(), e.file_size()});
    }
    std::sort(recs.begin(), recs.end(),
              [](const Rec& a, const Rec& b) { return a.name > b.name; });

    std::ostringstream json;
    json << "{\"state\":\"" << toString(_state.state.load()) << "\","
         << "\"max_temp\":" << _state.maxTemp.load() << ","
         << "\"trigger\":\"" << trig << "\","
         << "\"last_event\":\"" << jsonEscape(_state.getLastEvent()) << "\","
         << "\"recordings\":[";
    for (std::size_t i = 0; i < recs.size(); ++i)
    {
      if (i) json << ",";
      json << "{\"name\":\"" << jsonEscape(recs[i].name) << "\",\"size\":"
           << recs[i].size << "}";
    }
    json << "]}";
    res.set_content(json.str(), "application/json");
  });

  svr.set_mount_point("/rec", _rec.output_dir);

  _thread = std::thread([this] {
    if (!_server->listen("0.0.0.0", _cfg.port))
    {
      std::fprintf(stderr, "[web] failed to listen on port %d\n", _cfg.port);
    }
  });
  std::printf("[web] http://localhost:%d\n", _cfg.port);
}

void WebServer::stop()
{
  if (_server && _server->is_running())
  {
    _server->stop();
  }
  if (_thread.joinable())
  {
    _thread.join();
  }
}
