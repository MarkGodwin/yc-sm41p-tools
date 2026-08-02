/* Copyright 2026 */
#include "sensors-impl/Vi530xProximitySensor.h"

#include <android-base/file.h>
#include <android-base/stringprintf.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <log/log.h>
#include <string.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>

#include "vi530x/Vi530xIoctl.h"

namespace aidl::android::hardware::sensors {
namespace {

constexpr char kDevicePath[] = "/dev/vi530x";
constexpr char kInputName[] = "vi530x";
constexpr float kMaxRangeCm = 180.0f;
constexpr int16_t kMaxUsableRangeMm = 1800;
constexpr int64_t kNanosecondsPerSecond = 1000LL * 1000LL * 1000LL;
constexpr int64_t kOpenRetryNs = kNanosecondsPerSecond;
constexpr int64_t kInvalidLogIntervalNs = 30LL * kNanosecondsPerSecond;

int64_t bootTimeNs() {
  timespec now{};
  clock_gettime(CLOCK_BOOTTIME, &now);
  return now.tv_sec * kNanosecondsPerSecond + now.tv_nsec;
}

} // namespace

Vi530xProximitySensor::Vi530xProximitySensor(int32_t sensorHandle,
                                             ISensorsEventCallback *callback)
    : OnChangeSensor(callback) {
  mSensorInfo.sensorHandle = sensorHandle;
  mSensorInfo.name = "VI530x Proximity Sensor";
  mSensorInfo.vendor = "Evisionics";
  mSensorInfo.version = 1;
  mSensorInfo.type = SensorType::PROXIMITY;
  mSensorInfo.typeAsString = "";
  mSensorInfo.maxRange = kMaxRangeCm;
  mSensorInfo.resolution = 0.1f;
  mSensorInfo.power = 0.012f;
  mSensorInfo.minDelayUs = 34 * 1000;
  mSensorInfo.maxDelayUs = kDefaultMaxDelayUs;
  mSensorInfo.fifoReservedEventCount = 0;
  mSensorInfo.fifoMaxEventCount = 0;
  mSensorInfo.requiredPermission = "";
  mSensorInfo.flags = static_cast<uint32_t>(
      SensorInfo::SENSOR_FLAG_BITS_ON_CHANGE_MODE |
      SensorInfo::SENSOR_FLAG_BITS_WAKE_UP);
  mSensorName = kInputName;
  mSamplingPeriodNs = mSensorInfo.minDelayUs * 1000LL;
}

Vi530xProximitySensor::~Vi530xProximitySensor() {
  std::lock_guard<std::mutex> lock(mRunMutex);
  mIsEnabled = false;
  stopRanging();
  closeDescriptors();
}

void Vi530xProximitySensor::activate(bool enable) {
  std::lock_guard<std::mutex> lock(mRunMutex);
  if (mIsEnabled != enable) {
    driverActivate(enable);
    mIsEnabled = enable;
    mWaitCV.notify_all();
  }
  if (!enable)
    mPreviousEventSet = false;
}

bool Vi530xProximitySensor::ensureDescriptorsOpen() {
  if (mInputFd >= 0 && mDeviceFd.ok())
    return true;

  const int64_t now = bootTimeNs();
  if (now < mNextOpenAttemptNs)
    return false;
  mNextOpenAttemptNs = now + kOpenRetryNs;

  if (mInputFd < 0) {
    mInputFd = openInput(kInputName);
    if (mInputFd >= 0) {
      const int flags = fcntl(mInputFd, F_GETFL);
      if (flags < 0 || fcntl(mInputFd, F_SETFL, flags | O_NONBLOCK) < 0) {
        ALOGE("VI530x failed to make input fd non-blocking: %s",
              strerror(errno));
        close(mInputFd);
        mInputFd = -1;
      }
    }
  }

  if (!mDeviceFd.ok()) {
    mDeviceFd.reset(open(kDevicePath, O_RDONLY | O_CLOEXEC | O_NONBLOCK));
    if (!mDeviceFd.ok()) {
      ALOGE("VI530x failed to open %s: %s", kDevicePath, strerror(errno));
    }
  }

  return mInputFd >= 0 && mDeviceFd.ok();
}

void Vi530xProximitySensor::closeDescriptors() {
  if (mInputFd >= 0) {
    close(mInputFd);
    mInputFd = -1;
  }
  mDeviceFd.reset();
  mRanging = false;
}

bool Vi530xProximitySensor::issueStateIoctl(unsigned long request,
                                            const char *name) {
  int result;
  do {
    result = ioctl(mDeviceFd.get(), request);
  } while (result < 0 && errno == EINTR);
  if (result < 0) {
    ALOGE("VI530x %s failed: %s", name, strerror(errno));
    return false;
  }
  return true;
}

bool Vi530xProximitySensor::startRanging() {
  if (mRanging)
    return true;
  if (!ensureDescriptorsOpen())
    return false;

  if (!issueStateIoctl(VI530X_IOCTL_POWER_ON, "POWER_ON") ||
      !issueStateIoctl(VI530X_IOCTL_CHIP_INIT, "CHIP_INIT") ||
      !issueStateIoctl(VI530X_IOCTL_CONTINUOUS_START, "CONTINUOUS_START")) {
    issueStateIoctl(VI530X_IOCTL_CONTINUOUS_STOP, "CONTINUOUS_STOP cleanup");
    return false;
  }
  mRanging = true;
  ALOGI("VI530x ranging started");
  return true;
}

void Vi530xProximitySensor::stopRanging() {
  if (!mRanging)
    return;
  if (mDeviceFd.ok())
    issueStateIoctl(VI530X_IOCTL_CONTINUOUS_STOP, "CONTINUOUS_STOP");
  mRanging = false;
  ALOGI("VI530x ranging stopped; device left powered for wake configuration");
}

void Vi530xProximitySensor::driverActivate(bool enable) {
  if (enable) {
    mNextOpenAttemptNs = 0;
    startRanging();
  } else {
    stopRanging();
    // Deliberately do not issue POWER_OFF: the installed driver also owns
    // the device's human-presence screen-wake behavior.
    closeDescriptors();
  }
}

void Vi530xProximitySensor::driverSetDelay(int64_t) {
  // The input frame rate is controlled by the installed kernel driver.
}

bool Vi530xProximitySensor::readMeasurement() {
  VI530X_Measurement_Data measurement{};
  if (ioctl(mDeviceFd.get(), VI530X_IOCTL_GET_DATA, &measurement) < 0) {
    const int savedErrno = errno;
    ALOGE("VI530x GET_DATA failed: %s", strerror(savedErrno));
    if (savedErrno == EIO || savedErrno == ENODEV || savedErrno == EBADF) {
      closeDescriptors();
    }
    return false;
  }

  const bool valid = measurement.RangeConfidence > 0 &&
                     measurement.RangeTof >= 0 &&
                     measurement.RangeTof <= kMaxUsableRangeMm;
  if (valid) {
    mDistanceCm = static_cast<float>(measurement.RangeTof) / 10.0f;
    if (measurement.RangeStatus != 0) {
      maybeLogSampleIssue(measurement.RangeTof, measurement.RangeConfidence,
                          measurement.RangeStatus, false);
    }
  } else {
    mDistanceCm = kMaxRangeCm;
    maybeLogSampleIssue(measurement.RangeTof, measurement.RangeConfidence,
                        measurement.RangeStatus, true);
  }
  return true;
}

void Vi530xProximitySensor::maybeLogSampleIssue(int16_t rangeMm,
                                                uint32_t confidence,
                                                uint8_t status,
                                                bool mappedToFar) {
  const int64_t now = bootTimeNs();
  if (now < mNextInvalidLogNs)
    return;
  mNextInvalidLogNs = now + kInvalidLogIntervalNs;
  ALOGI(
      "VI530x sample issue: range=%d mm confidence=%u status=%u mappedToFar=%s",
      rangeMm, confidence, status, mappedToFar ? "true" : "false");
}

void Vi530xProximitySensor::readEventPayload(EventPayload &payload) {
  if ((mRanging && ensureDescriptorsOpen()) ||
      (!mRanging && startRanging())) {
    const input_event *event = nullptr;
    ssize_t filled = mInputReader.fill(mInputFd);
    if (filled == 0) {
      ALOGE("VI530x input device disappeared");
      closeDescriptors();
    } else if (filled < 0 && filled != -EAGAIN) {
      ALOGE("VI530x input read failed: %s", strerror(-filled));
      closeDescriptors();
    }

    while (mInputReader.readEvent(&event) > 0) {
      if (event->type == EV_SYN && !readMeasurement())
        break;
    }
  }
  payload.set<EventPayload::Tag::scalar>(mDistanceCm);
}

void Vi530xProximitySensor::dump(int fd) {
  ::android::base::WriteStringToFd(
      ::android::base::StringPrintf("%s: %s, currentDistanceCm=%.1f\n",
                                    __FILE__, mSensorInfo.toString().c_str(),
                                    mDistanceCm),
      fd);
}

} // namespace aidl::android::hardware::sensors
