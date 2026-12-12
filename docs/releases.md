# Releases and Matter OTA

## Host tools

Use Bash, a native C++17 compiler, jq and OpenSSL development headers.
On macOS install Homebrew openssl@3 and jq. On Ubuntu use g++, libssl-dev
and jq. Signing and signature verification require OpenSSL 3.5 or newer.
The scripts compile the native helper in `build-tools` on first use.

## Reuse the checks on main

Wait for **Firmware release** and **Direct GitHub OTA** to pass on the
push to `main`. Draft creation and signed draft verification check both
results for that exact commit. A missing, failed or unfinished run blocks
the draft step. For an untagged version the push checks include the full
health timeout and [rollback simulation](recovery.md) on every emulated
profile. Rerun failed push checks if needed.

With those checks complete, create the draft, sign offline and upload the assets as described below, and run verification separately.

```sh
gh workflow run release.yml --ref main -f draft_source_release=true
# After the draft exists and both assets are uploaded
gh workflow run github-ota.yml --ref main -f verify_release_draft=true
```

Leave the draft options off to run tests. Select **Rebuild with ESP-IDF**
to bypass unsigned image reuse. Release signing always uses a separate
offline build. Selecting the five-minute
timeout test runs the full simulation on the selected workflow's emulated profiles.

## Cut a source release

1. Use Node 26 and run `npm ci`. Add a changeset with `npm run changeset` for each change intended for release.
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

Run `scripts/ota-release.sh` in the activated ESP-IDF 6.1.1 environment,
or dispatch **Firmware release** on `main`. The isolated C3 package is retained on manual private-repository runs.
The separate board matrix publishes unsigned development artifacts for seven days. The manifest includes the
SHA-256 digest of the full `.ota` file in hex and Base64.

This profile uses the Matter test identity `0xFFF1/0x8001` and disables the
CN105 UART. The app image is unsigned and built for a spare ESP32-C3.
Match the starting firmware's VID/PID and use a higher software version for
the update. For a first bench serial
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

## Direct GitHub OTA

This opt-in ESP32-C3 Wi-Fi profile checks GitHub Releases for two assets named
`esp32c3-wifi-cn105.manifest` and `esp32c3-wifi-cn105.bin`. It verifies an
ML-DSA-87 signature over the profile, vendor and product IDs, software
version, image size, and SHA-512 digest. It verifies the downloaded image in the
inactive slot before selecting it for boot. Apple Home commissioning and
controls are still provided by Matter. This profile uses GitHub as its sole
automatic firmware transport. The shared C3 release profile also enables manual signed web uploads.

1. Build from the Changesets release commit using ESP-IDF 6.1.1, the intended
   Wi-Fi and UART configuration, and the following defaults in order for the published hardware profile.

   ```sh
   idf.py -B build-release -D IDF_TARGET=esp32c3 -D SDKCONFIG=sdkconfig.release \
     -D 'SDKCONFIG_DEFAULTS=sdkconfig.defaults;sdkconfig.defaults.esp32c3;sdkconfig.defaults.c3-release;sdkconfig.defaults.github-ota;sdkconfig.defaults.c3-recovery' \
     -D PROJECT_VER="$(scripts/ota-release.sh --print-version)" \
     -D PROJECT_VER_NUMBER="$(scripts/ota-release.sh --print-software-version)" \
     -D MATTER_CN105_MANUFACTURER=Mitsubishi -D 'MATTER_CN105_MODEL=CN105 Controller' \
     -D MATTER_CN105_OTA_PQ_PUBLIC_KEY=/path/to/verified-public.bin \
     -D MATTER_CN105_GITHUB_OTA_REPO=maxffarrell/matter-cn105 \
     -D MATTER_CN105_GITHUB_OTA_PROFILE=esp32c3-wifi-cn105 build
   ```

   The published profile uses GPIO 20 for RX and GPIO 21 for TX. Verify the
   wiring and the key fingerprint against your enrollment records.
   Pass `MATTER_CN105_GITHUB_OTA_REPO` as the public `owner/repo`, set
   `MATTER_CN105_GITHUB_OTA_PROFILE=esp32c3-wifi-cn105`, and set
   `MATTER_CN105_OTA_PQ_PUBLIC_KEY` to the raw ML-DSA-87 public key.
   Set `PROJECT_VER` and `PROJECT_VER_NUMBER` using
   `scripts/ota-release.sh --print-version` and
   `scripts/ota-release.sh --print-software-version`.
2. On the signing host, run `scripts/pq-ota.sh package-github BUILD_DIR SIGNING_KEY NEW_OUTPUT_DIR`.
   Keep the release key offline. The packaging command checks the embedded
   trust anchor, both OTA slot sizes, and the absence of custom commissioning
   files, preset Wi-Fi credentials, and device-specific build labels.
3. Upload the binary, manifest, signed web package, public key, third-party
   notices and SHA256SUMS to the Changesets release draft. Set the
   authenticated public PEM in the `OTA_PUBLIC_KEY` variable of the
   `github-ota-release` GitHub environment. Run the **Direct GitHub OTA**
   workflow with **Verify the signed ESP32-C3 assets** enabled. It checks
   the draft and downloads the assets for verification using the Changesets
   version and enrolled key. Both signed profiles must contain the same app.
   Run `scripts/verify-release.sh ASSETS TRUSTED_PUBLIC_PEM SOFTWARE_VERSION`
   locally with the numeric Matter version before uploading.
4. Require successful **Direct GitHub OTA** draft verification. It checks
   both signatures, boots the signed candidate with the latest stable
   release in the other slot, forces a reset and tests a damaged fallback.
   The main push already ran the five-minute timeout tests in parallel.
   Reverify if any asset changes. After simulation passes, publish the verified draft
   as a regular release and mark it latest. Devices check GitHub's
   [latest-release asset URLs](https://docs.github.com/en/repositories/releasing-projects-on-github/linking-to-releases).
   A source-only release marked latest pauses automatic delivery until
   a firmware release becomes latest. Enable immutable releases after
   verifying the repository's release settings.

For a pilot migrating from an enrolled ML-DSA-87 Matter OTA build, the
existing signer can authorize a private one-off Matter package by passing its
raw public key as `--migration-anchor` to `pq-ota.sh package`. The new build
can embed a separate GitHub release key. Keep the migration image private
if it contains device-specific commissioning data. Verify rollback support
in the pilot's installed bootloader and confirm the recovery path before
migrating. An application OTA does not replace the bootloader. A pending boot
requires an IP address, an existing Matter fabric, and live CN105 settings
before it is confirmed.

To check the wire format against the firmware verifier on a host, compile
`test/github_ota_manifest.cpp` and `main/ota_pq_manifest.cpp` as C++17 and
link the same `mldsa_native.c` implementation used by the firmware. Include
`main` and the upstream `mldsa` directory and define
`MLD_CONFIG_FILE="ota_pq_mldsa_config.h"` for both compilers. Pass the
manifest path, raw public key path, profile, numeric version, vendor ID,
product ID, and byte size of the signed image to the test executable.

## Manual signed recovery upload

Enable `CONFIG_CN105_SIGNED_WEB_OTA` on a Wi-Fi ESP32-C3 build that
already enables the dashboard, CN105 UART, bootloader rollback, and its
enrolled ML-DSA-87 key. Install an endpoint-enabled build while an existing
update path is available. The controller must be running a confirmed app slot
before it accepts a web update.

On the signing host, package an app with a higher software version using
the controller's enrolled signing key. Send the package over the local Wi-Fi:

```sh
scripts/pq-ota.sh package-web BUILD_DIR SIGNING_KEY recovery.webota
curl --fail-with-body -H 'Content-Type: application/octet-stream' \
  --data-binary @recovery.webota http://right-split.local/api/ota
```

The package begins with a signed manifest identifying the product,
software version, size and SHA-512 image digest. The device verifies the
manifest before staging the image, and selects the new slot after checking the
staged image. Keep this port on the local network. Any LAN client with a valid
signed package can initiate its installation. Deployable recovery builds
should keep the web endpoint and the same enrolled public key enabled.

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

## Post-quantum verification and CNSA 2.0

See [ML-DSA-87 authorization on the ESP32-C3](pq-ota.md) for the experimental on-device verifier and its initial serial provisioning requirements.

The [NSA's December 2026 advisory](https://www.nsa.gov/Press-Room/Press-Releases-Statements/Press-Release-View/Article/4662430/nsa-advises-immediate-transition-to-post-quantum-cryptography-to-protect-nation/)
prioritizes firmware signatures and hardware roots of trust. The
[CNSA 2.0 algorithm table](https://www.nsa.gov/Portals/75/documents/CNSA%20Suite%20documents%2009-2026/CSI_CNSA_2.0_FAQ_.pdf#page=3)
includes ML-DSA-87 for signatures, ML-KEM-1024 for key establishment, AES-256
for symmetric protection, and SHA-384 or SHA-512 for general-purpose hashing.
Meeting the algorithm list is one part of meeting requirements for a National
Security System. The applicable product, module validation and deployment
requirements also apply.

An optional detached ML-DSA-87 signature can protect a download for operators
who verify it before handing it to their OTA Provider. Sign the final wrapped
`.ota` file, after the boot-chain signature has been added to the app. Keep
the release key in a protected signer and distribute the trusted public key
through a separately authenticated channel. With an approved key and a
compatible OpenSSL implementation, the file-based commands are:

```sh
openssl pkeyutl -sign -rawin -inkey "$release_private_key" \
  -in "$ota_file" -out "$ota_file.mldsa87"
openssl pkeyutl -verify -rawin -pubin -inkey "$trusted_release_public_key" \
  -in "$ota_file" -sigfile "$ota_file.mldsa87"
```

GitHub Actions does not hold release signing keys or publish signatures.
The ESP32-C3's hardware verification uses RSA-PSS, and the bundled Matter
SDK uses P-256 and AES-128-CCM for operational sessions. An operator-verified
signature does not upgrade either mechanism. End-to-end CNSA 2.0 is a separate
platform requirement that needs a compatible hardware root, device software
and controller protocol. Keep this build out of claims of CNSA 2.0 compliance.
