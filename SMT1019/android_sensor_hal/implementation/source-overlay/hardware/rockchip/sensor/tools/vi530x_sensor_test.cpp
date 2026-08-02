/* Copyright 2026 */

#include <android/sensor.h>
#include <errno.h>
#include <inttypes.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <sensor/Sensor.h>
#include <sensor/SensorEventQueue.h>
#include <sensor/SensorManager.h>
#include <utils/Errors.h>
#include <utils/String16.h>

namespace {

constexpr int kDefaultEventCount = 10;
constexpr int kEventTimeoutMs = 15000;

bool parseCount(const char *text, int *count) {
  errno = 0;
  char *end = nullptr;
  const long value = strtol(text, &end, 10);
  if (errno != 0 || end == text || *end != '\0' || value <= 0 ||
      value > 100000)
    return false;
  *count = static_cast<int>(value);
  return true;
}

} // namespace

int main(int argc, char **argv) {
  int requestedEvents = kDefaultEventCount;
  if (argc > 2 ||
      (argc == 2 && !parseCount(argv[1], &requestedEvents))) {
    fprintf(stderr, "Usage: %s [event-count]\n", argv[0]);
    return 2;
  }

  android::SensorManager &manager =
      android::SensorManager::getInstanceForPackage(
          android::String16("com.android.shell"));
  android::Sensor const *const *sensors = nullptr;
  const ssize_t sensorCount = manager.getSensorList(&sensors);
  if (sensorCount < 0) {
    fprintf(stderr, "getSensorList failed: %s\n", strerror(-sensorCount));
    return 1;
  }

  const android::Sensor *proximity = nullptr;
  for (ssize_t index = 0; index < sensorCount; ++index) {
    const android::Sensor *sensor = sensors[index];
    if (sensor->getType() != android::Sensor::TYPE_PROXIMITY)
      continue;
    printf("found handle=%d name=\"%s\" vendor=\"%s\" maxRange=%.1f "
           "resolution=%.1f wakeUp=%s\n",
           sensor->getHandle(), sensor->getName().c_str(),
           sensor->getVendor().c_str(), sensor->getMaxValue(),
           sensor->getResolution(), sensor->isWakeUpSensor() ? "true" : "false");
    if (proximity == nullptr ||
        strstr(sensor->getName().c_str(), "VI530x") != nullptr) {
      proximity = sensor;
    }
  }
  if (proximity == nullptr) {
    fprintf(stderr, "no proximity sensor found among %zd sensors\n", sensorCount);
    return 1;
  }

  android::sp<android::SensorEventQueue> queue =
      manager.createEventQueue(android::String8("com.android.shell"));
  if (queue == nullptr) {
    fprintf(stderr, "createEventQueue failed\n");
    return 1;
  }

  const int32_t samplingPeriodUs =
      proximity->getMinDelay() > 0 ? proximity->getMinDelay() : 200000;
  android::status_t status =
      queue->enableSensor(proximity, samplingPeriodUs);
  if (status != android::OK) {
    fprintf(stderr, "enableSensor(handle=%d) failed: %s (%d)\n",
            proximity->getHandle(), strerror(-status), status);
    return 1;
  }
  printf("enabled handle=%d samplingPeriodUs=%d; waiting for %d events\n",
         proximity->getHandle(), samplingPeriodUs, requestedEvents);
  fflush(stdout);

  int receivedEvents = 0;
  while (receivedEvents < requestedEvents) {
    pollfd descriptor{queue->getFd(), POLLIN, 0};
    int pollResult;
    do {
      pollResult = poll(&descriptor, 1, kEventTimeoutMs);
    } while (pollResult < 0 && errno == EINTR);
    if (pollResult == 0) {
      fprintf(stderr, "timed out after %d ms waiting for event %d\n",
              kEventTimeoutMs, receivedEvents + 1);
      status = android::TIMED_OUT;
      break;
    }
    if (pollResult < 0) {
      fprintf(stderr, "poll failed: %s\n", strerror(errno));
      status = -errno;
      break;
    }

    ASensorEvent events[16]{};
    const ssize_t eventCount = queue->read(events, 16);
    if (eventCount < 0 && eventCount != -EAGAIN) {
      fprintf(stderr, "read failed: %s\n", strerror(-eventCount));
      status = static_cast<android::status_t>(eventCount);
      break;
    }
    for (ssize_t index = 0;
         index < eventCount && receivedEvents < requestedEvents; ++index) {
      if (events[index].type != ASENSOR_TYPE_PROXIMITY)
        continue;
      ++receivedEvents;
      printf("event=%d timestamp_ns=%" PRId64 " distance_cm=%.1f\n",
             receivedEvents, events[index].timestamp, events[index].data[0]);
      fflush(stdout);
    }
  }

  const android::status_t disableStatus = queue->disableSensor(proximity);
  if (disableStatus != android::OK) {
    fprintf(stderr, "disableSensor(handle=%d) failed: %s (%d)\n",
            proximity->getHandle(), strerror(-disableStatus), disableStatus);
    return 1;
  }
  return status == android::OK ? 0 : 1;
}
