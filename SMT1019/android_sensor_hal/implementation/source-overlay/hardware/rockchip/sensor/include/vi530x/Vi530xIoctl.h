/*
 * Recovered Evisionics VI530x userspace ABI.
 *
 * Calibration layouts are retained for ABI completeness, but neither the
 * Android HAL nor its diagnostic probe has calibration call sites.
 */
#pragma once

#include <cstddef>
#include <cstdint>

#include <linux/ioctl.h>

struct VI530X_Measurement_Data {
  int16_t RangeTof;
  uint8_t reserved02[2];
  uint32_t timeUSec;
  uint32_t RangeNoise;
  uint32_t RangePeak;
  uint32_t RangeConfidence;
  uint8_t RangeStatus;
  uint8_t reserved15[3];
  uint32_t RangeIntegral;
  uint16_t RangeCGcount;
  uint8_t reserved1e[2];
};

struct VI530X_XTALK_Calib_Data {
  int8_t xtalk_cal;
  uint8_t reserved01;
  uint16_t xtalk_peak;
  uint8_t maxratio;
  uint8_t reserved05;
};

struct VI530X_OFFSET_Calib_Data {
  int16_t offset_cal;
};

struct VI530X_XTALK_Config_Data {
  int8_t xtalk_cal;
  uint8_t maxratio;
};

static_assert(sizeof(VI530X_Measurement_Data) == 0x20);
static_assert(offsetof(VI530X_Measurement_Data, timeUSec) == 0x04);
static_assert(offsetof(VI530X_Measurement_Data, RangeConfidence) == 0x10);
static_assert(offsetof(VI530X_Measurement_Data, RangeIntegral) == 0x18);
static_assert(sizeof(VI530X_XTALK_Calib_Data) == 6);

#define VI530X_IOCTL_XTALK_TRIM _IOR('p', 0x02, VI530X_XTALK_Calib_Data)
#define VI530X_IOCTL_XTALK_CONFIG _IOW('p', 0x03, VI530X_XTALK_Config_Data)
#define VI530X_IOCTL_OFFSET_CALIB _IOR('p', 0x04, VI530X_OFFSET_Calib_Data)
#define VI530X_IOCTL_OFFSET_CONFIG _IOW('p', 0x05, VI530X_OFFSET_Calib_Data)
#define VI530X_IOCTL_POWER_ON _IO('p', 0x06)
#define VI530X_IOCTL_CHIP_INIT _IO('p', 0x07)
#define VI530X_IOCTL_CONTINUOUS_START _IO('p', 0x08)
#define VI530X_IOCTL_CONTINUOUS_STOP _IO('p', 0x09)
#define VI530X_IOCTL_GET_DATA _IOR('p', 0x0a, VI530X_Measurement_Data)
#define VI530X_IOCTL_POWER_OFF _IO('p', 0x0b)

static_assert(VI530X_IOCTL_POWER_ON == 0x00007006UL);
static_assert(VI530X_IOCTL_XTALK_TRIM == 0x80067002UL);
static_assert(VI530X_IOCTL_XTALK_CONFIG == 0x40027003UL);
static_assert(VI530X_IOCTL_OFFSET_CALIB == 0x80027004UL);
static_assert(VI530X_IOCTL_OFFSET_CONFIG == 0x40027005UL);
static_assert(VI530X_IOCTL_CHIP_INIT == 0x00007007UL);
static_assert(VI530X_IOCTL_CONTINUOUS_START == 0x00007008UL);
static_assert(VI530X_IOCTL_CONTINUOUS_STOP == 0x00007009UL);
static_assert(VI530X_IOCTL_GET_DATA == 0x8020700aUL);
static_assert(VI530X_IOCTL_POWER_OFF == 0x0000700bUL);
