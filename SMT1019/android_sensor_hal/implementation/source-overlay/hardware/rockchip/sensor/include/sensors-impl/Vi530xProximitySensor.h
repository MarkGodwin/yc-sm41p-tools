/* Copyright 2026 */
#pragma once

#include <android-base/unique_fd.h>

#include "Sensor.h"

namespace aidl::android::hardware::sensors {

class Vi530xProximitySensor : public OnChangeSensor {
public:
  Vi530xProximitySensor(int32_t sensorHandle, ISensorsEventCallback *callback);
  ~Vi530xProximitySensor() override;
  void activate(bool enable) override;

protected:
  void readEventPayload(EventPayload &payload) override;
  void driverActivate(bool enable) override;
  void driverSetDelay(int64_t samplingPeriodNs) override;
  void dump(int fd) override;

private:
  bool ensureDescriptorsOpen();
  bool issueStateIoctl(unsigned long request, const char *name);
  bool startRanging();
  void stopRanging();
  void closeDescriptors();
  bool readMeasurement();
  void maybeLogSampleIssue(int16_t rangeMm, uint32_t confidence, uint8_t status,
                           bool mappedToFar);

  ::android::base::unique_fd mDeviceFd;
  bool mRanging = false;
  float mDistanceCm = 180.0f;
  int64_t mNextOpenAttemptNs = 0;
  int64_t mNextInvalidLogNs = 0;
};

} // namespace aidl::android::hardware::sensors
