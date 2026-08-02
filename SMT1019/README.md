# What is the SMT1019?

This is a common and powerful Android 14 based wall panel, made by
[ELC](https://www.elclcd.com/) available from a number of online marketplace
sellers.

It's a really nice device, and has lots of options, PoE power, switches, etc.
However, the base software lets it down a little bit. It has enough to
support a simple home automation wall panel with Home Assistant - e.g. a
custom MQTT client that exposes a lot of the hardware features, but there is
no easy way to integrate third-party apps with some of the sensors and output
devices.

Luckily, the device allows modifications to the firmware so we can work
around some of these shortcomings.

## What's here

This project aims to expose more of the SMT1019's hardware features from
the standard Android APIs - such as the sensors, notification LEDs, etc.
