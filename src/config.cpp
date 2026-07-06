#include "config.h"

#include <cstdio>

#include <yaml-cpp/yaml.h>

namespace
{

template <typename T>
void read(const YAML::Node& node, const char* key, T& out)
{
  if (node && node[key])
  {
    out = node[key].as<T>();
  }
}

}  // namespace

Config Config::load(const std::string& path)
{
  Config cfg;
  YAML::Node root = YAML::LoadFile(path);

  const auto thermal = root["thermal"];
  read(thermal, "serial", cfg.thermal.serial);
  read(thermal, "emissivity", cfg.thermal.emissivity);
  read(thermal, "transmissivity", cfg.thermal.transmissivity);

  const auto ximea = root["ximea"];
  read(ximea, "serial", cfg.ximea.serial);
  read(ximea, "framerate", cfg.ximea.framerate);
  read(ximea, "exposure_us", cfg.ximea.exposure_us);
  read(ximea, "gain_db", cfg.ximea.gain_db);
  read(ximea, "binning_vertical", cfg.ximea.binning_vertical);
  read(ximea, "decimation_horizontal", cfg.ximea.decimation_horizontal);
  if (ximea && ximea["roi"])
  {
    const auto roi = ximea["roi"];
    read(roi, "width", cfg.ximea.roi.width);
    read(roi, "height", cfg.ximea.roi.height);
    read(roi, "center", cfg.ximea.roi.center);
    read(roi, "offset_x", cfg.ximea.roi.offset_x);
    read(roi, "offset_y", cfg.ximea.roi.offset_y);
  }

  const auto trigger = root["trigger"];
  read(trigger, "mode", cfg.trigger.mode);
  read(trigger, "threshold_c", cfg.trigger.threshold_c);
  read(trigger, "delta_c", cfg.trigger.delta_c);
  read(trigger, "min_pixels", cfg.trigger.min_pixels);
  read(trigger, "cooldown_s", cfg.trigger.cooldown_s);

  const auto recording = root["recording"];
  read(recording, "pre_seconds", cfg.recording.pre_seconds);
  read(recording, "post_seconds", cfg.recording.post_seconds);
  read(recording, "output_dir", cfg.recording.output_dir);
  read(recording, "playback_fps", cfg.recording.playback_fps);

  const auto web = root["web"];
  read(web, "port", cfg.web.port);

  return cfg;
}

void Config::print() const
{
  std::printf("=== thermo_fasttrigger configuration ===\n");
  std::printf("thermal   : serial %lu  emissivity %.2f  transmissivity %.2f\n",
              thermal.serial, thermal.emissivity, thermal.transmissivity);
  std::printf("ximea     : serial '%s'  %.0f fps  exposure %d us  gain %.1f dB\n",
              ximea.serial.c_str(), ximea.framerate, ximea.exposure_us, ximea.gain_db);
  std::printf("            binning_v %dx  decimation_h %dx\n",
              ximea.binning_vertical, ximea.decimation_horizontal);
  if (ximea.roi.center)
  {
    std::printf("            ROI %dx%d centered\n", ximea.roi.width,
                ximea.roi.height);
  }
  else
  {
    std::printf("            ROI %dx%d @ (%d,%d)\n", ximea.roi.width,
                ximea.roi.height, ximea.roi.offset_x, ximea.roi.offset_y);
  }
  std::printf("trigger   : mode %s  threshold %.1f C  delta %.1f C  min_pixels %d  cooldown %.1f s\n",
              trigger.mode.c_str(), trigger.threshold_c, trigger.delta_c,
              trigger.min_pixels, trigger.cooldown_s);
  std::printf("recording : %.1f s pre + %.1f s post  ->  %s  (playback %.0f fps)\n",
              recording.pre_seconds, recording.post_seconds,
              recording.output_dir.c_str(), recording.playback_fps);
  std::printf("web       : http://0.0.0.0:%d\n", web.port);
  std::printf("========================================\n");
}
