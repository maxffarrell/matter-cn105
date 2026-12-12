# Matter CN105

Control a Mitsubishi CN105 heat pump with an ESP32 and Matter over Wi-Fi or Thread. The firmware runs on ESP-IDF and ESP-Matter and pairs directly with a compatible Matter controller. It can also serve a read-only local dashboard with live heat-pump data.

This is an independent development project using Matter test attestation. Controller support and which controls appear in an app depend on the controller and its software. See [hardware and controller validation](docs/validation.md).

## Set up an ESP32-C3 over Wi-Fi

1. Install [ESP-IDF 6.0.2](https://github.com/espressif/esp-idf/tree/v6.0.2) and its ESP32-C3 tools. The project fetches the locked ESP-Matter 1.6.1 dependencies during the build.
2. From the repository root, activate ESP-IDF and configure the board:

   ```sh
   . /path/to/esp-idf/export.sh
   idf.py -B build-c3 -D SDKCONFIG=sdkconfig.c3 -D IDF_TARGET=esp32c3 menuconfig
   ```

   Under **CN105 bridge**, leave both GPIOs at `-1` for bench pairing or set both to match your adapter. The default UART is 2400 baud, 8E1. Enable **Local read-only status dashboard** if you want to see telemetry in a browser.

3. With the adapter disconnected from the heat pump, plug the ESP32 into USB, then build, flash and monitor:

   ```sh
   idf.py -B build-c3 -D SDKCONFIG=sdkconfig.c3 -p /dev/cu.usbmodemXXXX build flash monitor
   ```

4. In Apple Home, choose **Add Accessory** and enter the Matter code from the serial log. After commissioning, the optional dashboard is available at the board's LAN IP address or its Wi-Fi `.local` name. Its **Auto** theme follows the browser's color preference.

Set `-D 'MATTER_CN105_DEVICE_NAME=Eves Split'` for a personalized build. The
name sets the Matter node label and the dashboard title, and the Wi-Fi
device announces `eves-split.local`. Use a different name for each controller.
The device saves the name across generic firmware updates. Apple Home may
keep a name you assigned in the Home app.
5. Follow the [first hardware test](docs/first-hardware-test.md) before connecting the adapter to the heat pump. Verify the adapter's pinout and logic levels first. ESP32 GPIOs are not 5 V tolerant.

For ESP32-S3 or ESP32-C6 over Wi-Fi, use the corresponding target (`esp32s3` or `esp32c6`), build directory and generated sdkconfig. For ESP32-C6 over Thread, set `-D 'SDKCONFIG_DEFAULTS=sdkconfig.defaults;sdkconfig.defaults.c6-thread'` and use a compatible Thread Border Router. The dashboard requires a routable IP address.

## Firmware updates

For installed controllers, follow the [signed OTA and rollback checks](docs/recovery.md) before selecting an image.

Once commissioned, the device can receive a versioned `.ota` package from a Matter OTA Provider. For packaging, local provider testing and Apple's TestNet requirements, see [Apple Home and Matter OTA testing](docs/apple-home-testing.md).

If migrating an installed ESPHome unit, verify its board, actual UART wiring, OTA slot capacity and recovery path before writing. An application-only upload keeps the device's installed bootloader and partition table. It uses the raw ESP32 app image (`matter_cn105.bin`).

Use the [release guide](docs/releases.md) for Changesets, GitHub release drafts and bench OTA packages.

## Develop

```sh
cmake -S . -B build-host -DMATTER_CN105_HOST_BUILD=ON
cmake --build build-host --parallel
ctest --test-dir build-host --output-on-failure
```

The [agent and contributor guide](AGENTS.md) maps the code and explains how to verify changes. The [validation notes](docs/validation.md) track hardware coverage and outstanding tests.

## License and credits

Project-authored code is [Apache-2.0](LICENSE). Three unchanged headers from MitsubishiCN105ESPHome retain their [BSD 2-Clause license](components/cn105_core/vendor/MitsubishiCN105ESPHome/LICENSE) and copyright notices. See the [upstream revision and update instructions](components/cn105_core/vendor/MitsubishiCN105ESPHome/UPSTREAM.md). Protocol references include [SwiCago/HeatPump](https://github.com/SwiCago/HeatPump) and [Mitsubishi-UART](https://muart-group.github.io/).

ESP-IDF, ESP-Matter and their managed components retain their own terms. When distributing firmware binaries, include the applicable licenses and required notices for the components included in that build.
