# ML-DSA-87 firmware authorization on ESP32-C3

This experimental build verifies a post-quantum signature on a Matter firmware
update before ESP-IDF selects the downloaded app as the next boot slot. It uses
the regular Matter OTA Provider and BDX transfer. Pairing, Matter session
encryption and the hardware boot root keep their existing cryptography.

The requestor verifies the firmware bytes in the inactive partition against
a SHA-512 digest in an ML-DSA-87-signed manifest. The manifest also binds the
vendor ID, product ID, software version and image length. A missing or invalid
signature, mismatched product, or non-increasing version prevents activation.

## Build and test on a spare

Use the C3 bench profile and a dedicated ML-DSA-87 test key. Export the public
key as PEM from your signer first. Keep the signing key out of the repository,
CI, and any distributed firmware. OpenSSL 3.5 or newer is required for the
file-based bench signing commands.

```sh
python scripts/pq-ota.py public-key /path/to/bench-public.pem /path/to/bench-public.bin
idf.py -B build-pq-initial -D IDF_TARGET=esp32c3 -D SDKCONFIG=sdkconfig.pq-initial \
  -D 'SDKCONFIG_DEFAULTS=sdkconfig.defaults;sdkconfig.defaults.ota-bench' \
  -D MATTER_CN105_OTA_PQ_PUBLIC_KEY=/path/to/bench-public.bin \
  -D PROJECT_VER=0.1.5 -D PROJECT_VER_NUMBER=1005 build
```

Provision this initial build and its public key through a trusted serial
installation on the spare. An existing controller without the verifier cannot
authenticate an OTA that installs its own trust anchor. Keep that initial
provisioning separate from network updates. After a verified backup, provision
the supported boot and recovery slots so a fallback cannot restore a legacy
requestor that accepts unsigned updates.

Build the next image with the same target, profile and public key, a different
build directory and sdkconfig, and a higher software version. With the IDF
environment active, package the resulting build for a local OTA Provider:

```sh
python scripts/pq-ota.py package build-pq-next /path/to/bench-signing.pem bench-pq.ota
```

An enabled build deliberately omits the unsigned `matter_ota` target. The
signing command verifies the key matches the firmware, checks the signed
payload fits both slots in the built layout, and creates a standard Matter
OTA wrapper. The wrapped payload is the ESP-IDF app followed by a signed
92-byte manifest and the 4,627-byte signature. The boot image itself retains
its normal ESP-IDF format.

On the spare, offer unsigned, wrong-key and altered payloads separately.
Confirm the old software version and boot slot remain active after each
attempt. Then offer the valid package and verify transfer, reboot, software
version, retained Matter pairing and continuing rejection of unauthenticated
updates. Test whether a rejected transfer can be retried without a reset.

The C3 bench build added 13,200 bytes to the app compared with the unsigned
C3 bench build. The signed payload left 318,241 bytes free per 1,966,080-byte
slot. The verifier requested a peak of 12,512 heap bytes in a host test,
plus the 4,719-byte trailer buffer and stack, hash, and allocator overhead.
Measure worst-case verification time, available heap and task stack on a
real board with Wi-Fi and Matter active before deployment.

## Emulated OTA result

With Espressif esp-emu 1.4.0 and an isolated Matter provider, a virtual C3
running software version 1005 downloaded an unsigned update offered as 1006,
rejected it before boot-slot activation and stayed on version 1005. The same
device then accepted a signed update to 1007 and booted the other app slot.
The original Matter fabric read back 1007 after the test provider restarted
to clear a stale session. No physical C3, Apple Home hub or CN105-connected
unit was included in this test.

## Trust and scope

- Choose trust keys per product and compatible hardware profile. Authenticate
  the initial public key, keep the signer protected, and test recovery,
  key rotation and power loss before adopting the profile on installed units.
- [mldsa-native v2.1.0](https://github.com/pq-code-package/mldsa-native/tree/c9999d77599a9f0f0281ad745ad59a83f177b22c)
  provides the verifier. The build pins the source SHA-256 and compiles only
  the verification API using its low-memory configuration. Preserve the
  [upstream notices](https://github.com/pq-code-package/mldsa-native/blob/c9999d77599a9f0f0281ad745ad59a83f177b22c/LICENSE)
  when distributing firmware that includes it.
- The ESP32-C3 boot ROM does not enforce this signature. Enforcement is in the
  running requestor before it authorizes a boot-slot change. Serial flashing,
  physical flash writes and hardware boot verification have separate trust
  boundaries. This build uses an implementation of the CNSA 2.0 signing
  algorithm and has no claim of module validation or system compliance.

## Migrate an installed controller

1. Take the controller offline and disconnect its heat-pump harness with the
   indoor unit powered off. Identify the USB target, chip and flash size.
2. Over USB, take two matching flash reads and store the verified backup
   privately. Read the actual partition table and boot selection. Confirm the
   build fits both app slots and that you can restore the original slot and
   boot metadata. Treat the backup as sensitive because it contains device
   credentials.
3. Build with the installed controller's verified wiring, intended Matter
   identity and production public key. Keep the signing key in the
   production signer. Decide the recovery slot contents before writing, so a
   fallback cannot run an unsigned-update requestor.
4. Bootstrap through USB using only the writes needed for that verified flash
   layout. Preserve provisioning and fabric storage. Avoid flashing a whole
   generic partition table or erasing flash as a migration shortcut.
5. Verify live CN105 data, Matter control and the protected recovery path on
   the first controller. Offer a versioned, signed OTA on that one controller
   and confirm it boots with its existing fabric before migrating the next.
