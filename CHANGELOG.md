# Matter CN105 changelog

## 0.2.5

### Patch Changes

- 004cf21: Report live input power and cumulative imported energy through the standard Matter Electrical Power Measurement and Electrical Energy Measurement clusters. Compatible apps can read the indoor unit's own estimates. Live power becomes unavailable when CN105 disconnects. The dashboard and existing custom Matter attributes remain available.

## 0.2.4

### Patch Changes

- eb92357: Publish signed firmware and two-slot USB kits for all eight profiles after the Version Packages PR merges. C2 and C61 are experimental. The combined Wi-Fi and Thread builds require 8 MiB of flash.

## 0.2.3

### Patch Changes

- Enable rollback on all eight development profiles. An app update cannot replace an older bootloader.
- Build with ESP-IDF 6.1.1 and test failed trial boots on six emulated targets. C2 and C61 still require physical recovery tests.
- Verify both signed C3 update formats, their shared firmware payload and the release checksums.

## 0.2.2

### Patch Changes

- Cancel stale power-on requests and give a pending stop priority over grouped writes. Mode changes while running no longer resend power-on.
- Verify signed recovery manifests before reserving the update slot.
- Check eight development profiles in parallel and test ESP32-C3 bootloader rollback in the emulator.

## 0.2.1

### Patch Changes

- Publish a signed Wi-Fi update and a signed web recovery package for ESP32-C3. Report fan speed through the Matter Fan Control cluster's local API.

- 0913c3b: Verify the recovery image before signed updates on rollback-enabled controllers. Preserve pairing storage on startup errors and require sustained CN105 and network health before confirming a trial boot.

## 0.2.0

### Minor Changes

- 399b37b: Add an opt-in ESP32-C3 Wi-Fi firmware profile that checks GitHub Releases for ML-DSA-87-authorized updates while keeping Matter commissioning and controls.
- 5a45c43: Add opt-in signed web firmware recovery and initialize Matter DNS-SD before advertising the dashboard hostname.
- bc95eca: Use one persistent device name for the Matter node label, the Wi-Fi .local address, and the web dashboard.

### Patch Changes

- Prevent delayed heat pump starts after CN105 disconnects. Discard queued commands from the previous connection, wait for fresh settings before accepting new commands, and never resend a power-on command after an acknowledgement timeout.
- 63cfb2a: Keep the heat pump's power state when Matter writes a nonzero fan mode.
- 399b37b: Add opt-in ML-DSA-87 authorization for full-image ESP32-C3 Matter OTA, with a separate trusted USB bootstrap and a documented migration path.

## 0.1.4

### Patch Changes

- f436512: Add a Changesets release process with verified ESP32-C3 bench Matter OTA packages and manually created source release drafts.
