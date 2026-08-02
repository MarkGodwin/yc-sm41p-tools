/* Copyright 2026 */
#include "sensors-impl/EnvironmentalSensor.h"

#include <gtest/gtest.h>

namespace aidl::android::hardware::sensors {

TEST(EnvironmentalSensorTest, ConvertsSignedCentiDegrees) {
  EXPECT_FLOAT_EQ(-40.0f, environmentalRawToValue(-4000));
  EXPECT_FLOAT_EQ(-0.01f, environmentalRawToValue(-1));
  EXPECT_FLOAT_EQ(28.97f, environmentalRawToValue(2897));
}

TEST(EnvironmentalSensorTest, ConvertsCentiPercent) {
  EXPECT_FLOAT_EQ(0.0f, environmentalRawToValue(0));
  EXPECT_FLOAT_EQ(35.29f, environmentalRawToValue(3529));
  EXPECT_FLOAT_EQ(100.0f, environmentalRawToValue(10000));
}

TEST(EnvironmentalSensorTest, RoundsHumidityToOneDecimalPlace) {
  EXPECT_FLOAT_EQ(35.2f, environmentalRawToValue(3524, 10));
  EXPECT_FLOAT_EQ(35.3f, environmentalRawToValue(3525, 10));
  EXPECT_FLOAT_EQ(100.0f, environmentalRawToValue(10000, 10));
}

TEST(EnvironmentalSensorTest, AppliesDeadbandFromLastReportedValue) {
  EXPECT_FALSE(environmentalRawChangeAtLeast(30009, 30000, 10));
  EXPECT_FALSE(environmentalRawChangeAtLeast(29991, 30000, 10));
  EXPECT_TRUE(environmentalRawChangeAtLeast(30010, 30000, 10));
  EXPECT_TRUE(environmentalRawChangeAtLeast(29990, 30000, 10));
}

TEST(EnvironmentalSensorTest, AveragesAvailableSamplesDuringWindowFill) {
  EnvironmentalRollingAverage average;
  EXPECT_EQ(1000, average.addSample(1000));
  EXPECT_EQ(1005, average.addSample(1010));
  EXPECT_EQ(1010, average.addSample(1020));
}

TEST(EnvironmentalSensorTest, RollsOverAfterSixteenSamples) {
  EnvironmentalRollingAverage average;
  for (std::size_t i = 0; i < EnvironmentalRollingAverage::kWindowSize; ++i)
    EXPECT_EQ(1000, average.addSample(1000));

  // Replacing one 1000 sample with 1160 raises a 16-sample mean by 10.
  EXPECT_EQ(1010, average.addSample(1160));
}

TEST(EnvironmentalSensorTest, RoundsNegativeAveragesSymmetrically) {
  EnvironmentalRollingAverage average;
  EXPECT_EQ(-1, average.addSample(-1));
  EXPECT_EQ(-2, average.addSample(-2));
}

} // namespace aidl::android::hardware::sensors
