# Apple Home bench testing

Start with a spare ESP32-C3 on USB with its CN105 connector disconnected. The
default C3 configuration keeps CN105 UART disabled. The serial console prints the
manual pairing code and QR payload when the uncommissioned firmware advertises
over BLE. In Apple Home, choose **Add Accessory** and enter the code. Apple's test
flow can offer **Add Anyway** for an uncertified accessory.

After verifying pairing and Wi-Fi reconnect, build an OTA candidate with a
higher software version while retaining the commissioned device's vendor ID
and product ID:

```sh
idf.py -B build-c3 -D SDKCONFIG=sdkconfig.c3 \
  -D PROJECT_VER=0.1.1 -D PROJECT_VER_NUMBER=2 build
cmake --build build-c3 --target matter_ota
```

The target creates `build-c3/matter_cn105.ota` with the Matter image header
and payload SHA-256. Test it first with a Matter OTA Provider, then use the
[Apple Matter OTA testing guide](https://developer.apple.com/accessories/Apple-Matter-OTA-User-Guide.pdf)
for the Apple flow. Uncertified Apple OTA uses TestNet DCL, a compatible primary
Apple home hub, and the TestNet profile. Only publish a matching test identity
and software version if you control its TestNet listing. Generate the DCL
checksum over the whole OTA file, including its header:

```sh
openssl dgst -sha256 -binary build-c3/matter_cn105.ota | openssl base64 -A
```

The app binary produced by the same build is the input to the package. The
`.ota` wrapper is for a Matter OTA Provider. Use the regular ESP-IDF serial
flash files for bench installation.
