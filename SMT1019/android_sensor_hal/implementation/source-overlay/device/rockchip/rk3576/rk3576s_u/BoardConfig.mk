#
# Copyright 2023 The Android Open-Source Project
#
# Licensed under the Apache License, Version 2.0 (the "License");
# you may not use this file except in compliance with the License.
# You may obtain a copy of the License at
#
#      http://www.apache.org/licenses/LICENSE-2.0
#
# Unless required by applicable law or agreed to in writing, software
# distributed under the License is distributed on an "AS IS" BASIS,
# WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
# See the License for the specific language governing permissions and
# limitations under the License.
include device/rockchip/rk3576/BoardConfig.mk

BUILD_WITH_GO_OPT := false
BOARD_BUILD_GKI := false
TARGET_BOARD_CPU := RK3576S

#64-bit onlye
DEVICE_IS_64BIT_ONLY := true
TARGET_2ND_ARCH :=
TARGET_2ND_ARCH_VARIANT :=
TARGET_2ND_CPU_ABI :=
TARGET_2ND_CPU_ABI2 :=
TARGET_2ND_CPU_VARIANT :=


PRODUCT_KERNEL_DTS := rk3576s-tablet-v10
PRODUCT_KERNEL_CONFIG += pcie_wifi.config

# WF2489T sensor inventory confirmed on the live RK3576S panel.
BOARD_GRAVITY_SENSOR_SUPPORT := true
BOARD_COMPASS_SENSOR_SUPPORT := false
BOARD_SENSOR_COMPASS_AK8963-64 := false
BOARD_GYROSCOPE_SENSOR_SUPPORT := false
BOARD_PROXIMITY_SENSOR_SUPPORT := true
BOARD_VI530X_PROXIMITY_SENSOR_SUPPORT := true
BOARD_LIGHT_SENSOR_SUPPORT := true
BOARD_PRESSURE_SENSOR_SUPPORT := false
BOARD_TEMPERATURE_SENSOR_SUPPORT := false
BOARD_TEMPERATURE_HUMIDITY_SENSOR_SUPPORT := true

# The live accelerometer is gs_kxtj9/kxtj2, not MXC6655XA.
BOARD_GSENSOR_MXC6655XA_SUPPORT := false
BOARD_CAMERA_SUPPORT_EXT := true
BOARD_HS_ETHERNET := true

BOARD_SEPOLICY_DIRS += $(TARGET_DEVICE_DIR)/sepolicy
