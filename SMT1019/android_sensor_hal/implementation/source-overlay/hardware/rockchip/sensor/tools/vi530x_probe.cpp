/* Copyright 2026 */
#include <errno.h>
#include <fcntl.h>
#include <getopt.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>

#include <array>
#include <string>

#include "vi530x/Vi530xIoctl.h"

namespace {

constexpr char kDevicePath[] = "/dev/vi530x";
constexpr int64_t kNanosecondsPerSecond = 1000LL * 1000LL * 1000LL;
constexpr timespec kMeasurementDelay{0, 40 * 1000 * 1000};

enum class Mode { kNone, kGetOnly, kGetOnce, kStream, kNoPowerOff };

struct SysfsSnapshot {
  const char *path;
  std::string value;
  bool readable = false;
};

constexpr std::array<const char *, 5> kWakePaths = {
    "/sys/class/input/input3/wake_distance_cm",
    "/sys/class/input/input3/wakeup_enable",
    "/sys/class/input/input3/wakeup_threshold",
    "/sys/class/input/input3/chip_enable",
    "/sys/class/input/input3/period",
};

void usage(const char *argv0) {
  fprintf(stderr,
          "Usage:\n"
          "  %s --get-only        GET_DATA without changing driver state\n"
          "  %s --get-once        power/init/start, read once, stop/power off\n"
          "  %s --stream N        power/init/start, read exactly N samples, "
          "stop/power off\n"
          "  %s --no-power-off    power/init/start, read once, stop without "
          "POWER_OFF\n"
          "  %s --help\n\n"
          "This is a ranging probe, not a calibration tool. It can issue only "
          "POWER_ON,\n"
          "CHIP_INIT, CONTINUOUS_START, GET_DATA, CONTINUOUS_STOP, and "
          "POWER_OFF.\n",
          argv0, argv0, argv0, argv0, argv0);
}

bool parsePositiveCount(const char *text, int *count) {
  errno = 0;
  char *end = nullptr;
  const long value = strtol(text, &end, 10);
  if (errno != 0 || end == text || *end != '\0' || value <= 0 ||
      value > 1000000)
    return false;
  *count = static_cast<int>(value);
  return true;
}

bool readTextFile(const char *path, std::string *value) {
  int fd;
  do {
    fd = open(path, O_RDONLY | O_CLOEXEC);
  } while (fd < 0 && errno == EINTR);
  if (fd < 0)
    return false;

  char buffer[64];
  ssize_t size;
  do {
    size = read(fd, buffer, sizeof(buffer) - 1);
  } while (size < 0 && errno == EINTR);
  const int savedErrno = errno;
  close(fd);
  if (size < 0) {
    errno = savedErrno;
    return false;
  }
  buffer[size] = '\0';
  *value = buffer;
  return true;
}

bool writeTextFile(const char *path, const std::string &value) {
  int fd;
  do {
    fd = open(path, O_WRONLY | O_CLOEXEC);
  } while (fd < 0 && errno == EINTR);
  if (fd < 0)
    return false;

  size_t written = 0;
  while (written < value.size()) {
    const ssize_t result =
        write(fd, value.data() + written, value.size() - written);
    if (result < 0 && errno == EINTR)
      continue;
    if (result <= 0) {
      const int savedErrno = result == 0 ? EIO : errno;
      close(fd);
      errno = savedErrno;
      return false;
    }
    written += static_cast<size_t>(result);
  }
  return close(fd) == 0;
}

std::array<SysfsSnapshot, kWakePaths.size()> snapshotWakeState() {
  std::array<SysfsSnapshot, kWakePaths.size()> snapshots{};
  for (size_t index = 0; index < kWakePaths.size(); ++index) {
    snapshots[index].path = kWakePaths[index];
    snapshots[index].readable =
        readTextFile(kWakePaths[index], &snapshots[index].value);
    if (!snapshots[index].readable) {
      fprintf(stderr, "snapshot %s failed: errno=%d (%s)\n", kWakePaths[index],
              errno, strerror(errno));
    }
  }
  return snapshots;
}

bool restoreWakeState(
    const std::array<SysfsSnapshot, kWakePaths.size()> &snapshots) {
  bool success = true;
  for (const auto &snapshot : snapshots) {
    if (!snapshot.readable)
      continue;
    std::string current;
    if (!readTextFile(snapshot.path, &current)) {
      fprintf(stderr, "re-read %s failed: errno=%d (%s)\n", snapshot.path,
              errno, strerror(errno));
      success = false;
      continue;
    }
    if (current == snapshot.value)
      continue;
    if (!writeTextFile(snapshot.path, snapshot.value)) {
      fprintf(stderr, "restore %s failed: errno=%d (%s)\n", snapshot.path,
              errno, strerror(errno));
      success = false;
    }
  }
  return success;
}

bool issueIoctl(int fd, unsigned long request, const char *name) {
  int result;
  do {
    result = ioctl(fd, request);
  } while (result < 0 && errno == EINTR);
  if (result < 0) {
    fprintf(stderr, "%s failed: errno=%d (%s)\n", name, errno, strerror(errno));
    return false;
  }
  return true;
}

bool waitForMeasurement() {
  timespec remaining = kMeasurementDelay;
  while (nanosleep(&remaining, &remaining) < 0) {
    if (errno == EINTR)
      continue;
    fprintf(stderr, "nanosleep failed: errno=%d (%s)\n", errno,
            strerror(errno));
    return false;
  }
  return true;
}

int64_t monotonicNs() {
  timespec now{};
  if (clock_gettime(CLOCK_MONOTONIC, &now) < 0) {
    fprintf(stderr, "clock_gettime failed: errno=%d (%s)\n", errno,
            strerror(errno));
    return -1;
  }
  return now.tv_sec * kNanosecondsPerSecond + now.tv_nsec;
}

bool getMeasurement(int fd, int index) {
  VI530X_Measurement_Data measurement{};
  int result;
  do {
    result = ioctl(fd, VI530X_IOCTL_GET_DATA, &measurement);
  } while (result < 0 && errno == EINTR);
  if (result < 0) {
    fprintf(stderr, "GET_DATA failed: errno=%d (%s)\n", errno, strerror(errno));
    return false;
  }

  const int64_t timestampNs = monotonicNs();
  if (timestampNs < 0)
    return false;
  printf(
      "sample=%d monotonic_ns=%lld device_us=%u range_mm=%d noise=%u peak=%u "
      "confidence=%u status=%u integral=%u cg_count=%u\n",
      index, static_cast<long long>(timestampNs), measurement.timeUSec,
      measurement.RangeTof, measurement.RangeNoise, measurement.RangePeak,
      measurement.RangeConfidence, measurement.RangeStatus,
      measurement.RangeIntegral, measurement.RangeCGcount);
  return true;
}

} // namespace

int main(int argc, char **argv) {
  Mode mode = Mode::kNone;
  int sampleCount = 1;
  const option options[] = {
      {"get-only", no_argument, nullptr, 'g'},
      {"get-once", no_argument, nullptr, 'o'},
      {"stream", required_argument, nullptr, 's'},
      {"no-power-off", no_argument, nullptr, 'n'},
      {"help", no_argument, nullptr, 'h'},
      {nullptr, 0, nullptr, 0},
  };

  int selectedModes = 0;
  for (;;) {
    const int value = getopt_long(argc, argv, "gos:nh", options, nullptr);
    if (value == -1)
      break;
    switch (value) {
    case 'g':
      mode = Mode::kGetOnly;
      ++selectedModes;
      break;
    case 'o':
      mode = Mode::kGetOnce;
      ++selectedModes;
      break;
    case 's':
      mode = Mode::kStream;
      ++selectedModes;
      if (!parsePositiveCount(optarg, &sampleCount)) {
        fprintf(stderr, "invalid stream count: %s\n", optarg);
        return 2;
      }
      break;
    case 'n':
      mode = Mode::kNoPowerOff;
      ++selectedModes;
      break;
    case 'h':
      usage(argv[0]);
      return 0;
    default:
      usage(argv[0]);
      return 2;
    }
  }
  if (selectedModes != 1 || optind != argc) {
    usage(argv[0]);
    return 2;
  }

  const auto wakeState = snapshotWakeState();

  int fd;
  do {
    fd = open(kDevicePath, O_RDONLY | O_CLOEXEC);
  } while (fd < 0 && errno == EINTR);
  if (fd < 0) {
    fprintf(stderr, "open %s failed: errno=%d (%s)\n", kDevicePath, errno,
            strerror(errno));
    restoreWakeState(wakeState);
    return 1;
  }

  bool success = true;
  bool started = false;
  bool powered = false;

  if (mode != Mode::kGetOnly) {
    powered = issueIoctl(fd, VI530X_IOCTL_POWER_ON, "POWER_ON");
    success = powered && issueIoctl(fd, VI530X_IOCTL_CHIP_INIT, "CHIP_INIT");
    if (success) {
      started =
          issueIoctl(fd, VI530X_IOCTL_CONTINUOUS_START, "CONTINUOUS_START");
      success = started;
    }
  }

  const int requestedSamples = mode == Mode::kStream ? sampleCount : 1;
  for (int index = 0; success && index < requestedSamples; ++index) {
    if (mode != Mode::kGetOnly && !waitForMeasurement()) {
      success = false;
      break;
    }
    success = getMeasurement(fd, index);
  }

  if (started &&
      !issueIoctl(fd, VI530X_IOCTL_CONTINUOUS_STOP, "CONTINUOUS_STOP")) {
    success = false;
  }
  if (powered && mode != Mode::kNoPowerOff &&
      !issueIoctl(fd, VI530X_IOCTL_POWER_OFF, "POWER_OFF")) {
    success = false;
  }
  if (close(fd) < 0) {
    fprintf(stderr, "close %s failed: errno=%d (%s)\n", kDevicePath, errno,
            strerror(errno));
    success = false;
  }
  if (!restoreWakeState(wakeState))
    success = false;
  return success ? 0 : 1;
}
