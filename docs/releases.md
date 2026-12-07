# Releases and Matter OTA

## Cut a source release

1. Use Node 24 and run `npm ci`. Add a changeset with `npm run changeset` for each change intended for release.
2. On a branch from current `main`, run `npm run version:release`. Open a PR with the updated package version and changelog. Review the release notes and wait for the firmware and host checks to pass before merging.
3. In **Actions → Firmware release**, run the workflow on `main` and select **Create a source-only GitHub release draft**. Review the draft before publishing it. GitHub supplies the source archives.
4. Publish the draft in GitHub when the source is ready. Every published version gets its own tag. Fixes require a new version.

The private npm package holds version metadata for Changesets. Matter's integer
`SoftwareVersion` is `major × 1,000,000 + minor × 1,000 + patch`. For example,
`0.1.4` is `1004`. Each component is limited to 0–999. The bench workflow uses
the same version for the app and the OTA wrapper, then verifies the wrapper's
identity, version, payload, size and digest. The stable version format has no
prerelease suffixes. Use GitHub's prerelease flag to label source previews.

## Verify a bench OTA

Run `python scripts/ota-release.py` in the activated ESP-IDF 6.0.2 environment,
or dispatch **Firmware release** on `main`. On a private repo, a manual run
retains the `esp32c3-wifi-bench-ota` artifact for seven days. Public runs
verify the package without uploading firmware. The manifest includes the
SHA-256 digest of the full `.ota` file in hex and Base64.

This profile uses the Matter test identity `0xFFF1/0x8001` and disables the
CN105 UART. The app image is unsigned and built for a spare ESP32-C3. Match the starting firmware's VID/PID
and use a higher software version for the update. For a first bench serial
install using the same profile, run:

```sh
idf.py -B build-bench -D IDF_TARGET=esp32c3 -D SDKCONFIG=sdkconfig.bench \
  -D 'SDKCONFIG_DEFAULTS=sdkconfig.defaults;sdkconfig.defaults.ota-bench' \
  -D PROJECT_VER=0.1.0 -D PROJECT_VER_NUMBER=1000 \
  -p /dev/cu.usbmodemXXXX build flash monitor
```

Use a local provider paired only to the intended spare, offer the `.ota`
file and verify the transfer, reboot, reported software version and existing
fabric. Follow [Apple Home and Matter OTA testing](apple-home-testing.md) for
Apple's TestNet flow. GitHub Releases supplies files. The Matter OTA Provider
supplies the update to the requestor.

The installed CN105 builds use test PID `0x8000` and device-specific wiring
and commissioning settings. Keep those firmware profiles and pairing material
private. Use a matching installed-device build and provider for an explicitly
authorized update. A Matter OTA file is for a provider, while an ESPHome
migration uses an app image and depends on the installed flash layout.

## Before shipping public firmware binaries

- Use the product's assigned VID/PID and production Device Attestation
  Certificates. Keep unique commissioning data and private keys outside Git
  and GitHub artifacts. Bind each release to a hardware revision and partition
  layout, and set the supported starting-version range.
- For an ESP32-C3 production build, provision the trusted key with
  [Secure Boot v2](https://docs.espressif.com/projects/esp-idf/en/v6.0/esp32c3/security/secure-boot-v2.html)
  on spare hardware first. Sign the ESP-IDF app image with RSA-3072/PSS using a
  protected signer, verify the signature, then wrap that exact image in Matter
  OTA. Recheck slot capacity and verify that the target rejects a wrong-key
  image. The SHA-256 digests in the wrapper and manifest are integrity checks.
  Secure Boot provisioning changes eFuses and recovery behavior. Treat moving
  installed unsigned controllers onto this boot chain as a separate migration.
- Test on a spare and a small hardware pilot. Verify a real OTA transfer,
  commissioning retention, Wi-Fi reconnect and live CN105 telemetry. Test an
  interrupted download and an unconfirmed boot with the actual production
  bootloader. Keep a verified recovery image and a physical recovery path.
- Include the redistribution licenses and required notices for all code and
  binary components in the release. Preserve the CN105 upstream notice and
  review the toolchain's linked third-party and Espressif components.
- For Apple Home distribution, follow the
  [Apple Matter OTA guide](https://developer.apple.com/accessories/Apple-Matter-OTA-User-Guide.pdf).
  Test with TestNet before submitting production metadata to the Matter
  Distributed Compliance Ledger. Publish the exact certified product identity,
  hosted file size, checksum and compatible software-version range. Use an
  immutable HTTPS asset URL and verify controller behavior before broad rollout.

Matter sessions in this SDK and the ESP32-C3 Secure Boot v2 signature scheme
use classical cryptography. The workflow adds neither post-quantum key
establishment nor post-quantum firmware verification.
