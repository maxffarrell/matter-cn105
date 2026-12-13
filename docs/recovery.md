# Verify OTA rollback before installation

Keep the controller on its existing firmware until the hardware checks pass.
Use the [first hardware test](first-hardware-test.md) and
[commissioning procedure](apple-home-testing.md) with a spare first.
App-only OTA leaves the bootloader and partition table in place. A build
flag in the new app cannot establish that the installed bootloader rolls back.

## Run the emulated checks

Open [Firmware release](https://github.com/maxffarrell/matter-cn105/actions/workflows/release.yml)
for all board profiles or [Direct GitHub OTA](https://github.com/maxffarrell/matter-cn105/actions/workflows/github-ota.yml)
for the signed assets on all eight boards. Select **Recheck all signed board assets** to simulate the published kits. Choose **Run workflow**, select the
branch and leave draft options off. Select the timeout option for the long test.

| Profiles | Checks |
| --- | --- |
| All eight | App and bootloader chip, image hashes, rollback flags, boot offset, partition layout and space in both slots |
| ESP32, C3, C5, C6, H2, S3 | Reset and damaged fallback in esp-emu, plus the release timeout |
| C2, C61 | Experimental. Static checks only. esp-emu 1.5.0 lacks these targets. |

The standalone C3 transfer fixture (PID `0x8001`) has no CN105 connection
and does not use the health deadline. It is separate from the eight profiles.

```sh
gh workflow run release.yml --ref "$(git branch --show-current)" -f test_health_timeout=true
gh workflow run github-ota.yml --ref "$(git branch --show-current)" -f test_health_timeout=true -f verify_release_draft=false
```

Every pull request to main and push to main runs two short tests per emulated profile.
The first resets a pending trial and checks the boot log, OTA sequence
numbers, states and CRCs for rollback to the other slot. The second corrupts
the fallback and checks that the app detects it and stays unconfirmed.
For an untagged version, every push to main also waits for the firmware's
five-minute health deadline and verifies rollback. This includes fixes after
the version bump. Draft creation and verification require this push run to
pass. On a tagged version or branch, select the timeout test manually.

Routine CI uses esp-emu 1.5.0 and a blank
4 MiB flash populated with the CI bootloader, partition table and the same
app in both slots. The direct C3 build uses a throwaway verification key.
Slot offsets distinguish the two boots. No credentials,
hardware dumps or private keys are needed. These tests start at trial boot.
They do not transfer an update, provision a fabric, confirm a healthy
installation, or prove physical recovery on a particular controller.

### Signed release check

Draft verification uses the actual signed C3 release image and the latest
stable signed image in separate slots with the CI bootloader and partition
table. The check requires both manifests to verify with the enrolled key
and the candidate version to be newer. Reset must return to the previous
image. A damaged fallback must leave the candidate unconfirmed. This
simulation is the release gate. It does not establish the bootloader,
flash layout or wiring of an existing installation.

## Check the signed C3 device

1. Identify the board, flash size, UART wiring, installed version, enrolled
   public key, and Matter identity. Keep a working USB recovery path. Preserve
   the device's Wi-Fi, fabric and factory partitions.
2. With the board isolated from the indoor unit, obtain two independent full
   USB flash backups. Protect them like credentials. For an unencrypted 4 MiB
   C3 with its table at 0x8000, activate ESP-IDF 6.1.1 and run the offline check
   with trusted reference binaries from the device's deployment records.

   ```sh
   scripts/fw check-recovery read1.bin read2.bin bootloader.bin selected.bin fallback.bin
   ```

   Use the exact deployed bootloader bytes, including any header changes made
   at flash time. Verify the reference bootloader's rollback configuration and
   both app references' origins, signatures, UART and keys independently.
   The script checks the reads, table, OTA sequence CRCs, VALID flags and
   both images against the supplied bytes. It cannot establish provenance or
   that either app actually ran. Stop on a mismatch or unknown reference.
3. Compare the signed payload to **both actual slots**. Matter uses app
   length plus 4,719 bytes. Web and GitHub write only the app. Never apply
   a generic full flash image or assume the repository offsets on upgraded
   ESPHome boards.
4. On matching spare hardware, interrupt a download, reset a trial before
   confirmation, and withhold CN105 responses through the five-minute
   deadline. Verify the old version boots, its dashboard responds and the
   original fabric can read it. Test a successful signed transfer, sustained
   live settings and Wi-Fi, and a second reboot. Check both slots again.
5. Pilot one controller. Read its version over the original Matter fabric and
   compare CN105 settings to the remote. Check that the unit stays off when
   expected. Retain the signed prior release and USB backup.

## Behavior of the signed Wi-Fi recovery profile

Add `sdkconfig.defaults.c3-recovery` after the verified UART and network
profile and supply the enrolled raw ML-DSA-87 key. For direct GitHub builds
also apply `sdkconfig.defaults.github-ota`. Keep each device's private build
and signer separate. The recovery profile uses warning-level logs, so retain
commissioning information privately. Generic bench builds have different
settings and do not provide these guarantees.

During a download, the confirmed running slot is the recovery copy. The
updater verifies its image before staging and before selection. An interrupted
write can leave only that slot valid until a successful retry. A/B slots
provide no immutable third image.

The pending app checks the previous slot before arming a five-minute timer
independent of the Matter event loop. It requires a stored fabric, Wi-Fi IPv4
and 30 seconds of fresh connected CN105 reports with known power and mode.
A gap over five seconds restarts the window. Reset while pending lets the
rollback-enabled bootloader abort the trial. If the previous slot fails
verification at startup, the app withholds confirmation and avoids scheduling
an intentional reset into a broken fallback. Keep power stable and recover
over USB. An unexpected reset remains hazardous in this degraded state.

On dashboard builds with rollback enabled, request `GET /api/recovery`
after reboot. Expect the new running offset, the old offset as the other
slot, `confirmed=true`, `pending=false` and `fallback_verified=true`.
The fallback field reports ESP-IDF image and boot metadata checks. It does
not authenticate the older signing key, establish controller reachability,
or prove hardware rollback. Avoid continuous polling because each request
verifies the fallback from flash.
