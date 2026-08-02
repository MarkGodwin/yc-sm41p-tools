# WF2489T RK3576S Android 14 border notification LED investigation

Investigation date: 2026-08-02

## Status

This investigation is shelved. No Lights HAL changes have been made.
Temperature and humidity Sensors HAL integration is the next implementation
priority.

## Result so far

The panel has coloured LEDs around its border, but the shipped Android light
stack does not expose them. The existing Rockchip Android 14 AIDL Lights HAL
reports only the display backlight:

```text
Light id=0 ordinal=0 type=BACKLIGHT
```

The border LEDs are instead controlled through the vendor character device
`/dev/ledjni`. The installed SMT test app loads `libjnielc.so` and calls its
native LED functions directly. Its RGB controls send separate intensity
commands:

| Command | Channel |
| --- | --- |
| `0xA1` | Red |
| `0xA2` | Green |
| `0xA3` | Blue |

The observed interface currently looks like one logical RGB border light.
There is no evidence yet that individual border sections are independently
addressable.

## Standard Android integration

The preferred Android integration is to extend the existing AIDL Lights HAL
with a stable `LightType::NOTIFICATIONS` light. The HAL would translate
Android light state into the vendor controller protocol:

- convert the requested ARGB colour into red, green, and blue intensities;
- turn the controller off for a zero/black light state;
- implement steady output for `FlashMode::NONE`;
- map timed flashing to hardware support, if available, or a HAL-managed
  timer if software flashing is acceptable;
- expose the required framework resource overlays and SELinux access for the
  HAL.

Normal Android notification behaviour would then use `NotificationManager`
and notification-channel light settings. This is preferable to having
`wallpanel-android` access `/dev/ledjni` directly.

Notification-light semantics may not cover arbitrary persistent decorative
RGB effects. If Wallpanel needs those effects, a controlled vendor API may
still be required, with the same component responsible for hardware
ownership and arbitration.

## Ownership and concurrency

LED output differs from sensor input. Multiple readers can independently
consume Linux input events, but multiple writers to `/dev/ledjni` control one
mutable hardware state. The last writer wins.

A production implementation should therefore make the Lights HAL, or a
shared vendor LED controller beneath it, the sole owner of `/dev/ledjni`.
Notification requests, Wallpanel controls, and factory tests should be
arbitrated through that owner rather than writing the device independently.

The firmware's built-in `iot_mqtt_client` includes RGB-light control, but it
will remain disabled and is out of scope. Wallpanel's own MQTT implementation
is the intended automation path.

## Open questions

Before implementation:

1. Locate and assess the matching Rockchip AIDL Lights HAL source and confirm
   that it can be rebuilt and deployed as readily as the Sensors HAL.
2. Decode the complete `/dev/ledjni` ioctl contract, including initialization,
   shutdown, valid intensity ranges, and error handling.
3. Determine whether the controller supports hardware flashing and whether
   it continues operating while the SoC is suspended.
4. Decide the priority and state-restoration policy between Android
   notifications and any persistent Wallpanel RGB state.
5. Define SELinux labelling so the HAL owns the device without retaining broad
   direct application access.
6. Establish Lights HAL tests and a reversible development installation
   workflow comparable to the working Sensors HAL process.

