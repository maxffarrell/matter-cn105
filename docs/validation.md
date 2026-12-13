# Validation status

## Development board rollback checks, December 12, 2026

The [eight-board run](https://github.com/maxffarrell/matter-cn105/actions/runs/49006826184)
at `41e1bc5` used ESP-IDF 6.1.1. All eight builds passed the image,
partition and rollback configuration checks. The two smallest margins were
20,288 bytes per slot on C6 and 28,512 on C5.

In esp-emu 1.5.0, ESP32, C3, C5, C6, H2 and S3 each booted the valid
slot after a reset and after five minutes without health signals. With a
corrupted fallback, each trial remained unconfirmed. The separate
[direct C3 run](https://github.com/maxffarrell/matter-cn105/actions/runs/49006828219)
passed all three tests as well. Trials used synthetic flash with the same
app in both slots. Physical rollback and an end-to-end transfer remain
unverified. C2 and C61 are experimental and have no boot simulation.

## Public ESP32-C3 Wi-Fi release 0.2.1

The generic GitHub and web recovery image is 1,786,416 bytes. In esp-emu,
it started pending with the previously published 0.1.9 image in the other
slot, verified the fallback, confirmed after simulated CN105 reports,
and retained both VALID entries through a reset. The final run used
the Fan Control cluster's local PercentCurrent setter and showed no
unsupported attribute writes. The emulator had no live Home controller.
The signed manifests passed the firmware verifier on the host, including
negative tests. Physical failover and a live GitHub update remain unverified.

## Signed C3 recovery candidate, December 11, 2026

ESP-IDF 6.0.2 and ESP-Matter 1.6.1 built the Matter plus web candidate
(1,740,144 bytes, 1,744,863 with Matter signature trailer). The separate
size-optimized direct GitHub plus web build (1,786,400 bytes) fit the 1,835,008-byte slot
limit. The direct build received compile and size checks only in this run.

With esp-emu 1.4.0, an emulated Matter fabric and simulated CN105 UART:

- A truncated web upload and reset preserved the confirmed app. Retrying the
  signed package moved 0.1.16 to 0.2.1 on a synthetic layout with app offsets
  0x1d0000 and 0x10000. Both apps were VALID after a second reset. Two
  emulator flash reads matched the expected app and bootloader bytes.
- The confirmed candidate rejected a wrong-key, wrong-product package and a
  replay of the same version with HTTP 403. Recovery status stayed unchanged.
- Resetting a pending 0.2.1 trial marked it ABORTED and restored 0.1.16.
  The previous dashboard responded. A separate test-key run detected
  deliberate damage to the fallback and withheld confirmation.
- With no CN105 response, the test-key build reset after 300 seconds and
  the bootloader loaded the previous app. This timeout run lacked the
  previous ELF for emulated BLE, so it established version and slot only.
  The separate early-reset run loaded both ELFs and verified HTTP recovery.

The simulated layout used synthetic NVS placement. No installed flash was
read or written. Physical power interruption, installed bootloader behavior,
Apple Home reachability and live heat-pump operation remain hardware gates.
See [recovery checks](recovery.md).

## Hardware observations with ESP-IDF 6.0.2 and ESP-Matter 1.6.1

| Setup | Observed result |
|---|---|
| ESP32-S3 Wi-Fi bench | Apple Home commissioned the grouped Room Air Conditioner and Fan endpoints. A local Matter OTA Provider transferred `0.1.1` to a board running `0.1.0`. The board booted the new app slot and retained its fabrics. |
| ESP32-C3 Wi-Fi on an indoor unit | An application-only upload through ESPHome's web updater booted `0.1.2`. The browser dashboard showed fresh CN105 frames and live temperature and settings. The installed partition table and rollback were not read or exercised. |
| Second ESP32-C3 Wi-Fi controller | ESPHome's web updater accepted `0.1.3`. A Bluetooth scan saw the new build's Matter commissioning advertisement. |

The S3 transfer verifies a local Matter OTA Provider. Apple Home's OTA
distribution, interrupted-transfer recovery, and intentional rollback still
need separate hardware tests.

## Direct GitHub OTA bench

ESP-IDF 6.0.2 and ESP-Matter 1.6.1 built the ESP32-C3 direct OTA profile
with 8% free in each 1,966,080-byte application slot. CN105 host tests and
the host ML-DSA-87 verifier passed.

On the ESP32-C3 emulator, the firmware rejected a corrupt manifest signature
and a modified app under a valid manifest served by a loopback HTTPS feed.
The authorized image transferred through two HTTPS redirects, booted from the
other slot, confirmed health, and survived a reset. The original Matter
fabric reported the new software version, the same endpoints, and simulated
temperature and fan state. In a separate run, withholding CN105 responses
caused automatic rollback to the previous slot.

The bench used a test certificate, signing key, Matter fabric and emulated
UART. The installed hardware's bootloader, Apple Home pairing on the direct
OTA profile, and a live GitHub release update still require a hardware pilot.

## Earlier build checks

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

Still to verify on hardware or with an external service:

- CN105 command application, remote synchronization, reconnect, and long-duration stability across indoor units.
- Matter commissioning and control coverage with Google Home, Alexa, and SmartThings.
- On spare C5 and C6 boards running the combined image, check that Network Commissioning advertises Wi-Fi on endpoint 0 and Thread on endpoint 3. Verify the air conditioner and fan remain on endpoints 1 and 2.
- Check H2 Thread commissioning on endpoint 0. Check boot, memory use, Bluetooth commissioning, Wi-Fi reconnect and UART pin selection on the original ESP32, C2 and C61.
- Provision each network separately, then both together. Check discovery, control and persistence after a reboot. Disconnect each network in turn and test control on the remaining link, recovery after rejoin and Thread Border Router changes.
- Model-specific power/energy scale, reset, rollover, compressor/runtime/outdoor-temperature support.
- Matter OTA signature and target/version rejection, secure boot, flash encryption, and production credentials.

The separate C6 results above are historical. Follow the [current build instructions](setup.md#choose-a-board-and-network) for the combined image.

## Electricity use

The air-conditioner endpoint also advertises the Electrical Sensor device type.
The original endpoint numbers and custom attributes are unchanged. Matter apps
choose which readings to show.

| Indoor unit report | Standard Matter attribute | Example |
| --- | --- | --- |
| Input power in watts | Electrical Power Measurement (0x0090), ActivePower | 500 W → 500,000 mW |
| Consumption in 0.1 kWh steps | Electrical Energy Measurement (0x0091), CumulativeEnergyImported.energy | 12.3 kWh → 12,300,000 mWh |

Readings start unavailable. A valid zero is displayed as zero, and standby
power is reported even when the compressor is stopped. On disconnect the
live power reading becomes unavailable. Energy keeps the last counter value
until the unit supplies another reading. The firmware mirrors counter resets
and rollover without inventing an offset or estimating usage from run time.

These are model-dependent estimates. The accuracy metadata uses the full
counter span because calibrated error limits are unknown. Compare with an
independent meter before relying on the readings.

A C3 emulator test registered both servers on endpoint 1 and passed a synthetic
CN105 status frame through the decoder. The active power delegate and cumulative
energy server returned the example values above. Disconnect cleared active power
and retained the counter. This checks the firmware data path only. Readings
on physical indoor units and display in controller apps remain unverified.
