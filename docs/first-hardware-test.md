# First mini-split hardware test

The first live test should establish electrical safety and read-only communication before any Matter control write.

## Before connecting CN105

1. Confirm the exact indoor-unit model, CN105 connector pinout, adapter schematic, logic voltage, and board pin map. CN105 commonly supplies 5 V; the ESP GPIOs are 3.3 V and are not 5 V tolerant.
2. Verify the configured UART pins against USB/JTAG, flash, boot straps, and board peripherals. ESP32-S3 and ESP32-C6 default to RX 18 and TX 17. The other development profiles leave UART disabled until both GPIOs are configured.
3. Flash the correct target image over USB while the adapter is disconnected from the indoor unit.
4. Monitor serial output and confirm the board boots, prints a Matter commissioning code, and does not reset repeatedly.
5. Commission while still disconnected. For Thread on the C5 or C6, use a working Thread Border Router and a controller that can provision the [secondary interface](setup.md#choose-a-board-and-network).

## Read-only connection test

1. Turn off power at the mini-split disconnect/breaker and wait for the indoor unit to discharge.
2. Connect the keyed CN105 cable and the verified adapter. Check orientation twice; do not hot-plug the internal connector.
3. Restore mini-split power while watching the serial monitor.
4. Expect a CN105 connect request followed by polling. Do not issue Matter writes yet.
5. Read custom attribute `0x0000` in cluster `0xFFF1FC00`; it should become `true`. If it remains false, disconnect power and verify wiring, UART RX/TX direction, ground, parity, baud, and pin configuration.
6. Compare room temperature, power/mode, target temperature, and fan state with the handheld remote. Change one setting with the physical remote and confirm Matter updates within roughly 2 seconds.

Stop immediately if the adapter or wiring heats, the indoor unit behaves unexpectedly, UART traffic is electrically out of range, or the controller reports implausible state.

## First write test

1. Start with the unit off and choose a safe target temperature.
2. Issue one low-risk command, such as setting the mode while remaining off, or powering on in the same known-safe mode shown by the remote.
3. Confirm the indoor unit acknowledges the command and the subsequent settings poll reports the new state. The bridge intentionally does not publish an optimistic state before CN105 confirmation.
4. Verify the handheld remote still controls the unit and that its changes flow back into Matter.
5. Exercise off/on, each supported mode, setpoint bounds, and fan speeds one at a time. Do not test installer/hardware settings with this firmware.

## Capture useful evidence

Record the indoor-unit model, board/adapter revision, firmware target, configured pins/baud, controller, transport, observed unsupported fields, and serial log. In particular, compare CN105 input power and cumulative energy against the unit's own display or a trusted external meter before relying on their units or rollover behavior.

## Recovery

- A normal USB flash can restore the board even if Matter commissioning or CN105 behavior fails.
- Erasing flash removes Matter fabrics and configuration: `idf.py -p PORT erase-flash`.
- OTA is not yet the recovery path; keep physical USB access available.
