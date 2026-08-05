# WF2489T Android 14 Wallpanel RGB LED bridge

This investigation now contains an optional, WF2489T-specific root daemon for
the border RGB LEDs. `wallpanel-ledd` is manually installed into the existing
vendor OverlayFS. Wallpanel remains an ordinary APK and enables its generic RGB
integration only after the versioned socket handshake succeeds.

The implementation is intentionally limited to steady RGB and off. It does not
provide flashing, fades, persistence across daemon/device restarts,
notification arbitration, or a local settings UI. The firmware's
`iot_mqtt_client` and factory LED controls must remain disabled while the daemon
owns the hardware.

## Validation status

The host-side fake-backend tests pass, and the arm64/API 34 binaries build with
a standalone Android NDK. Live testing on the target fingerprint confirmed the
device open mode, immediate-integer ioctl convention, R/G/B command ordering,
off command, state after device close, and primary/mixed colours. The driver
uses native channel levels 0 through 15: native 1 was dim, native 15 was bright,
and raw 127/255 produced no visible output despite successful ioctl returns.
Suspend/resume remains a manual validation item.

## Target baseline and prerequisites

| Item | Required/observed value |
| --- | --- |
| Product | Electron/Apolosign WF2489T (`rk3576_u`) |
| SoC | Rockchip RK3576S |
| Android | 14 / API 34 / userdebug |
| Build fingerprint | `Apolosign/WF2489T/WF2489T:14/UQ1A.240205.004.B1/202407:userdebug/release-keys` |
| LED device | `/dev/ledjni` |
| ADB | root-capable |
| Vendor filesystem | persistent OverlayFS, writable for installation |
| SELinux | **Permissive** |

No SELinux policy is included. The shipped development firmware is assumed to
remain permissive. If `adb shell getenforce` reports `Enforcing`, stop: DAC
permissions alone are not enough, and this package deliberately does not add
the device/socket/service policy an enforcing build requires.

Android init still requires a service domain to be selected even while policy
enforcement is disabled. The init definition therefore reuses this firmware's
existing `u:r:shell:s0` domain, following its root `zigbee_gw` vendor-service
precedent. This is not a substitute for dedicated policy and must not be used
to claim support for enforcing builds.

## Design and protocol

Init installs the daemon as `/vendor/bin/wallpanel-ledd`, starts service
`vendor.wallpanel-ledd` as root, and creates the world-connectable stream socket
`/dev/socket/wallpanel_led`. World-connectable does not mean world-authorized:
the daemon obtains `SO_PEERCRED` for every connection and permits only UID 0 or
the UIDs currently listed for `xyz.wallpanel.app` and
`xyz.wallpanel.app.debug` in `/data/system/packages.list`. Package-list read or
parse failures fail closed.

The daemon opens `/dev/ledjni` once with the factory JNI's read-only,
`O_NOCTTY` mode. Its public RGB values remain 0 through 255 and are scaled onto
the device's native 0 through 15 range; every nonzero public value remains
nonzero. It sends red, green, then blue through commands `0xA1`, `0xA2`, and
`0xA3`; `0x99` turns the controller off. Black is normalized to off. An ioctl
failure is logged, and any failed RGB sequence is followed by an off attempt.
Startup and clean shutdown set the LEDs off.
Successful requested state is retained in daemon memory across app socket
disconnects, but is deliberately lost on daemon or device restart.

Each connection carries one ASCII request of at most 128 bytes, terminated by
a newline:

```text
HELLO 1                  -> OK 1 RGB
GET                      -> STATE OFF
GET                      -> STATE ON <red> <green> <blue>
SET <red> <green> <blue> -> OK
OFF                      -> OK
```

Failures are `ERR <code>`, where code is one of `BAD_REQUEST`, `RANGE`,
`UNAUTHORIZED`, `DEVICE_UNAVAILABLE`, `IO`, or `UNSUPPORTED_VERSION`.

## Source layout and tests

The implementation is in [`implementation`](implementation):

- `src/` and `include/`: daemon, protocol/controller, real ioctl backend, and
  diagnostic client;
- `init/wallpanel-ledd.rc`: init service and init-created socket;
- `tests/daemon_tests.cpp`: dependency-free host tests using a fake backend;
- `scripts/build-android.sh`: reproducible arm64/API 34 NDK build;
- `artifacts/`: candidate binaries, hashes, and provenance.

Build and run the host tests:

```bash
cmake -S implementation -B /tmp/wallpanel-ledd-host -DCMAKE_BUILD_TYPE=Debug
cmake --build /tmp/wallpanel-ledd-host --parallel
ctest --test-dir /tmp/wallpanel-ledd-host --output-on-failure
```

Build with an NDK that supports API 34 (r26 or newer; the preserved build uses
r27c):

```bash
implementation/scripts/build-android.sh "$ANDROID_NDK_ROOT"
sha256sum -c implementation/artifacts/SHA256SUMS
```

This is an NDK/CMake build and does not use the Rockchip Android SDK. Only
Bionic/POSIX and `liblog` are linked; libc++ is static. `SOURCE_FILES.txt` lists
the build-relevant source set.

## 1. Identify the panel and inspect prerequisites

The commands below use Windows PowerShell from Android SDK `platform-tools`.
Connect by USB or Ethernet, then run read-only checks:

```powershell
adb devices
adb root
adb wait-for-device
adb shell getprop ro.product.device
adb shell getprop ro.build.fingerprint
adb shell getenforce
adb shell ls -lZ /dev/ledjni
adb shell cat /proc/misc
adb shell "grep ' /vendor ' /proc/mounts"
adb shell pm list packages -U xyz.wallpanel.app
adb shell pm list packages -U xyz.wallpanel.app.debug
```

Stop if the product/fingerprint differs without first re-establishing the
hardware ABI. Stop if `/dev/ledjni` is absent, root ADB is unavailable, SELinux
is enforcing, or persistent vendor OverlayFS cannot be enabled. Confirm the
built-in MQTT service and any factory LED test are stopped before direct tests.

Define local paths and verify the preserved hashes:

```powershell
$Impl = '<path-to-repo>\yc-sm41p-tools\SMT1019\border_notification_leds\implementation'
$Daemon = Join-Path $Impl 'artifacts\wallpanel-ledd'
$Ledctl = Join-Path $Impl 'artifacts\wallpanel-ledctl'
$InitRc = Join-Path $Impl 'init\wallpanel-ledd.rc'
$Backup = Join-Path $PWD ('wallpanel-ledd-backup-' + (Get-Date -Format 'yyyyMMdd-HHmmss'))
New-Item -ItemType Directory -Path $Backup | Out-Null

Get-Content (Join-Path $Impl 'artifacts\SHA256SUMS')
(Get-FileHash -Algorithm SHA256 -LiteralPath $Daemon).Hash.ToLowerInvariant()
(Get-FileHash -Algorithm SHA256 -LiteralPath $Ledctl).Hash.ToLowerInvariant()
```

## 2. Confirm the live ioctl ABI first

Push only the diagnostic binary to temporary storage. Do not install the daemon
yet:

```powershell
adb push $Ledctl /data/local/tmp/wallpanel-ledctl
adb shell chown root:root /data/local/tmp/wallpanel-ledctl
adb shell chmod 0755 /data/local/tmp/wallpanel-ledctl
adb shell /data/local/tmp/wallpanel-ledctl device off
```

Exercise representative public-protocol primary and mixed colours, including
the boundary values. `device set` applies the same 0-255 to native 0-15 scaling
as the daemon. Visually record every result:

```powershell
adb shell /data/local/tmp/wallpanel-ledctl device set 1 0 0
adb shell /data/local/tmp/wallpanel-ledctl device set 0 1 0
adb shell /data/local/tmp/wallpanel-ledctl device set 0 0 1
adb shell /data/local/tmp/wallpanel-ledctl device set 127 0 0
adb shell /data/local/tmp/wallpanel-ledctl device set 0 127 0
adb shell /data/local/tmp/wallpanel-ledctl device set 0 0 127
adb shell /data/local/tmp/wallpanel-ledctl device set 255 0 0
adb shell /data/local/tmp/wallpanel-ledctl device set 0 255 0
adb shell /data/local/tmp/wallpanel-ledctl device set 0 0 255
adb shell /data/local/tmp/wallpanel-ledctl device set 1 127 255
adb shell /data/local/tmp/wallpanel-ledctl device set 255 127 1
adb shell /data/local/tmp/wallpanel-ledctl device set 0 0 0
adb shell /data/local/tmp/wallpanel-ledctl device off
```

Each command opens, writes, reports success/failure, and closes the device. This
also tests whether state survives closing `/dev/ledjni`. Confirm that `0 0 0`
and `off` are visually equivalent. Capture kernel and log output and the raw
return behaviour if anything differs:

```powershell
adb shell /data/local/tmp/wallpanel-ledctl device ioctl 0xA1 1
adb shell /data/local/tmp/wallpanel-ledctl device ioctl 0xA1 15
adb shell /data/local/tmp/wallpanel-ledctl device ioctl 0xA2 15
adb shell /data/local/tmp/wallpanel-ledctl device ioctl 0xA3 15
adb shell /data/local/tmp/wallpanel-ledctl device ioctl 0x99 0
adb shell dmesg | Select-String -Pattern 'led|ioctl' -CaseSensitive:$false
```

Test suspend/resume while a mixed colour is active:

```powershell
adb shell /data/local/tmp/wallpanel-ledctl device set 255 127 1
adb shell input keyevent KEYCODE_SLEEP
Start-Sleep -Seconds 10
adb shell input keyevent KEYCODE_WAKEUP
adb shell /data/local/tmp/wallpanel-ledctl device off
```

Do not continue until the observations confirm R/G/B ordering, public 0-255 to
native 0-15 scaling, non-negative ioctl success, state after close,
suspend/resume behaviour, and that no hidden initialization or shutdown
sequence is required.

## 3. Back up both possible vendor files

The installation owns exactly these two vendor paths:

```text
/vendor/bin/wallpanel-ledd
/vendor/etc/init/wallpanel-ledd.rc
```

Record whether each exists and pull any existing copy before remounting:

```powershell
adb shell ls -lZ /vendor/bin/wallpanel-ledd /vendor/etc/init/wallpanel-ledd.rc
adb pull /vendor/bin/wallpanel-ledd "$Backup\wallpanel-ledd"
adb pull /vendor/etc/init/wallpanel-ledd.rc "$Backup\wallpanel-ledd.rc"
adb shell sha256sum /vendor/bin/wallpanel-ledd /vendor/etc/init/wallpanel-ledd.rc
```

An individual `adb pull` or `sha256sum` failure is expected when a file did not
previously exist. Write that fact into a note in `$Backup`; rollback must remove
that path rather than invent a backup.

## 4. Make the existing vendor overlay writable

Inspect the mount result already collected:

- If `/vendor` is an `overlay` mount with `rw`, continue.
- If an existing overlay is read-only, run `adb remount vendor`.
- If no overlay exists, create the normal userdebug remount overlay with
  `adb remount -R`; this may reboot the device.

```powershell
adb remount -R
adb wait-for-device
adb root
adb wait-for-device
adb remount vendor
adb shell "grep ' /vendor ' /proc/mounts"
```

Do not copy files until the final output shows a writable persistent vendor
overlay.

## 5. Install the two vendor files manually

Stage both candidates, stop an older instance if present, then copy explicitly:

```powershell
adb push $Daemon /data/local/tmp/wallpanel-ledd
adb push $InitRc /data/local/tmp/wallpanel-ledd.rc
adb shell stop vendor.wallpanel-ledd
adb shell cp /data/local/tmp/wallpanel-ledd /vendor/bin/wallpanel-ledd
adb shell cp /data/local/tmp/wallpanel-ledd.rc /vendor/etc/init/wallpanel-ledd.rc
adb shell chown root:root /vendor/bin/wallpanel-ledd
adb shell chown root:root /vendor/etc/init/wallpanel-ledd.rc
adb shell chmod 0755 /vendor/bin/wallpanel-ledd
adb shell chmod 0644 /vendor/etc/init/wallpanel-ledd.rc
adb shell restorecon /vendor/bin/wallpanel-ledd
adb shell restorecon /vendor/etc/init/wallpanel-ledd.rc
adb shell sha256sum /vendor/bin/wallpanel-ledd
adb shell sha256sum /vendor/etc/init/wallpanel-ledd.rc
adb shell sync
```

Compare the daemon hash with `artifacts/SHA256SUMS` and the init hash with the
host result below. Do not reboot on a mismatch:

```powershell
(Get-FileHash -Algorithm SHA256 -LiteralPath $InitRc).Hash.ToLowerInvariant()
```

Init reads vendor `.rc` files only during boot, so reboot after both hashes
match:

```powershell
adb reboot
adb wait-for-device
adb root
adb wait-for-device
```

## 6. Validate daemon, socket, and access control

```powershell
adb shell getprop init.svc.vendor.wallpanel-ledd
adb shell pidof wallpanel-ledd
adb shell ls -lZ /dev/socket/wallpanel_led /dev/ledjni
adb shell logcat -d -s wallpanel-ledd
adb shell /data/local/tmp/wallpanel-ledctl bridge HELLO 1
adb shell /data/local/tmp/wallpanel-ledctl bridge GET
adb shell /data/local/tmp/wallpanel-ledctl bridge SET 1 127 255
adb shell /data/local/tmp/wallpanel-ledctl bridge GET
adb shell /data/local/tmp/wallpanel-ledctl bridge OFF
```

Expected handshake output is `OK 1 RGB`. A normal `adb shell` process has shell
UID rather than root and must receive `ERR UNAUTHORIZED`; run the bridge checks
through a root shell if this firmware's `adb root` does not make individual
shell commands UID 0. Explicitly verify rejection with `su shell` where
available:

```powershell
adb shell su shell /data/local/tmp/wallpanel-ledctl bridge HELLO 1
```

Test init restart without expecting state persistence:

```powershell
adb shell /data/local/tmp/wallpanel-ledctl bridge SET 255 127 1
adb shell 'kill -9 $(pidof wallpanel-ledd)'
Start-Sleep -Seconds 3
adb shell getprop init.svc.vendor.wallpanel-ledd
adb shell pidof wallpanel-ledd
adb shell /data/local/tmp/wallpanel-ledctl bridge GET
```

The service should return to `running`, and `GET` should return `STATE OFF`.

## 7. Validate Wallpanel, HTTP, MQTT, and Home Assistant

Install the independently built Wallpanel APK (release package
`xyz.wallpanel.app` or debug package `xyz.wallpanel.app.debug`), restart its
service, and inspect its logs. No app configuration switch is needed: support is
runtime-detected.

```powershell
adb shell pm list packages -U xyz.wallpanel.app
adb shell pm list packages -U xyz.wallpanel.app.debug
adb shell am force-stop xyz.wallpanel.app
adb shell monkey -p xyz.wallpanel.app 1
adb shell logcat -d | Select-String -Pattern 'RGB light bridge|wallpanel-ledd'
```

Validate HTTP command/state parity using the configured address and port:

```powershell
$Panel = 'http://panel-address:2971'
Invoke-RestMethod -Method Post -Uri "$Panel/api/command" -ContentType 'application/json' -Body '{"rgbLight":{"state":"ON","color":{"r":255,"g":128,"b":0}}}'
Invoke-RestMethod -Uri "$Panel/api/state"
Invoke-RestMethod -Method Post -Uri "$Panel/api/command" -ContentType 'application/json' -Body '{"rgbLight":{"state":"OFF"}}'
```

The state response always contains `rgbLightAvailable`; when true it also
contains `rgbLight` with `state`, `color_mode`, and `color.r/g/b`. Invalid payloads and
unavailable bridges return command result `false` without affecting other
Wallpanel functions.

With Wallpanel MQTT configured, validate both command paths and retained state:

```text
publish <base>command      {"rgbLight":{"state":"ON","color":{"r":255,"g":128,"b":0}}}
observe <base>state        ... "rgbLightAvailable":true ...
publish <base>rgbLight/set {"state":"OFF"}
observe <base>rgbLight     {"state":"OFF"}
```

When Home Assistant discovery is enabled and the bridge is available, Wallpanel
publishes a retained JSON-schema RGB light entity at:

```text
<discovery-prefix>/light/<client-id>/rgbLight/config
```

Use Home Assistant to turn it on/off and choose several RGB colours, then verify
the `<base>rgbLight` state. Stop the daemon and issue another command; Wallpanel
must mark `rgbLightAvailable` false, leave unrelated features running, and
unpublish the retained discovery config. Init normally restarts the daemon, and
Wallpanel's retry probe should rediscover it.

Finally, set a colour, force-stop/restart Wallpanel, and confirm `GET` still
reports the requested colour. Rebooting or killing the daemon must instead
reset it to off. Also run Wallpanel without either vendor file installed to
confirm the missing bridge is silent and harmless.

## Manual upgrade

Build and hash the new candidate, repeat the prerequisite and backup checks,
then stop the service and replace only the same two files:

```powershell
adb root
adb wait-for-device
adb remount vendor
adb push $Daemon /data/local/tmp/wallpanel-ledd
adb push $InitRc /data/local/tmp/wallpanel-ledd.rc
adb shell stop vendor.wallpanel-ledd
adb shell cp /data/local/tmp/wallpanel-ledd /vendor/bin/wallpanel-ledd
adb shell cp /data/local/tmp/wallpanel-ledd.rc /vendor/etc/init/wallpanel-ledd.rc
adb shell chown root:root /vendor/bin/wallpanel-ledd /vendor/etc/init/wallpanel-ledd.rc
adb shell chmod 0755 /vendor/bin/wallpanel-ledd
adb shell chmod 0644 /vendor/etc/init/wallpanel-ledd.rc
adb shell restorecon /vendor/bin/wallpanel-ledd /vendor/etc/init/wallpanel-ledd.rc
adb shell sha256sum /vendor/bin/wallpanel-ledd /vendor/etc/init/wallpanel-ledd.rc
adb shell sync
adb reboot
```

## Manual rollback

Stop the service. For each of the two paths, either restore its exact backup or
remove it only if the pre-install record says it did not exist. Do not delete or
restore any other vendor file.

Restore existing files:

```powershell
adb root
adb wait-for-device
adb remount vendor
adb shell stop vendor.wallpanel-ledd
adb push "$Backup\wallpanel-ledd" /data/local/tmp/wallpanel-ledd.rollback
adb push "$Backup\wallpanel-ledd.rc" /data/local/tmp/wallpanel-ledd.rollback.rc
adb shell cp /data/local/tmp/wallpanel-ledd.rollback /vendor/bin/wallpanel-ledd
adb shell cp /data/local/tmp/wallpanel-ledd.rollback.rc /vendor/etc/init/wallpanel-ledd.rc
adb shell chown root:root /vendor/bin/wallpanel-ledd /vendor/etc/init/wallpanel-ledd.rc
adb shell chmod 0755 /vendor/bin/wallpanel-ledd
adb shell chmod 0644 /vendor/etc/init/wallpanel-ledd.rc
adb shell restorecon /vendor/bin/wallpanel-ledd /vendor/etc/init/wallpanel-ledd.rc
adb shell sync
adb reboot
```

If neither path existed before installation, remove exactly those two files:

```powershell
adb root
adb wait-for-device
adb remount vendor
adb shell stop vendor.wallpanel-ledd
adb shell rm /vendor/bin/wallpanel-ledd
adb shell rm /vendor/etc/init/wallpanel-ledd.rc
adb shell sync
adb reboot
```

After reboot, confirm `init.svc.vendor.wallpanel-ledd` and the socket are absent
and that all non-RGB Wallpanel functions still operate normally. There is
deliberately no automated firmware installation or rollback script.
