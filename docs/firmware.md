# Choose your firmware

Find your **chip**, flash size and adapter wiring before downloading from
[GitHub Releases](https://github.com/maxffarrell/matter-cn105/releases/latest).
The pins below are on the ESP32 side of a 2400 baud CN105 adapter. Hardware
and commissioning have not been tested for these release kits.

| File prefix | Network | Minimum flash | RX / TX GPIO |
| --- | --- | --- | --- |
| `esp32-wifi-cn105` | Wi-Fi | 4 MiB | 18 / 19 |
| `esp32c2-wifi-cn105` (experimental) | Wi-Fi | 4 MiB | 4 / 5 |
| `esp32c3-wifi-cn105` | Wi-Fi | 4 MiB | 20 / 21 |
| `esp32s3-wifi-cn105` | Wi-Fi | 4 MiB | 18 / 17 |
| `esp32c61-wifi-cn105` (experimental) | Wi-Fi | 4 MiB | 4 / 5 |
| `esp32c5-dual-cn105` | Wi-Fi + Thread | 8 MiB | 4 / 5 |
| `esp32c6-dual-cn105` | Wi-Fi + Thread | 8 MiB | 18 / 17 |
| `esp32h2-thread-cn105` | Thread | 4 MiB | 4 / 5 |

C2 and C61 lack boot emulation. The signed dual builds need the larger
partition table even if a development build fits on your board.

## First installation

Use the matching **-usb.zip** on a blank board with the adapter disconnected.
Actions uses the stripped ELF file for simulation. USB installation writes the bootloader, partition table, two identical app copies and valid
OTA metadata. This replaces both slots. Back up any existing installation
before changing layouts. Do not use this kit for a routine OTA update.

Verify the release key independently and use OpenSSL 3.5+ to check the
signature and the exact filename before extracting the kit. For example,
with the C6 kit and both ALL-SHA256SUMS files downloaded, run

```sh
openssl pkeyutl -verify -pubin -inkey /path/to/trusted-public.pem -rawin -in ALL-SHA256SUMS -sigfile ALL-SHA256SUMS.sig &&
sha256sum esp32c6-dual-cn105-usb.zip | grep -Fxf - ALL-SHA256SUMS
```

After both checks pass, extract into a new folder. From that folder use
ESP-IDF's esptool with your chip and port, for example
`esptool --chip esp32c6 --port PORT write-flash @flash_args`.
Check [recovery](recovery.md) and [commissioning](setup.md) before connecting
the adapter. These builds use Matter test credentials and are uncertified.

## Updates

Wi-Fi and dual builds automatically fetch the matching signed manifest and
app over Wi-Fi. Keep Wi-Fi provisioned for GitHub updates on C5 and C6.
H2 uses the signed **.ota** with a Matter OTA provider on Thread.
For manual updates use the matching **.webota** on a reachable dashboard.
Only newer versions are accepted. A bare **.bin** contains just the app.
