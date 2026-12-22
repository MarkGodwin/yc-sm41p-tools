# YC-SM41P microphone-array AEC wrapper

An initialization adapter for the older YC-SM41P vendor microphone library.
It makes three tested AES/AGC profiles selectable while keeping the original
algorithm, audio HAL, channel routing and speaker-reference capture.

This directory contains source, reproducible build commands, our compiled
adapter/check tools, and a single-device installer with preflight and recovery.
Proprietary vendor libraries, enrollment credentials and microphone recordings
are not included. The vendor libraries are used from the panel itself.

## Supported firmware

Only this Android 11 build and these exact original binaries are accepted:

`Portworld-P6601_ZZW395WHS-1254B.480x480-20240717-Z-V0.02`

| Original file under `/vendor` | SHA-256 |
| --- | --- |
| `lib/libRK_MicAarray_Api.so` | `a69341da1dcc2a7cf4e47e8729c84153e8dd3523dbf5d55e02c2a0c01529fffc` |
| `lib/libRK_audio_micarray.so` | `2778447e81deb4a748dbf242debbf5f51f97f4259b1e6fec8e954ae197dafeb5` |
| `lib/hw/audio.primary.rk30board.so` | `85966db0c76e7fb6ea207d187a509f9397ec30d5c8e0485c05f3509e894fe475` |

A matching model name alone is insufficient. The installer rejects a different
build, changed vendor binaries, an unknown live wrapper, or an invalid original
backup. These checks remain active under `python -O`.

## Profiles

| Profile | AES ratio row 0, low/middle/high | AES ratio row 1 | AGC maximum gain |
| --- | --- | --- | --- |
| `stock` | 4 / 4 / 4 | 1.5 / 1.5 / 1.5 | 35 dB |
| `agc18` | 4 / 4 / 4 | 1.5 / 1.5 / 1.5 | 18 dB |
| `strong` (initial installation default) | 5 / 5 / 5 | 3 / 3 / 3 | 18 dB |

Frequency boundaries, module flags, rise/fall values, suppression tables and the
other parameters remain original. AGC 18 is a gain ceiling, not fixed gain or
disabled AGC. Stronger AES reduced residual echo in comparisons but sometimes
removed wanted syllables during overlapping speech. Validate recognition at
the intended speaker volume before choosing a profile for each room.

The wrapper reads `/data/vendor/audio/wallpanel-sm41-aec.conf` at each capture
initialization. Missing/invalid profile text retains stock processing. An unknown
stock parameter layout also retains original processing, and failed tuned-engine
initialization attempts to restore the original settings. The adapter serializes
initialization, processing and destruction around the stock entry points.

## Before deployment

You need Python 3.9+, ADB with this panel authorized, root through
`/system/xbin/su 0`, and the firmware's **existing** `/vendor` overlay. Start with
the overlay read-only. The installer does not create an overlay or change boot
images. The [proximity sensor preparation instructions](../proximity_sensor/README.md#preparing)
link the Android overlay setup instructions used by this repository.

Use one explicitly selected ADB serial or IP:port throughout. The investigated
panels use TCP ADB port 9555. Each additional panel needs its own preflight;
none of the commands automatically selects or updates all connected devices.

The commands below run from the repository root in PowerShell. Replace
`PANEL_IP` with the intended panel address, or use its USB ADB serial and omit
`adb connect`.

```powershell
$panel = 'PANEL_IP:9555'
adb connect $panel
python microphone_array/install.py --device $panel --check
```

`--check` only reads device state. It verifies root, firmware, three audio binary
hashes, the original-wrapper backup where present, and the vendor overlay. It
also verifies the local artifact checksums. It does not stop an app, record
audio, change a profile, remount anything or restart the audio service.

## Standalone compatibility check

```powershell
python microphone_array/install.py --device $panel --self-test
```

This stages the included ARM32 check tools and copies the panel's own original
wrapper into a temporary shell-owned directory. It runs synthetic input through
`stock`, `agc18`, `strong`, and invalid-profile fallback. Each checks two complete
init/process/destroy cycles, 1,250 frames, output canaries, active parameters and
the channel-copy forwarding functions. The helper refuses root execution so the
stock wrapper cannot create its global `/data` debug recordings. It does not
open the microphone/speaker or change the live HAL. Known temporary files are
removed afterwards; a pre-existing test directory is refused rather than erased.

## Install one panel

```powershell
python microphone_array/install.py --device $panel --profile strong
```

The installer stops `xyz.wallpanel.app`, creates a root-private backup under
`/data/local/tmp/wallpanel-sm41-backup-*`, and preserves any existing WallPanel
preferences there. WallPanel need not already be installed. It preserves the
verified original wrapper at `/vendor/lib/libRK_MicAarray_Api.stock.so`, installs
our adapter at the original wrapper path, writes the selected profile and a
version marker, then restarts `vendor.audio-hal` and returns `/vendor` to
read-only. It never replaces the algorithm or primary HAL binaries. A failed
installation after the original is saved attempts to restore that original and
the previous profile/marker, then closes the overlay again.

Restarting the HAL before remounting read-only matters: the old HAL can keep
the replaced overlay inode pinned, causing an `EBUSY` remount failure. The
installer retries the remount and checks that the HAL is running afterwards.
An identical installed adapter is a no-op and preserves its existing profile.
An unknown adapter version is refused; restore its verified original before
installing a different build.

After installation, launch WallPanel again:

```powershell
adb -s $panel shell am start -n xyz.wallpanel.app/.ui.activities.BrowserActivityNative
adb -s $panel logcat -d -s WallPanelSm41Aec
```

The `APPLIED` log appears when a microphone capture actually initializes. For
`strong`, it should report `agc=18 ratios=5.0,5.0,5.0/3.0,3.0,3.0`. Successful
copying and a running HAL alone do not establish speech recognition performance.

## WallPanel integration and rollout

[wallpanel-android](https://github.com/MarkGodwin/wallpanel-android) integration
starts with the locally validated 1.4.30 build. Its SM41 settings select the
allowlisted profile through root before opening AudioRecord. Profile changes
take effect at the next microphone capture initialization and affect **all apps**
using the vendor wrapper. This tool does not change app settings on reinstall;
WallPanel's selected profile remains authoritative when it next opens capture.

The **4-second configurable VAD startup guard belongs to WallPanel**, not this
wrapper. It keeps capture/AEC running while suppressing initial self-triggering,
starting its interval at audible output. This directory does not install
WallPanel, alter another app's VAD, enroll a panel with home-agent, or supply
network credentials. Each additional panel needs its own enrollment.

For the remaining panels, preflight and self-test each device, install this
wrapper, update/configure WallPanel, then check a spoken phrase both over panel
speech and in silence. Confirm actual ASR and barge-in behavior. Live deployment
and synthetic ABI checks have passed on one panel with the exact firmware above;
the other panels still require their own checks. Keep the private backup and
original `.stock.so` until each deployment is accepted.

Array Lab 2.6.2 recognizes the published adapter hash and loads the verified
retained original wrapper for profile comparisons. Pause WallPanel recording
before starting a new raw capture test. Existing saved clips and the standalone
compatibility check remain usable without stopping WallPanel. If changing the
adapter binary, update Array Lab's explicit allowlist rather than disabling its
hash checks.

## Restore original processing

```powershell
python microphone_array/install.py --device $panel --restore
adb -s $panel shell am start -n xyz.wallpanel.app/.ui.activities.BrowserActivityNative
```

Recovery needs only the verified on-device `.stock.so`; local compiled artifacts
are not required. It stops WallPanel, atomically restores the original wrapper,
removes the adapter marker/profile, restarts the HAL and returns the overlay to
read-only. It preserves app data, enrollment and the original wrapper backup.
The app's VAD startup guard is independent and can be set to zero in its settings.

## Build and local checks

The included `bin/` artifacts were built with Android NDK 23.1.7779620 using the
ARMv7 API-30 compiler. The vendor audio HAL and library ABI are **32-bit** even
though the panel and WallPanel application support ARM64.

```powershell
./microphone_array/build.ps1 -Ndk 'C:/path/to/android-ndk/23.1.7779620'
python -m unittest discover -s microphone_array/tests -v
python microphone_array/install.py --device $panel --artifacts microphone_array/out --check
```

The build uses `-O2 -Wall -Werror` and writes `out/SHA256SUMS`. Pass
`--artifacts microphone_array/out` to use locally built tools instead of the
published binaries. Original source and tooling use the repository's
[license](../LICENSE); no vendor source or binary is redistributed.
