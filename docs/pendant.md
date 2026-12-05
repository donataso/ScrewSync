# Pendant

An optional hand unit with handwheels, an encoder, buttons and LEDs. It
connects to the main board over a UART cable. Firmware, board and build:
[pendant/README.md](../pendant/README.md).

## Wiring

- Assign "Pendant TX" and "Pendant RX" to two free pins in the pin editor
  (see [pins.md](pins.md)). Connect main TX to pendant RX, pendant TX to
  main RX, and GND to GND.
- Pendant RX has a pull-up, or a pull-down when it is inverted.
- Turn on the Pendant feature. The change applies after a reboot. A
  missing `pendantEnabled` is set on if both pendant pins are assigned.

## Connection

- The machine asks for a pendant at intervals. The pendant replies with its
  type and its channels (encoders, buttons, LEDs).
- A pendant that is not connected has no effect.
- When the link stops, the machine releases all pendant buttons.
- The device log tells whether bytes arrive, and counts bad frames and bad
  replies.

## Map

Each pendant type has its own map, on the web client's Pendant page. The
machine keeps the maps of a small number of types and replaces the oldest.

- **Encoders**: Z handwheel, X handwheel, jog step, feed override or rapid
  speed. Each has an invert.
- **Buttons**: any switch function (see [pins.md](pins.md#switches)), a
  layer 2 button, or the pendant firmware update.
- **LEDs**: an output function (see [pins.md](pins.md#outputs)) or
  "Handwheel x0.1".
- **Layer 2**: while a layer 2 button is held, each encoder and button uses
  its layer 2 target. A button keeps the layer of its press until its
  release. Without a layer 2 target, the base target applies. "Not used"
  does nothing, for example to turn a handwheel back to its zero mark
  without moving the axis.
- The page shows the live encoder counts and held buttons, and can blink
  an LED to find it.
- A feature that is off removes its targets from the map.

## Handwheels

- Pendant handwheels feed the same Z and X handwheels as handwheels wired
  to the main board.
- **Warning**: if pendant handwheels and directly connected handwheels are
  used at the same time, they share the settings of PPR and travel per
  turn.

## Rapid speed encoder

- Sets one jog speed for both axes, as `jog speed`. Each axis is capped at
  its rapid speed. A faster turn changes the speed in larger steps.
- Handwheels do not use this speed.
- "Reset overrides" clears it.

## Firmware update

- Start it from the Pendant page, with `pendant ota`, or with a pendant
  button mapped to the firmware update.
- The pendant leaves the machine and opens its own WiFi access point with an
  upload page. The Pendant page shows the network and the address. Upload
  the signed pendant image.
- The pendant accepts only a pendant image.
- Any pendant button ends the update mode without an update.

## Protocol

- `pendant blink <led>`: blinks one LED (1..n) for a short time.
- `pendant ota`: sends the connected pendant to its firmware update mode.
- `GET /pendant`: the connected pendant, the saved maps of all types and
  the allowed targets with their features. `POST /pendant`: validates and
  saves the map of one type.
- WebSocket `pendant on` / `pendant off`: subscribes to
  `{"type":"pendant","connected","layer","encoders":[...],"held":[...]}`,
  pushed on each change. No reply.
- `has_pendant` in `GET /capabilities` and the `capabilities` push: the
  Pendant feature is on and both pendant pins are assigned.
- The backup has a `pendant` section with the maps of all types.
