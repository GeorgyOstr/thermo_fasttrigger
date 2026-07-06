#include "thermal_camera.h"

#include <cstdio>
#include <vector>

#include <opencv2/imgcodecs.hpp>
#include <opencv2/imgproc.hpp>

#include "otcsdk/IRImagerFactory.h"

#include "ring_buffer.h"  // nowSec()

ThermalCamera::ThermalCamera(const ThermalConfig& cfg, const TriggerConfig& trig,
                             SharedState& state, TriggerFn onTrigger)
  : _cfg{cfg}
  , _trig{trig}
  , _state{state}
  , _onTrigger{std::move(onTrigger)}
  , _builder{optris::ColorFormat::BGR, optris::WidthAlignment::OneByte}
{
  _builder.setTemperatureScalingMode(optris::TemperatureScalingMode::MinMax);
}

void ThermalCamera::start()
{
  _imager = optris::IRImagerFactory::getInstance().create("native");
  _imager->addClient(this);
  _imager->connect(_cfg.serial);

  optris::RadiationParameters radiation;
  radiation.emissivity = _cfg.emissivity;
  radiation.transmissivity = _cfg.transmissivity;
  _imager->setRadiationParameters(radiation);

  _imager->runAsync();
}

void ThermalCamera::stop()
{
  if (_imager)
  {
    _imager->stopRunning();
    _imager->disconnect();
    _imager.reset();
  }
}

void ThermalCamera::onFrame(const optris::FrameEvent& evt) noexcept
{
  if (evt.meta.getFlagState() == optris::FlagState::Initializing ||
      evt.thermalFrame.isEmpty())
  {
    return;
  }

  const double t = nowSec();
  const int w = evt.thermalFrame.getWidth();
  const int h = evt.thermalFrame.getHeight();
  const unsigned short* raw = evt.thermalFrame.getData();
  const auto converter = evt.thermalFrame.getConverter();

  // Find the hottest pixel on the raw values (conversion is monotonic).
  unsigned short maxRaw = 0;
  int maxIdx = 0;
  const int n = w * h;
  for (int i = 0; i < n; ++i)
  {
    if (raw[i] > maxRaw)
    {
      maxRaw = raw[i];
      maxIdx = i;
    }
  }
  const float maxTemp = converter.toTemperature(maxRaw);
  _state.maxTemp = maxTemp;

  // --- trigger evaluation -------------------------------------------------
  float threshold = _trig.threshold_c;
  if (_trig.mode == "delta")
  {
    if (_baseline < 0.0) _baseline = maxTemp;
    threshold = static_cast<float>(_baseline) + _trig.delta_c;
    // slow EMA (~30 s horizon at 32 Hz) so bursts don't drag the baseline up
    _baseline += (maxTemp - _baseline) * 0.001;
  }

  if (maxTemp > threshold && _state.state == SystemState::Armed)
  {
    bool fire = true;
    if (_trig.min_pixels > 1)
    {
      const unsigned short rawThreshold = converter.toValue(threshold);
      int count = 0;
      for (int i = 0; i < n && count < _trig.min_pixels; ++i)
      {
        if (raw[i] > rawThreshold) ++count;
      }
      fire = count >= _trig.min_pixels;
    }
    if (fire)
    {
      _onTrigger(t, maxTemp, maxIdx % w, maxIdx / w);
    }
  }

  // --- false color image for the web stream --------------------------------
  _builder.setThermalFrame(evt.thermalFrame);
  _builder.convertTemperatureToPaletteImage();
  _bgr.create(h, w, CV_8UC3);
  _builder.copyImageDataTo(_bgr.data,
                           static_cast<int>(_bgr.total() * _bgr.elemSize()));

  const cv::Point maxPos{maxIdx % w, maxIdx / w};
  cv::drawMarker(_bgr, maxPos, {255, 255, 255}, cv::MARKER_CROSS, 14, 2);

  char text[96];
  std::snprintf(text, sizeof(text), "max %.1f C   trigger > %.1f C", maxTemp,
                threshold);
  cv::putText(_bgr, text, {8, 22}, cv::FONT_HERSHEY_SIMPLEX, 0.55, {0, 0, 0}, 3,
              cv::LINE_AA);
  cv::putText(_bgr, text, {8, 22}, cv::FONT_HERSHEY_SIMPLEX, 0.55,
              {255, 255, 255}, 1, cv::LINE_AA);

  std::vector<std::uint8_t> jpeg;
  cv::imencode(".jpg", _bgr, jpeg, {cv::IMWRITE_JPEG_QUALITY, 80});
  _state.thermalJpeg.publish(std::move(jpeg));
}
