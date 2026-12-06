# Validation status

ESP32-C3 development build with ESP-IDF 6.0.2 and ESP-Matter 1.6.1:

- CN105 host tests passed using the vendored upstream frame parser and checksum.
- The 1,620,960-byte application checked as an ESP32-C3 image for 4 MiB flash.
  It fits this project's 1,966,080-byte slots with 18% of a slot available.
- The build generated a SHA-256 Matter OTA image with software version 1,
  version string `0.1.0`, and the development VID and PID.
- The default C3 build has its heat-pump UART disabled. Its image size does
  not establish compatibility with the layout installed on an ESPHome unit.

ESP32-C3 Wi-Fi bench build, validated on 2026-12-06 with ESP-IDF 5.3.1 and ESP-Matter 1.3.1:

- CN105 host tests passed.
- The C3 app image is 1,533,776 bytes and fits the project's 1,966,080-byte OTA slots.
- The build has Matter OTA Requestor enabled and CN105 RX/TX unset. It can be used to test commissioning on a spare board with the CN105 harness disconnected.
- The installed thermostats' partition tables, UART pins, Matter commissioning, and recovery were not validated. The app image was not uploaded to any thermostat.

Validated locally on 2026-08-08:

| Check | Result |
|---|---|
| Host C++17 configure/build | Pass |
| CN105 checksum, encoding, parser, captured settings/temperature facts | Pass |
| Unknown enum preservation and corrupt checksum rejection | Pass |
| Session connect, write ACK, settings confirmation, exact-packet retry | Pass |
| ESP32-S3 Wi-Fi firmware, ESP-IDF 5.3.1 / ESP-Matter 1.3.1 | Pass, `0x161e80` bytes, 26% OTA-slot headroom |
| ESP32-C6 Wi-Fi firmware | Pass, `0x197a60` bytes, 15% OTA-slot headroom |
| ESP32-C6 Thread firmware | Pass, `0x182360` bytes, 20% OTA-slot headroom |
| Dual OTA partition layout and OTA Requestor compilation | Pass |

Not validated without hardware/external services:

- CN105 voltage/interface, connect handshake, polling, command application, remote synchronization, reconnect, and long-duration stability on an indoor unit.
- BLE commissioning and Matter control with CHIP Tool, Apple Home, Google Home, Alexa, or SmartThings.
- C6 Thread attachment, border-router changes, mesh loss, and rejoin.
- Model-specific power/energy scale, reset, rollover, compressor/runtime/outdoor-temperature support.
- Matter OTA packaging/provider transfer, signature rejection, target/version rejection, interrupted transfer, rollback, secure boot, flash encryption, or production credentials.

Generated binaries are local development artifacts under `build-s3/`, `build-c6/`, and `build-c6-thread/`; rebuild from source before flashing if UART pins or target hardware differ.
