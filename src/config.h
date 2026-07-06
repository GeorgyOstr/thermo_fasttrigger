#pragma once

#include <string>

struct ThermalConfig
{
  unsigned long serial = 0;  // 0 = first detected camera
  float emissivity = 0.95f;
  float transmissivity = 1.0f;
};

struct RoiConfig
{
  int width = 640;
  int height = 480;
  bool center = true;  // center the ROI on the sensor; ignores offsets
  int offset_x = 0;
  int offset_y = 0;
};

struct XimeaConfig
{
  std::string serial;  // empty = first detected camera
  double framerate = 1000.0;
  int exposure_us = 200;
  float gain_db = 0.0f;
  int binning_vertical = 1;      // combine N rows (1 = off)
  int decimation_horizontal = 1; // keep every Nth column (1 = off)
  RoiConfig roi;                 // in downsampled pixels
};

struct TriggerConfig
{
  std::string mode = "absolute";  // absolute | delta
  float threshold_c = 100.0f;
  float delta_c = 100.0f;
  int min_pixels = 1;
  double cooldown_s = 5.0;
};

struct RecordingConfig
{
  double pre_seconds = 1.0;
  double post_seconds = 1.0;
  std::string output_dir = "./recordings";
  double playback_fps = 30.0;
};

struct WebConfig
{
  int port = 8080;
};

struct Config
{
  ThermalConfig thermal;
  XimeaConfig ximea;
  TriggerConfig trigger;
  RecordingConfig recording;
  WebConfig web;

  static Config load(const std::string& path);
  void print() const;
};
