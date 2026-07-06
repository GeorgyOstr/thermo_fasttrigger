#pragma once

#include <functional>
#include <memory>

#include <opencv2/core.hpp>

#include "otcsdk/IRImager.h"
#include "otcsdk/IRImagerClient.h"
#include "otcsdk/ImageBuilder.h"

#include "config.h"
#include "state.h"

// Streams the Optris thermal camera: publishes false color JPEGs to the
// shared state and fires the trigger callback on a temperature burst.
class ThermalCamera : public optris::IRImagerClient
{
public:
  // trigger(tSec, temperature, x, y)
  using TriggerFn = std::function<void(double, float, int, int)>;

  ThermalCamera(const ThermalConfig& cfg, const TriggerConfig& trig,
                SharedState& state, TriggerFn onTrigger);

  // Connects and starts asynchronous frame delivery. Throws SDKException.
  void start();
  void stop();

private:
  void onFrame(const optris::FrameEvent& evt) noexcept override;

  ThermalConfig _cfg;
  TriggerConfig _trig;
  SharedState& _state;
  TriggerFn _onTrigger;

  std::shared_ptr<optris::IRImager> _imager;
  optris::ImageBuilder _builder;
  cv::Mat _bgr;
  double _baseline = -1.0;  // rolling max-temperature baseline for delta mode
};
