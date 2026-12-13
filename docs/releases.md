# Releases and Matter OTA

## Publish from Version Packages

1. Add a changeset with `npm run changeset` and merge the change into `main`.
2. Review the generated **Version Packages** PR. Leave the title and `changeset-release/main` branch unchanged. If GitHub asks for approval to run checks on the bot PR, review the diff and approve the checks.
3. Merge that PR to start [Publish firmware](https://github.com/maxffarrell/matter-cn105/actions/workflows/publish.yml). Keep main on the merge commit until publication completes.

Actions builds all eight release profiles in parallel with the public key.
The separate signer requires successful main CI at the exact merge commit.
One job verifies all eight signed kits and runs six simulations concurrently.
A second job tests C3 against the previous release. Both must pass. Publication
stops if main advances or the uploaded inventory changes. A successful run
marks the release latest, enabling automatic delivery to enrolled Wi-Fi
controllers. C2 and C61 receive static checks only.

**Rehearse** by running Publish firmware manually on main with the retry
option off. It builds and simulates the release profiles and signs a fixed
test message. It never signs firmware or creates a release. To retry after
a failure, rerun the failed jobs or select the retry option while the version
merge is still the head of main. Published tags cannot be overwritten.

### Signing access

The repository variable `FIRMWARE_PUBLIC_KEY` and the verification
environment's `OTA_PUBLIC_KEY` contain the same public PEM. Only the
`firmware-signing` environment holds `OTA_SIGNER_PEM` (encrypted) and
`OTA_SIGNER_PASSWORD`. Restrict it to the main branch. Both secrets are
available together during signing. Treat changes to workflows, signing
scripts and main branch write access as changes to signing authority.
Keep an independent offline backup. No local machine is needed to release.

## Host tools

Use Bash, a native C++17 compiler, jq and OpenSSL development headers.
On macOS install Homebrew openssl@3 and jq. On Ubuntu use g++, libssl-dev
and jq. Signing and signature verification require OpenSSL 3.5 or newer.
The scripts compile the native helper in `build-tools` on first use.

## Manual fallback

Wait for **Firmware release** and **Direct GitHub OTA** to pass on the
push to `main`. Draft creation and signed draft verification check both
results for that exact commit. A missing, failed or unfinished run blocks
the draft step. For an untagged version the push checks include the full
health timeout and [rollback simulation](recovery.md) on every emulated
profile. Rerun failed push checks if needed.

For a manual release only, create the draft, sign offline and upload the assets as described below, and run verification separately.

```sh
gh workflow run release.yml --ref main -f draft_source_release=true
# After uploading all eight signed profiles
gh workflow run github-ota.yml --ref main -f verify_release_draft=true
```

Leave the draft options off to run tests. Select **Rebuild with ESP-IDF**
to bypass unsigned image reuse. Manual signing uses a separate offline build. Selecting the five-minute
timeout test runs the full simulation on the selected workflow's emulated profiles.

## Optional source-only release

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
The separate board matrix publishes unsigned development artifacts for seven days.
On a version-only Version Packages merge, CI reuses the preceding main push only
when every development board passed there. No new development images are
uploaded in that case. Any other change or missing evidence runs the full matrix.
Production builds and their rollback deadlines still run for every release.
Run Firmware release manually to generate development images for the new version. The manifest includes the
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

Each Wi-Fi or dual release downloads its own `<board>-cn105.manifest` and
`<board>-cn105.bin`. The ML-DSA-87 signature binds the profile, vendor and
product IDs, version, size and SHA-512 digest. The manual upload uses a
separate chip-specific signing profile. H2 uses a full-image Matter OTA
provider and PID `0x8010`. See [the release profiles](firmware.md).

Build from a clean checkout for each board using ESP-IDF 6.1.1. Give each
checkout a separate managed component directory and a fresh build directory.
Only the verification key belongs on build machines. For example, run the
following in the corresponding checkout for each board returned by
`scripts/ota-release.sh --list-boards`.

```sh
board=esp32c6-dual
scripts/build-profile.sh "$board" /path/to/verified-public.bin "/path/to/builds/$board/build-release"
```

On the offline signing host, verify the source revision and locked dependencies,
prepare current license notices, and run the following with OpenSSL 3.5+.
Supply the passphrase through a protected environment variable.

```sh
scripts/sign-release.sh /path/to/builds /secure/signer.pem /secure/public.pem third-party-notices.zip assets --passin env:CN105_SIGNER_PASSWORD
gh release upload "v$(scripts/ota-release.sh --print-version)" assets/*
```

The command packages all eight profiles, signs the full inventory, and checks
each USB kit against the corresponding signed app. Retain the C3 checksum list
for older verification tools. Keep the signing key offline and transfer only
the public assets to the upload host. Set the authenticated public PEM in
`OTA_PUBLIC_KEY` in the `github-ota-release` environment. Run **Direct GitHub
OTA** with **Verify all signed board assets**. All eight jobs must pass before
publishing the draft as latest. Six jobs simulate reset and damaged fallback
using the packaged bootloader and both slots. C3 also tests the prior stable
release. Repeat verification after any change.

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

Enable `CONFIG_CN105_SIGNED_WEB_OTA` on a networked build that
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
