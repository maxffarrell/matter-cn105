# Matter CN105 bridge

Native ESP-IDF/ESP-Matter firmware for controlling a Mitsubishi CN105 heat pump without ESPHome, Home Assistant, MQTT, or a cloud service.

This is development firmware. It uses Matter test identity/attestation, has not been tested on a real indoor unit, and is not certified for Apple Home, Google Home, electrical safety, or production OTA.

## Implemented

- Platform-neutral C++17 CN105 framing, checksum validation, byte-stream parsing, command encoding, polling, retries, reconnects, write coalescing, and response-confirmed state.
- Power, heat/cool/auto/dry/fan-only mode, setpoint, fan, and vertical-vane protocol support.
- Room/outdoor temperature, operating state, compressor Hz, input watts, cumulative energy, runtime, and error-code decoding. Missing or unknown values remain nullable.
- Standard Matter Thermostat and Fan Control clusters. Matter writes are queued to CN105; published state comes from a subsequent CN105 response rather than an optimistic echo.
- Development custom cluster `0xFFF1FC00` with nullable CN105 telemetry: connected (`0x0000`), compressor Hz (`0x0001`), input W (`0x0002`), energy Wh (`0x0003`), runtime minutes (`0x0004`), outside temperature in centi-degrees C (`0x0005`), error code (`0x0006`), exact fan code (`0x0007`), and exact vane code (`0x0008`).
- ESP32-C3 Wi-Fi, ESP32-S3 Wi-Fi, ESP32-C6 Wi-Fi, and ESP32-C6 Thread build configurations.
- Matter OTA Requestor and dual OTA application slots.

The CN105 core uses the unchanged frame parser and checksum implementation from MitsubishiCN105ESPHome. The thermostat mapping, UART adapter, application session, and command handling live in this project. See [upstream provenance and update instructions](components/cn105_core/vendor/MitsubishiCN105ESPHome/UPSTREAM.md).

## Requirements

- ESP-IDF 6.0.2, the toolchain Espressif recommends for ESP-Matter 1.6.1.
- A 4 MB or larger ESP32-C3, ESP32-S3, or ESP32-C6 board.
- A known-safe CN105 adapter/cable appropriate to the indoor unit. Do not connect the CN105 5 V rail directly to a 3.3 V ESP GPIO.
- For Thread: a Matter controller with a compatible Thread Border Router.

ESP-Matter is pinned to 1.6.1 in `main/idf_component.yml` and `dependencies.lock`.

## Run the host tests

```sh
cmake -S . -B build-host -DMATTER_CN105_HOST_BUILD=ON -DCMAKE_BUILD_TYPE=Debug
cmake --build build-host --parallel
ctest --test-dir build-host --output-on-failure
```

## Build firmware

Activate ESP-IDF first:

```sh
source "$IDF_PATH/export.sh"
```

Each variant uses its own build directory and generated sdkconfig. Remove or move the root `sdkconfig` before changing variants.

ESP32-C3 Wi-Fi:

```sh
idf.py -B build-c3 -D SDKCONFIG=sdkconfig.c3 set-target esp32c3
idf.py -B build-c3 -D SDKCONFIG=sdkconfig.c3 build
```

The C3 defaults leave CN105 UART disabled for a bench commissioning test. For a controller build, set the verified adapter RX and TX GPIOs under **CN105 bridge** using `idf.py -B build-c3 -D SDKCONFIG=sdkconfig.c3 menuconfig`. Use the current ESPHome configuration or verify the actual wiring. The firmware rejects C3 GPIO12–17, which are reserved for flash.

ESP32-S3 Wi-Fi:

```sh
idf.py -B build-s3 set-target esp32s3
idf.py -B build-s3 build
```

ESP32-C6 Wi-Fi:

```sh
idf.py -B build-c6 set-target esp32c6
idf.py -B build-c6 build
```

ESP32-C6 Thread:

```sh
idf.py -B build-c6-thread -D 'SDKCONFIG_DEFAULTS=sdkconfig.defaults;sdkconfig.defaults.c6-thread' set-target esp32c6
idf.py -B build-c6-thread build
```

The default CN105 UART is UART1 at 2400 baud with 8 data bits, even parity, and one stop bit. The S3 and C6 targets default to RX GPIO 18 and TX GPIO 17. Verify the adapter wiring before flashing.

## Flash and commission

```sh
idf.py -B build-s3 -p /dev/cu.usbmodemXXXX flash monitor
```

Use the matching build directory and SDKCONFIG for the other targets. The serial log prints the development Matter QR/manual commissioning codes. Follow [the first hardware test procedure](docs/first-hardware-test.md) before issuing a write.

For an installed ESPHome controller, first obtain its ESPHome configuration or verified pinout and a restorable backup. A first migration over ESPHome OTA requires a compatible installed bootloader and flash partition layout, plus enough space in the inactive app slot. This project's partition table applies to a full serial install. Verify physical USB recovery before testing on an installed unit.

For Apple Home commissioning and native Matter OTA, see [Apple Home bench testing](docs/apple-home-testing.md).

## Deliberate limitations

- Local tests prove protocol logic and compilation, not electrical compatibility, commissioning, controller UI behavior, or operation of a Mitsubishi unit.
- Standard Electrical Power/Energy Measurement and an outdoor-temperature endpoint are not yet advertised. Their values are exposed as nullable, CN105-reported custom attributes until scale, rollover, accuracy metadata, and model support are validated on hardware.
- Horizontal/split vane, i-see, humidity, stage/sub-mode detail, capability discovery, and hardware-setting writes are not implemented.
- The OTA Requestor and dual OTA slots support Matter image packaging. Provider transfer, power-loss recovery, rollback, and Apple or Google distribution need hardware validation.
- The current `0xFFF1` test VID and development credentials must never ship in a product.

See [validation status](docs/validation.md) for exact evidence and remaining hardware gates.

## License and provenance

Project-authored source is offered under Apache-2.0. The vendored headers retain their [BSD 2-Clause license](components/cn105_core/vendor/MitsubishiCN105ESPHome/LICENSE) and copyright notices. ESP-IDF, ESP-Matter, and their managed dependencies retain their own licenses. Protocol references include [SwiCago/HeatPump](https://github.com/SwiCago/HeatPump) and [Mitsubishi-UART](https://muart-group.github.io/).
