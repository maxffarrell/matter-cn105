# Matter CN105

Control a Mitsubishi mini-split from Apple Home or another Matter app. An ESP32 connects to the indoor unit’s CN105 port and talks directly to your home network. Everyday controls work locally, without a cloud account or Home Assistant.

[Get started](docs/setup.md) · [Download firmware](https://github.com/maxffarrell/matter-cn105/releases) · [Check compatibility](docs/validation.md)

## Everyday controls

- **Set the temperature** and switch between heating, cooling, auto, dry and fan modes. The controls you see depend on your Matter app.
- **Adjust fan speed** while the unit is off without turning it on.
- **Track electricity use.** Compatible Matter apps can show live power and cumulative energy when your indoor unit reports them. [How the readings work](docs/validation.md#electricity-use).
- **Check the room from a browser.** The optional local dashboard shows room and target temperatures, operating state and any energy or diagnostic data your unit reports. Open the controller’s IP address or a name like `living-room.local`.

The controller reads settings back from the indoor unit, so changes made with the handheld remote show up too.

## Get connected

You’ll need a compatible Mitsubishi indoor unit, a CN105 adapter matched to your board, and a Matter controller. [Choose your firmware](docs/firmware.md) for ESP32, C2, C3, C5, C6, C61, H2 or S3. C2 and C61 are experimental.

1. [Set up the ESP32 over USB](docs/setup.md) with the adapter disconnected from the heat pump.
2. In Apple Home, choose **Add Accessory** and enter the Matter setup code. This independent project uses Matter test credentials. You may see an uncertified accessory warning.
3. [Check the wiring and first connection](docs/first-hardware-test.md) before connecting the adapter. Confirm live readings before trying a control.

## Already installed?

[See the latest release](https://github.com/maxffarrell/matter-cn105/releases/latest) for board-specific wiring and update files. Controllers enrolled in the GitHub update channel check for signed firmware automatically. A new version must reconnect to the network and the heat pump and retain a Matter fabric before it is confirmed.

**Updating an older controller?** [Check the recovery slots](docs/recovery.md) first. An app update keeps the existing bootloader and partition table. [Matter OTA](docs/apple-home-testing.md) and [signed web uploads](docs/releases.md#manual-signed-recovery-upload) use different files.

<details>
<summary>Development and testing</summary>

Install the [host tools](docs/releases.md#host-tools) before running the tests.

```sh
cmake -S . -B build-host -DMATTER_CN105_HOST_BUILD=ON
cmake --build build-host --parallel
ctest --test-dir build-host --output-on-failure
```

The [agent and contributor guide](AGENTS.md) maps the code and explains how to verify changes. The [validation notes](docs/validation.md) track hardware coverage and outstanding tests.

[Run all board checks in GitHub Actions](docs/setup.md#run-all-profiles-in-github-actions) or see the [release guide](docs/releases.md) for packaging and signing.

</details>

## License and credits

Project-authored code is [Apache-2.0](LICENSE). Three unchanged headers from MitsubishiCN105ESPHome retain their [BSD 2-Clause license](components/cn105_core/vendor/MitsubishiCN105ESPHome/LICENSE) and copyright notices. See the [upstream revision and update instructions](components/cn105_core/vendor/MitsubishiCN105ESPHome/UPSTREAM.md). Protocol references include [SwiCago/HeatPump](https://github.com/SwiCago/HeatPump) and [Mitsubishi-UART](https://muart-group.github.io/).

ESP-IDF, ESP-Matter and their managed components retain their own terms. When distributing firmware binaries, include the applicable licenses and required notices for the components included in that build.
