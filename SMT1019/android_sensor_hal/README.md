# SMT1019 Panel - WF2489T RK3576S Android 14 Sensors

## What is this?

This panel, is availble with either a camrea or a proximity sensor.
Both versions have a Temperature and Humidity sensor built in too.

However, these sensors are not integrated into the Android HAL, so Android
apps cannot read proximity, temperature or humidity events. Luckilly, the
tablet's firmware does include all of the required drivers for interfacing
with the hardware. The sample apps and built-in MQTT service on the device
talk directly to the drivers rather than through the Android HAL.

What this project does is expose the panel's ambient-air temperature, 
relative-humidity and proximity sensor measurements to ordinary Android
applications through `SensorManager`, using the existing Rockchip Android
14 AIDL Sensors HAL.

## Will this work on the Camera version?

Not this version of the compiled binaries, not really. This HAL assumes you
have the proximity sensor hardware. However, you can compile a non-proximity
version (see below) by editing the board parameters.

Interestingly, the Ambient Light sensor on the Camera-only device _also_
has proximity sensing functionality, similar to the one on the YC-SM41P.
Potentially it could be enabled by installing drivers and fiddling the
device tree like I did in that project. However, that work has not been
attempted (yet...).

## Building

I've built the HAL already and included it here, so you don't have to.
You'll want to make sure you have the same firmware version as me before
applying any changes.

### Target baseline

| Item | Observed value |
| --- | --- |
| Product | Electron/Apolosign WF2489T (`rk3576_u`) |
| SoC | Rockchip RK3576S |
| Android | 14 / API 34 / userdebug |
| Build fingerprint | `Apolosign/WF2489T/WF2489T:14/UQ1A.240205.004.B1/202407:userdebug/release-keys` |
| Sensors HAL service | `android.hardware.sensors.ISensors/default` |
| HAL process | `android.hardware.sensors-service.rockchip` |
| HAL executable | `/apex/com.rockchip.hardware.sensors/bin/hw/android.hardware.sensors-service.rockchip` |
| HAL SELinux domain | `u:r:hal_sensors_default:s0` |
| Interface library | AIDL `android.hardware.sensors-V2-ndk.so` |

# WF2489T RK3576S Android 14 Sensors HAL package

The `implementation/` directory preserves the WF2489T Sensors HAL work without forking the
multi-repository Android tree. It contains:

- `source-overlay/`: complete replacement copies of every build-relevant file
  changed from the published Radxa Android 14 RKR6 source code. This is close
  enough to the base Rockchip SDK that it can successfully build binaries for
  the SMT1019 device.
- `artifacts/com.rockchip.hardware.sensors.apex`: the reusable arm64 APEX built
  for the device to enable the sensors in Android.
- `artifacts/tools/`: stripped arm64 builds of the various sensor tools, the
  SensorManager proximity client, and the environmental conversion/filtering
  unit test.
- `artifacts/SHA256SUMS` and `artifacts/BUILD_INFO.txt`: integrity and build
  provenance for the binary.

There are deliberately no install scripts. The commands below make every
target mutation visible and leave a host-side backup suitable for rollback.

## Resulting sensor inventory

| Handle | Android sensor | Input ABI |
| ---: | --- | --- |
| 1 | Accelerometer | existing Rockchip implementation |
| 2 | VI530x proximity | `/dev/vi530x` plus the `vi530x` input device |
| 3 | Light | existing Rockchip implementation |
| 4 | Ambient temperature | input name `sun-ths`, `EV_ABS/ABS_THROTTLE` |
| 5 | Relative humidity | input name `sun-hum`, `EV_ABS/0x1d` |

Temperature and humidity use a rolling mean over the most recent 16 valid
samples. Until the window fills, the mean uses all available samples. The
window resets on activation so the required initial event remains immediate.
Filtered values are reported after a change of at least `0.1 C` or `0.1% RH`
from the last report. Humidity is rounded to one decimal place.

## Continue at your own risk

It's unlikely that you will brick your device, but some of these commands
can cause damage if you do it wrong. Beware!

The following installation commands are written for Windows PowerShell, where
ADB can see the USB-connected panel. Start in Android SDK `platform-tools` and
define the artifact and a timestamped backup directory:

```powershell
$Apex = '<path to repo>\yc-sm41p-tools\SMT1019\android_sensor_hal\implementation\artifacts\com.rockchip.hardware.sensors.apex'
$Backup = Join-Path $PWD ('sensors-apex-backup-' + (Get-Date -Format 'yyyyMMdd-HHmmss'))
New-Item -ItemType Directory -Path $Backup | Out-Null
```

Adjust the path if the repository is checked out elsewhere. Confirm the
preserved file's hash:

```powershell
(Get-FileHash -Algorithm SHA256 -LiteralPath $Apex).Hash.ToLowerInvariant()
```

It must match the value in `artifacts/SHA256SUMS`.

### 1. Identify and back up the target

Connect your device with ADB. You can use USB or Ethernet. The checks and pulls below do not change any vendor files:

```powershell
adb devices
adb shell getprop ro.product.device
adb shell getprop ro.build.fingerprint
adb shell getenforce
adb shell getprop init.svc.vendor.sensors-default

adb root
adb wait-for-device
adb pull /vendor/apex/com.rockchip.hardware.sensors.apex "$Backup\com.rockchip.hardware.sensors.apex"

```

The expected target is the Electron/Apolosign WF2489T (`rk3576_u`) Android 14
userdebug firmware. Stop if a different product is connected.

An individual `adb pull` will fail harmlessly if that optional file is absent.

### 2. Make the vendor overlay writable

Inspect the current vendor mount:

```powershell
adb shell "grep ' /vendor ' /proc/mounts"
```

- If it shows `overlay /vendor overlay rw,`, continue without remounting.
- If it shows an existing vendor overlay mounted `ro`, run:

  ```powershell
  adb remount vendor
  ```

- If no vendor OverlayFS exists, create the userdebug remount overlay. This may
  reboot the panel:

  ```powershell
  adb remount -R
  adb wait-for-device
  adb root
  adb wait-for-device
  adb remount vendor
  ```

Verify that `/vendor` is now an `rw` overlay before writing anything:

```powershell
adb shell "grep ' /vendor ' /proc/mounts"
```

### 3. Install the signed APEX

Stage the candidate, stop only the Sensors HAL, and copy it into the vendor
overlay:

```powershell
adb push $Apex /data/local/tmp/com.rockchip.hardware.sensors.apex
adb shell stop vendor.sensors-default
adb shell cp /data/local/tmp/com.rockchip.hardware.sensors.apex /vendor/apex/com.rockchip.hardware.sensors.apex
adb shell chown root:root /vendor/apex/com.rockchip.hardware.sensors.apex
adb shell chmod 0644 /vendor/apex/com.rockchip.hardware.sensors.apex
adb shell restorecon /vendor/apex/com.rockchip.hardware.sensors.apex
```

Flush writes and verify the target copy's hash before rebooting:

```powershell
adb shell sync
adb shell sha256sum /vendor/apex/com.rockchip.hardware.sensors.apex
```

The device hash must equal `artifacts/SHA256SUMS`. Do not reboot on a mismatch;
restore the backup first.

### 4. Reboot and validate

```powershell
adb reboot
adb wait-for-device
adb root
adb wait-for-device

adb shell getprop init.svc.vendor.sensors-default
adb shell sha256sum /vendor/apex/com.rockchip.hardware.sensors.apex
adb shell "grep android.hardware.sensors-service /proc/self/mountinfo"
adb shell dumpsys sensorservice
adb shell getenforce
adb shell "dmesg | grep -i 'avc:.*hal_sensors'"
```

The service should be `running`, the obsolete executable bind mount should be
absent, and `dumpsys sensorservice` should enumerate the accelerometer,
VI530x proximity, light, ambient-temperature, and relative-humidity sensors
with handles 1 through 5.

Replacing the APEX cannot change SELinux policy already loaded by the panel.
The source overlay contains the narrow RKR6 product policy needed when building
a complete image. On an APEX-only installation, check enforcing mode and AVC
output rather than assuming the source policy has been installed.

## Manual rollback

Use the same remount decision from step 2, then restore the APEX backup through
`/data/local/tmp`:

```powershell
$Backup = 'C:\path\to\sensors-apex-backup-yyyyMMdd-HHmmss'

adb root
adb wait-for-device
adb remount vendor
adb push "$Backup\com.rockchip.hardware.sensors.apex" /data/local/tmp/com.rockchip.hardware.sensors.rollback.apex
adb shell stop vendor.sensors-default
adb shell cp /data/local/tmp/com.rockchip.hardware.sensors.rollback.apex /vendor/apex/com.rockchip.hardware.sensors.apex
adb shell chown root:root /vendor/apex/com.rockchip.hardware.sensors.apex
adb shell chmod 0644 /vendor/apex/com.rockchip.hardware.sensors.apex
adb shell restorecon /vendor/apex/com.rockchip.hardware.sensors.apex
```

Finish the rollback:

```powershell
adb shell sync
adb reboot
adb wait-for-device
adb shell getprop init.svc.vendor.sensors-default
adb shell dumpsys sensorservice
```

# If you want to build from source

The overlay was captured against these official RKR6 project revisions:

```text
hardware/rockchip/sensor: 81beadd (android-14.0-mid-rkr6)
device/rockchip/common:    9e6765fd (radxa_andorid14_rkr6)
device/rockchip/rk3576:    e6f577e (radxa_android14_rkr6)
```

The `device/rockchip/common` remote branch really is spelled `andorid` in the
source checkout. The overlay contains full files, not context-sensitive patch
hunks. Apply it directly only to those RKR6 baselines or a checkout known to be
equivalent. On a newer tree, compare and merge the files instead of silently
overwriting upstream changes.

From WSL, set the path to the Android checkout and inspect its starting state:

```bash
cd /path/to/radxa-android-rkr6
repo status

git -C hardware/rockchip/sensor rev-parse --short HEAD
git -C device/rockchip/common rev-parse --short HEAD
git -C device/rockchip/rk3576 rev-parse --short HEAD
```

Copy the preserved files over the checkout root. The explicit mode settings
avoid inheriting executable bits from the Windows-mounted repository:

```bash
rsync -r --chmod=D755,F644 \
  ~/repos/yc-sm41p-tools/temperature_humidity_sensors/investigations/wf2489t-rk3576-a14/implementation/source-overlay/ \
  ./
chmod 755 device/rockchip/rk3576/rk3576s_u/BoardConfig.mk
```

Review exactly what changed:

```bash
git -C hardware/rockchip/sensor status --short
git -C hardware/rockchip/sensor diff --check
git -C device/rockchip/common status --short
git -C device/rockchip/common diff --check
git -C device/rockchip/rk3576 status --short
git -C device/rockchip/rk3576 diff --check
```


Build the service, focused test binary, and signed APEX:

```bash
source build/envsetup.sh
lunch rk3576s_u-userdebug
m android.hardware.sensors-service.rockchip \
  environmental_sensor_conversion_test \
  vi530x_probe \
  vi530x_sensor_test \
  com.rockchip.hardware.sensors
```

The deployable output is:

```text
out/target/product/rk3576s_u/vendor/apex/com.rockchip.hardware.sensors.apex
```

The focused test is an arm64 target binary. Building it verifies compilation;
run it on a compatible target when executing the full validation matrix.


# Recovered kernel input ABI

The environmental channels are virtual Linux input devices. They are not
currently exported through IIO or environmental hwmon nodes.

## Ambient temperature

| Field | Value |
| --- | --- |
| Stable input name | `sun-ths` |
| Current node | `/dev/input/event9` (not stable across boots/builds) |
| Event type | `EV_ABS` |
| Event code | `ABS_THROTTLE` (`0x06`) |
| Kernel range | `-4000` to `12500` |
| Conversion | `raw / 100.0f` degrees Celsius |
| Observed example | `2897` = `28.97 C` |
| Approximate cadence | 1 event/second followed by `SYN_REPORT` |

## Relative humidity

| Field | Value |
| --- | --- |
| Stable input name | `sun-hum` |
| Current node | `/dev/input/event10` (not stable across boots/builds) |
| Event type | `EV_ABS` |
| Event code | `0x1d` (unnamed in the device's `getevent` output) |
| Kernel range | `0` to `10000` |
| Conversion | `raw / 100.0f` percent relative humidity |
| Observed example | `3529` = `35.29% RH` |
| Approximate cadence | 1 event/second followed by `SYN_REPORT` |

