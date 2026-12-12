# Set up an ESP32-C3 over Wi-Fi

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
5. Follow the [first hardware test](first-hardware-test.md) before connecting the adapter to the heat pump. Verify the adapter's pinout and logic levels first. ESP32 GPIOs are not 5 V tolerant.

## Choose a board and network

| Board | Network | Build profile |
| --- | --- | --- |
| ESP32-C3 | Wi-Fi | `esp32c3-wifi` |
| ESP32-S3 | Wi-Fi | `esp32s3-wifi` |
| ESP32-C6 | Wi-Fi | `esp32c6-wifi` |
| ESP32-C6 | Thread | `esp32c6-thread` |

The two C6 builds use different Matter commissioning drivers. Choose Wi-Fi
for a wireless LAN or Thread for a mesh with a compatible Thread Border
Router. These builds do not switch networks automatically. Keep each build
in its own directory so Wi-Fi settings cannot carry over to Thread.

### Check a development build

The default app and Matter versions come from `package.json`. Use a fresh
build directory if an older build cached a version. To override the version
for a bench test, set both `PROJECT_VER` and `PROJECT_VER_NUMBER`.

With ESP-IDF active, choose a profile from the table and run the following
in Bash. This builds and checks the local development image without flashing.

```bash
profile=esp32c6-thread
target="${profile%-*}"
defaults="sdkconfig.defaults;sdkconfig.defaults.$target"
if [[ "$profile" == esp32c6-thread ]]; then
  defaults="$defaults;sdkconfig.defaults.c6-thread"
fi
idf.py -B "build-$profile" -D SDKCONFIG="sdkconfig.$profile" \
  -D IDF_TARGET="$target" -D SDKCONFIG_DEFAULTS="$defaults" build matter_ota
python scripts/ota-release.py --verify-board "$profile" --build-dir "build-$profile"
```

These default builds use unsigned Matter OTA packages and a shared test
product ID. Keep them on a matching isolated bench. For enrolled ESP32-C3
controllers see the [signed release instructions](releases.md#direct-github-ota).

## Give your device a name

Set `-D 'MATTER_CN105_DEVICE_NAME=Living Room'` for a personalized build. The
name sets the Matter node label and the dashboard title, and the Wi-Fi
device announces `living-room.local`. Use a different name for each controller.
The device saves the name across generic firmware updates. Apple Home may
keep a name you assigned in the Home app.
