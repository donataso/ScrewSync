# Pendant

Firmware for the pendant. The pendant connects to the main
controller over a UART cable. It reads two handwheels, one EC11 encoder
with a push switch and three buttons, and it drives the button LEDs.
Wiring, map and use: [docs/pendant.md](../docs/pendant.md).

## Board

ESP32-C3 Super Mini, Zephyr board `esp32c3_supermini/esp32c3`.
The pin assignment and the UART speed are in
`boards/esp32c3_supermini_esp32c3.overlay`.

## Build and flash

From the repository root:

```sh
make pendant-build
make pendant-flash
```

To select the serial port, set `ESP_DEVICE`.

The build uses MCUboot. The image is signed with the same key as the main
firmware (see [CONTRIBUTING.md](../CONTRIBUTING.md)).
