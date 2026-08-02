/* Copyright 2026 */
#include "sensors-impl/EnvironmentalSensor.h"

#include <android-base/file.h>
#include <android-base/stringprintf.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <log/log.h>
#include <poll.h>
#include <string.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>

#include <array>

namespace aidl::android::hardware::sensors {
namespace {

constexpr int32_t kTemperatureEventCode = ABS_THROTTLE;
constexpr int32_t kHumidityEventCode = 0x1d;
constexpr int64_t kNanosecondsPerSecond = 1000LL * 1000LL * 1000LL;
constexpr int64_t kOpenRetryNs = kNanosecondsPerSecond;
constexpr int64_t kDiagnosticIntervalNs = 30LL * kNanosecondsPerSecond;

constexpr EnvironmentalSensorConfig kTemperatureConfig = {
    .name = "Ambient Temperature Sensor",
    .inputName = "sun-ths",
    .type = SensorType::AMBIENT_TEMPERATURE,
    .eventCode = kTemperatureEventCode,
    .minimumRawValue = -4000,
    .maximumRawValue = 12500,
    .maximumValue = 125.0f,
    .resolution = 0.01f,
    .minimumReportChangeRaw = 10,
    .outputQuantumRaw = 1,
};

constexpr EnvironmentalSensorConfig kHumidityConfig = {
    .name = "Relative Humidity Sensor",
    .inputName = "sun-hum",
    .type = SensorType::RELATIVE_HUMIDITY,
    .eventCode = kHumidityEventCode,
    .minimumRawValue = 0,
    .maximumRawValue = 10000,
    .maximumValue = 100.0f,
    .resolution = 0.1f,
    .minimumReportChangeRaw = 10,
    .outputQuantumRaw = 10,
};

int64_t bootTimeNs() {
  timespec now{};
  clock_gettime(CLOCK_BOOTTIME, &now);
  return now.tv_sec * kNanosecondsPerSecond + now.tv_nsec;
}

int64_t inputEventTimeNs(const input_event &event) {
  return event.input_event_sec * kNanosecondsPerSecond +
         event.input_event_usec * 1000LL;
}

} // namespace

EnvironmentalSensor::EnvironmentalSensor(
    int32_t sensorHandle, ISensorsEventCallback *callback,
    const EnvironmentalSensorConfig &config)
    : Sensor(callback), mConfig(config) {
  mSensorInfo.sensorHandle = sensorHandle;
  mSensorInfo.name = config.name;
  mSensorInfo.vendor = "Sunworld";
  mSensorInfo.version = 1;
  mSensorInfo.type = config.type;
  mSensorInfo.typeAsString = "";
  mSensorInfo.maxRange = config.maximumValue;
  mSensorInfo.resolution = config.resolution;
  mSensorInfo.power = 0.0f;
  mSensorInfo.minDelayUs = 0;
  mSensorInfo.maxDelayUs = 1000 * 1000;
  mSensorInfo.fifoReservedEventCount = 0;
  mSensorInfo.fifoMaxEventCount = 0;
  mSensorInfo.requiredPermission = "";
  mSensorInfo.flags =
      static_cast<uint32_t>(SensorInfo::SENSOR_FLAG_BITS_ON_CHANGE_MODE);
  mSensorName = config.inputName;

  // The kernel currently supplies one sample per second. This is also a safe
  // default before SensorService makes the first batch() request.
  mSamplingPeriodNs = kNanosecondsPerSecond;
}

EnvironmentalSensor::~EnvironmentalSensor() {
  std::lock_guard<std::mutex> lock(mRunMutex);
  mIsEnabled = false;
  closeInput();
}

void EnvironmentalSensor::activate(bool enable) {
  std::lock_guard<std::mutex> lock(mRunMutex);
  if (mIsEnabled == enable)
    return;

  if (enable) {
    mRollingAverage.reset();
    mReportedValue = false;
    mPendingValue = false;
    mForcePendingReport = false;
    mFrameHasValue = false;
    mLastSampleTimeNs = 0;
  }

  driverActivate(enable);
  mIsEnabled = enable;
  mWaitCV.notify_all();
}

void EnvironmentalSensor::driverActivate(bool enable) {
  if (!enable) {
    closeInput();
    return;
  }

  mNextOpenAttemptNs = 0;
  if (ensureInputOpen())
    queryCurrentValue(true);
}

void EnvironmentalSensor::driverSetDelay(int64_t) {
  // These input devices sample continuously and expose no rate-control ABI.
}

bool EnvironmentalSensor::ensureInputOpen() {
  if (mInputFd >= 0)
    return true;

  const int64_t now = bootTimeNs();
  if (now < mNextOpenAttemptNs)
    return false;
  mNextOpenAttemptNs = now + kOpenRetryNs;

  mInputFd = openInput(mConfig.inputName);
  if (mInputFd < 0)
    return false;

  const int flags = fcntl(mInputFd, F_GETFL);
  if (flags < 0 || fcntl(mInputFd, F_SETFL, flags | O_NONBLOCK) < 0) {
    maybeLogInputError("set nonblocking mode", errno);
    closeInput();
    return false;
  }
  if (fcntl(mInputFd, F_SETFD, FD_CLOEXEC) < 0) {
    maybeLogInputError("set close-on-exec", errno);
    closeInput();
    return false;
  }

  int clockId = CLOCK_BOOTTIME;
  if (ioctl(mInputFd, EVIOCSCLOCKID, &clockId) < 0) {
    maybeLogInputError("select input clock", errno);
    closeInput();
    return false;
  }

  ALOGI("%s opened input device by stable name", mConfig.name);
  return true;
}

void EnvironmentalSensor::closeInput() {
  if (mInputFd >= 0) {
    close(mInputFd);
    mInputFd = -1;
  }
  mFrameHasValue = false;
}

bool EnvironmentalSensor::queryCurrentValue(bool forceReport) {
  input_absinfo axis{};
  if (ioctl(mInputFd, EVIOCGABS(mConfig.eventCode), &axis) < 0) {
    const int savedErrno = errno;
    maybeLogInputError("query current absolute value", savedErrno);
    if (savedErrno == ENODEV || savedErrno == EIO || savedErrno == EBADF)
      closeInput();
    return false;
  }

  if (!isRawValueValid(axis.value)) {
    maybeLogInvalidValue(axis.value);
    return false;
  }

  stageValue(axis.value, bootTimeNs(), forceReport);
  return true;
}

void EnvironmentalSensor::consumeInputEvents() {
  if (!ensureInputOpen())
    return;

  pollfd descriptor = {.fd = mInputFd, .events = POLLIN, .revents = 0};
  int pollResult;
  do {
    pollResult = poll(&descriptor, 1, 0);
  } while (pollResult < 0 && errno == EINTR);

  if (pollResult < 0) {
    maybeLogInputError("poll input device", errno);
    closeInput();
    return;
  }
  if (descriptor.revents & (POLLERR | POLLHUP | POLLNVAL)) {
    maybeLogInputError("input device disconnected", ENODEV);
    closeInput();
    return;
  }
  if (!(descriptor.revents & POLLIN))
    return;

  std::array<input_event, 32> events{};
  for (;;) {
    const ssize_t bytesRead =
        read(mInputFd, events.data(), events.size() * sizeof(events[0]));
    if (bytesRead > 0) {
      if (bytesRead % sizeof(events[0]) != 0) {
        maybeLogInputError("read partial input event", EINVAL);
        closeInput();
        return;
      }
      const size_t eventCount = bytesRead / sizeof(events[0]);
      for (size_t i = 0; i < eventCount; ++i)
        processInputEvent(events[i]);
      continue;
    }
    if (bytesRead == 0) {
      maybeLogInputError("read input end-of-file", ENODEV);
      closeInput();
      return;
    }
    if (errno == EINTR)
      continue;
    if (errno == EAGAIN || errno == EWOULDBLOCK)
      return;

    const int savedErrno = errno;
    maybeLogInputError("read input device", savedErrno);
    closeInput();
    return;
  }
}

void EnvironmentalSensor::processInputEvent(const input_event &event) {
  if (event.type == EV_ABS && event.code == mConfig.eventCode) {
    mFrameRawValue = event.value;
    mFrameHasValue = true;
    return;
  }
  if (event.type != EV_SYN || event.code != SYN_REPORT || !mFrameHasValue)
    return;

  if (isRawValueValid(mFrameRawValue)) {
    stageValue(mFrameRawValue, inputEventTimeNs(event), false);
  } else {
    maybeLogInvalidValue(mFrameRawValue);
  }
  mFrameHasValue = false;
}

bool EnvironmentalSensor::isRawValueValid(int32_t rawValue) const {
  return rawValue >= mConfig.minimumRawValue &&
         rawValue <= mConfig.maximumRawValue;
}

void EnvironmentalSensor::stageValue(int32_t rawValue, int64_t timestampNs,
                                     bool forceReport) {
  mPendingRawValue = mRollingAverage.addSample(rawValue);
  mPendingTimestampNs = timestampNs > 0 ? timestampNs : bootTimeNs();
  mPendingValue = true;
  mForcePendingReport = mForcePendingReport || forceReport;
}

std::vector<EnvironmentalSensor::Event> EnvironmentalSensor::readEvents() {
  consumeInputEvents();
  if (!mPendingValue)
    return {};

  const bool changed =
      !mReportedValue ||
      environmentalRawChangeAtLeast(mPendingRawValue, mReportedRawValue,
                                    mConfig.minimumReportChangeRaw);
  if (!changed && !mForcePendingReport) {
    mPendingValue = false;
    return {};
  }

  Event event;
  event.sensorHandle = mSensorInfo.sensorHandle;
  event.sensorType = mSensorInfo.type;
  event.timestamp = mPendingTimestampNs;
  mCurrentValue =
      environmentalRawToValue(mPendingRawValue, mConfig.outputQuantumRaw);
  event.payload.set<EventPayload::Tag::scalar>(mCurrentValue);

  mReportedRawValue = mPendingRawValue;
  mReportedValue = true;
  mPendingValue = false;
  mForcePendingReport = false;
  return {event};
}

void EnvironmentalSensor::readEventPayload(EventPayload &payload) {
  payload.set<EventPayload::Tag::scalar>(mCurrentValue);
}

void EnvironmentalSensor::maybeLogInvalidValue(int32_t rawValue) {
  const int64_t now = bootTimeNs();
  if (now < mNextDiagnosticNs)
    return;
  mNextDiagnosticNs = now + kDiagnosticIntervalNs;
  ALOGE("%s dropped out-of-range raw value %d (expected %d..%d)", mConfig.name,
        rawValue, mConfig.minimumRawValue, mConfig.maximumRawValue);
}

void EnvironmentalSensor::maybeLogInputError(const char *operation, int error) {
  const int64_t now = bootTimeNs();
  if (now < mNextDiagnosticNs)
    return;
  mNextDiagnosticNs = now + kDiagnosticIntervalNs;
  ALOGE("%s failed to %s: %s", mConfig.name, operation, strerror(error));
}

void EnvironmentalSensor::dump(int fd) {
  ::android::base::WriteStringToFd(
      ::android::base::StringPrintf(
          "%s: %s, inputName=%s, currentValue=%.2f, inputOpen=%s\n", __FILE__,
          mSensorInfo.toString().c_str(), mConfig.inputName, mCurrentValue,
          mInputFd >= 0 ? "true" : "false"),
      fd);
}

AmbientTemperatureSensor::AmbientTemperatureSensor(
    int32_t sensorHandle, ISensorsEventCallback *callback)
    : EnvironmentalSensor(sensorHandle, callback, kTemperatureConfig) {}

RelativeHumidityEvdevSensor::RelativeHumidityEvdevSensor(
    int32_t sensorHandle, ISensorsEventCallback *callback)
    : EnvironmentalSensor(sensorHandle, callback, kHumidityConfig) {}

} // namespace aidl::android::hardware::sensors
