---
"matter-cn105": patch
---

Enable bootloader rollback on all eight board profiles. Check both OTA slots on every build and test failed trial boots in parallel on supported emulators. Existing controllers need a rollback-capable bootloader before an app update can use this protection.
