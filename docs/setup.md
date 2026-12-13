# Set up an ESP32-C3 over Wi-Fi

1. Install [ESP-IDF 6.1.1](https://github.com/espressif/esp-idf/tree/v6.1.1) and its ESP32-C3 tools. The project fetches the locked ESP-Matter 1.6.1 dependencies during the build.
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

For prebuilt downloads, use the [signed firmware table](firmware.md). The following settings apply to development builds.

| Board | Network | Build profile |
| --- | --- | --- |
| ESP32 | Wi-Fi | `esp32-wifi` |
| ESP32-C2 | Wi-Fi | `esp32c2-wifi` |
| ESP32-C3 | Wi-Fi | `esp32c3-wifi` |
| ESP32-S3 | Wi-Fi | `esp32s3-wifi` |
| ESP32-C61 | Wi-Fi | `esp32c61-wifi` |
| ESP32-C5 | Wi-Fi + Thread | `esp32c5-dual` |
| ESP32-C6 | Wi-Fi + Thread | `esp32c6-dual` |
| ESP32-H2 | Thread | `esp32h2-thread` |

Each build requires at least 4 MiB of flash. UART is disabled by default
except on S3 and C6 (RX 18, TX 17). Verify the pins against the specific
module before enabling CN105. Build support alone does not establish that
a particular adapter has been tested.

The C5 and C6 each use one image for both networks. Wi-Fi is the primary Matter
interface (endpoint 0). Thread uses the secondary interface (endpoint 3)
and needs a Thread Border Router. The H2 uses Thread on endpoint 0.
All three join Thread as end devices.

Use a controller that can provision the secondary network to set up both
links. Some controllers may offer only Wi-Fi. Automatic failover between
networks and Apple Home setup over Thread remain unverified. Use a fresh
configuration when switching from either older C6 build.

### Check a development build

The default app and Matter versions come from `package.json`. Use a fresh
build directory if an older build cached a version. To override the version
for a bench test, set both `PROJECT_VER` and `PROJECT_VER_NUMBER`.

Install the [host tools](releases.md#host-tools). With ESP-IDF active, choose a profile from the table and run the following
in Bash. This builds and checks the local development image without flashing.

```bash
profile=esp32c6-dual
target="${profile%-*}"
defaults="sdkconfig.defaults;sdkconfig.defaults.$target"
idf.py -B "build-$profile" -D SDKCONFIG="sdkconfig.$profile" \
  -D IDF_TARGET="$target" -D SDKCONFIG_DEFAULTS="$defaults" build matter_ota
scripts/ota-release.sh --verify-board "$profile" --build-dir "build-$profile"
```

The C5 and C6 builds trim logs and omit the interactive shell to fit both OTA
slots. The serial monitor still prints the manual setup code before pairing.

These development builds use unsigned Matter OTA packages and a shared test
product ID. All eight profiles enable bootloader rollback. Use a fresh
sdkconfig when migrating. App-only OTA cannot change the installed bootloader.
A trial needs a Matter fabric, a working network and live CN105 reports to
confirm. A UART-disabled bench profile will roll back after five minutes
when a verified fallback is available. Use only on a matching isolated bench.
For enrolled ESP32-C3
controllers see the [signed release instructions](releases.md#direct-github-ota).

### Run all profiles in GitHub Actions

Open [Firmware release](https://github.com/maxffarrell/matter-cn105/actions/workflows/release.yml),
choose **Run workflow**, select the branch and leave **Create a source-only
GitHub release draft** unchecked. Pull requests targeting main and pushes
to main also start the checks.

The eight board profiles run in parallel on standard `ubuntu-latest` runners.
A newer commit cancels stale builds on the same PR or on main. Manual runs
stay independent.

When firmware inputs match, CI verifies the cached files' checksums and
reuses the unsigned build from a successful main job. Documentation and
host test edits can take this path. The job summary and the verification
JSON's `sourceCommit` identify the original build. To force ESP-IDF to run,
select **Rebuild with ESP-IDF** or pass `-f rebuild=true` when dispatching.

Changes to firmware, version, SDK, dependencies, build command or relevant
board defaults trigger a fresh build. Each profile has its own 400 MB
compiler cache, so C6 changes leave other boards' caches alone. Only main
saves caches. A new toolchain or cache eviction can require a cold build.

Production runs always build with ESP-IDF and verify the resulting images.
They use a separate 300 MB compiler cache per board. The signing job does
not restore caches. Publication retries repeat the full timeout test.

After a successful **Firmware release** push or **Publish firmware** run on
main, **Firmware cache cleanup** keeps the newest production compiler cache
for each board. For each development profile it keeps the two newest compiler
caches and the two newest unsigned images, plus the most recently used entry
of each type if older. It leaves artifacts, npm caches and other branches
alone. To preview removals, run **Firmware cache cleanup** on main with
**Preview without deleting caches** checked.

The host tests run once. See [rollback coverage](recovery.md) for emulator
support and the five-minute timeout option. Each board job creates a fresh Matter OTA,
checks the version and payload against the app, checks both slots and
reports the remaining space. Download the matching `bench-<profile>`
artifact within seven days. It contains the app, OTA, verification JSON
and SHA-256 checksums. It does not include a bootloader or partition table.
Use the USB build procedure for first installation.

From a pushed branch you can also run

```sh
gh workflow run release.yml --ref "$(git branch --show-current)" -f draft_source_release=false
gh run list --workflow release.yml --limit 3
```

## Give your device a name

Set `-D 'MATTER_CN105_DEVICE_NAME=Living Room'` for a personalized build. The
name sets the Matter node label and the dashboard title, and the Wi-Fi
device announces `living-room.local`. Use a different name for each controller.
The device saves the name across generic firmware updates. Apple Home may
keep a name you assigned in the Home app.
