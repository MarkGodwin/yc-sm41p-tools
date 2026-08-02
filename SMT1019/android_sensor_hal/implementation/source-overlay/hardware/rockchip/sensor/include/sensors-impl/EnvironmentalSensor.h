/* Copyright 2026 */
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include "Sensor.h"

namespace aidl::android::hardware::sensors {

struct EnvironmentalSensorConfig {
  const char *name;
  const char *inputName;
  SensorType type;
  int32_t eventCode;
  int32_t minimumRawValue;
  int32_t maximumRawValue;
  float maximumValue;
  float resolution;
  int32_t minimumReportChangeRaw;
  int32_t outputQuantumRaw;
};

constexpr int32_t environmentalRoundRawToQuantum(int32_t rawValue,
                                                 int32_t quantumRaw) {
  if (quantumRaw <= 1)
    return rawValue;
  return rawValue >= 0
             ? ((rawValue + quantumRaw / 2) / quantumRaw) * quantumRaw
             : ((rawValue - quantumRaw / 2) / quantumRaw) * quantumRaw;
}

constexpr float environmentalRawToValue(int32_t rawValue,
                                        int32_t quantumRaw = 1) {
  return static_cast<float>(
             environmentalRoundRawToQuantum(rawValue, quantumRaw)) /
         100.0f;
}

constexpr bool environmentalRawChangeAtLeast(int32_t rawValue,
                                             int32_t referenceRawValue,
                                             int32_t minimumChangeRaw) {
  const int64_t change =
      static_cast<int64_t>(rawValue) - static_cast<int64_t>(referenceRawValue);
  return change >= minimumChangeRaw || change <= -minimumChangeRaw;
}

class EnvironmentalRollingAverage {
public:
  static constexpr std::size_t kWindowSize = 16;

  void reset() {
    mValues.fill(0);
    mNextValue = 0;
    mValueCount = 0;
    mSum = 0;
  }

  int32_t addSample(int32_t rawValue) {
    if (mValueCount < kWindowSize) {
      mValues[mNextValue] = rawValue;
      mSum += rawValue;
      ++mValueCount;
    } else {
      mSum -= mValues[mNextValue];
      mValues[mNextValue] = rawValue;
      mSum += rawValue;
    }
    mNextValue = (mNextValue + 1) % kWindowSize;

    const int64_t rounding = static_cast<int64_t>(mValueCount / 2);
    return static_cast<int32_t>(mSum >= 0 ? (mSum + rounding) / mValueCount
                                          : (mSum - rounding) / mValueCount);
  }

private:
  std::array<int32_t, kWindowSize> mValues{};
  std::size_t mNextValue = 0;
  std::size_t mValueCount = 0;
  int64_t mSum = 0;
};

class EnvironmentalSensor : public Sensor {
public:
  EnvironmentalSensor(int32_t sensorHandle, ISensorsEventCallback *callback,
                      const EnvironmentalSensorConfig &config);
  ~EnvironmentalSensor() override;
  void activate(bool enable) override;

protected:
  std::vector<Event> readEvents() override;
  void readEventPayload(EventPayload &payload) override;
  void driverActivate(bool enable) override;
  void driverSetDelay(int64_t samplingPeriodNs) override;
  void dump(int fd) override;

private:
  bool ensureInputOpen();
  void closeInput();
  bool queryCurrentValue(bool forceReport);
  void consumeInputEvents();
  void processInputEvent(const input_event &event);
  bool isRawValueValid(int32_t rawValue) const;
  void stageValue(int32_t rawValue, int64_t timestampNs, bool forceReport);
  void maybeLogInvalidValue(int32_t rawValue);
  void maybeLogInputError(const char *operation, int error);

  const EnvironmentalSensorConfig mConfig;
  EnvironmentalRollingAverage mRollingAverage;
  bool mFrameHasValue = false;
  int32_t mFrameRawValue = 0;
  bool mPendingValue = false;
  bool mForcePendingReport = false;
  int32_t mPendingRawValue = 0;
  int64_t mPendingTimestampNs = 0;
  bool mReportedValue = false;
  int32_t mReportedRawValue = 0;
  float mCurrentValue = 0.0f;
  int64_t mNextOpenAttemptNs = 0;
  int64_t mNextDiagnosticNs = 0;
};

class AmbientTemperatureSensor final : public EnvironmentalSensor {
public:
  AmbientTemperatureSensor(int32_t sensorHandle,
                           ISensorsEventCallback *callback);
};

class RelativeHumidityEvdevSensor final : public EnvironmentalSensor {
public:
  RelativeHumidityEvdevSensor(int32_t sensorHandle,
                              ISensorsEventCallback *callback);
};

} // namespace aidl::android::hardware::sensors
