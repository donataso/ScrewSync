# ScrewSync

ScrewSync is an electronic leadscrew and lathe CNC controller for ESP32,
with an intuitive touchscreen UI and a web client for configuration. It runs
a subset of LinuxCNC G-code, with MDI, homing, work coordinates and probing.
Built-in cycles for threading, turning, facing, parting, slotting and
ellipses: fill in one page and press start.

> `main` has changes that are not released yet, and the docs can describe
> features that are not in the latest release. For released firmware and
> its docs, see the
> [latest release](https://github.com/donataso/ScrewSync/releases/latest)
> and the docs in its source tag.

<p float="left">
  <img src="docs/images/thread-m12-idle.png" width="400" />
  <img src="docs/images/gcode-running.png" width="400" />
</p>

*Pick a thread by name and everything fills in. Run G-code with a live
toolpath.*

Boards and screens are separate definitions, and a target combines one
board with one screen. Current target: nanoels H5 with a 5" Nextion. See
[docs/hardware.md](docs/hardware.md).

## Features

### G-code and MDI

- [LatheCode](https://kachurovskiy.com/lathecode/) and a subset of LinuxCNC
  G-code, with a toolpath preview on the web and on the display.
- NGC parameters, expressions, O-words and routines stored on the device.
- MDI: type G-code lines on the display, the web client or the serial
  console.

<p float="left">
  <img src="docs/images/mdi-console.png" width="400" />
  <img src="docs/images/web-gcode.png" width="400" />
  <img src="docs/images/web-mdi.png" width="400" />
</p>

### Homing and work coordinates

Work systems G54–G59 with saved offsets. Home switches on Z and X give
travel limits from the home position. A tailstock sensor can share the X
home input. See [docs/hardware.md](docs/hardware.md).

<img src="docs/images/wcs-picker.png" width="400" />

### Probing

<img src="docs/images/probe-contact.png" width="400" />

Touch off Z or X against a contact plate or a switch probe. ScrewSync
touches, backs off, reprobes slowly and zeroes the axis on the surface.
See [docs/probe.md](docs/probe.md).

### Threading

A thread library by designation, multiple starts, tapered threads and
reverse threading. Pass depths follow Sandvik's constant chip area
infeed, so the deep passes do not load the spindle and motors more than
the first ones. Flank infeed: plunging straight in makes both edges of the
tool cut at once, which chatters and tears on deeper threads. With flank
infeed, each pass shifts sideways so only one edge cuts, on one side or
alternating sides. A spring pass at full depth finishes the thread.

### Pin mapping

Put any function on any free connector pin, from the web client. Motors,
encoders, handwheels, a probe, physical buttons for start, stop, zero and
modes, home and estop inputs, and "running" and "estop" outputs. Rename the connectors to match your wiring.
No rebuild, no soldering of adapters. Turn off the X motor, homing or the
probe if the machine has none. See [docs/pins.md](docs/pins.md).

<p float="left">
  <img src="docs/images/web-pins.png" width="400" />
  <img src="docs/images/web-pins-select.png" width="400" />
</p>

### Calibration

Guided checks in the web client for machine setup: spindle
direction, encoder PPR, axis direction, steps/mm and backlash. Each check
shows the measured value next to the current setting. One click applies it.
See [docs/calibration.md](docs/calibration.md).

### And more

- **Spindle direction check**: the job stops if the spindle turns the wrong
  way.
- **Live feed override** while a job runs.
- **Web client** that stays in sync with the display: settings, thread
  table, G-code, backups, logs and firmware updates. Supports dark mode.

<img src="docs/images/web-threads.png" width="400" />

Gear and async feed modes are there too.
Full list: [docs/features.md](docs/features.md).

## Coming from nanoels

nanoels is a great piece of hardware, and its firmware packs a lot into one
screen and a PS/2 keyboard. The cost is that buttons change meaning with the
mode, the numpad state and how long you press, and multi-pass jobs are set
up through a step-by-step wizard. ScrewSync keeps the hardware and rebuilds
the rest:

| nanoels                                                     | ScrewSync                                  |
|-------------------------------------------------------------|--------------------------------------------|
| Buttons change meaning by mode and state                    | One control, one job                       |
| Setup wizard for passes, external/internal, taper           | One page per mode, every parameter visible |
| A number typed before a button changes what the button does | Tap a field, type on a numpad              |
| Left/right stops define the job                             | Touch off, type length and depth, start    |
| Pitch and depth entered by hand                             | Thread library by designation              |

<img src="docs/images/gear-feed-keypad.png" width="400" />

## Install

Wiring per target, flashing and first setup:
[docs/install.md](docs/install.md).

## Docs

| Doc                                        | What                                    |
|--------------------------------------------|-----------------------------------------|
| [Install](docs/install.md)                 | wiring, flashing, first setup           |
| [Hardware](docs/hardware.md)               | boards, screens, parts and additions    |
| [Features](docs/features.md)               | everything it does                      |
| [Manual](docs/manual.md)                   | how to operate it                       |
| [Homing](docs/homing.md)                   | homing cycle, sensors and wiring        |
| [Probe](docs/probe.md)                     | probe hardware, settings and cycle      |
| [Pins](docs/pins.md)                       | pin mapping, encoders, switches         |
| [Calibration](docs/calibration.md)         | machine setup checks in the web client  |
| [Design](docs/design.md)                   | architecture and machine state          |
| [Protocol](docs/protocol.md)               | command set for serial, display and web |
| [G-code](docs/gcode.md)                    | dialects, codes and parameters          |
| [Display](docs/screen.md)                  | display UI design and tooling           |
| [Troubleshooting](docs/troubleshooting.md) | boot problems, support                  |
| [Pendant](docs/pendant.md)                 | pendant wiring, map and update          |
| [Pendant firmware](pendant/README.md)      | pendant firmware, build and flash       |

## Support

Do the steps in [docs/troubleshooting.md](docs/troubleshooting.md) first.
Then look in the [existing issues](https://github.com/donataso/ScrewSync/issues)
for the same problem. If there is none, open a new issue, written in
**English**, with the data that the troubleshooting doc asks for.

If you don't speak English, use automated translation tools.

## Contributing

Contributions are welcome. See [CONTRIBUTING.md](CONTRIBUTING.md).

## Credits and license

First target: the [nanoels](https://github.com/kachurovskiy/nanoels) H5 hardware.
ScrewSync is licensed under AGPL-3.0-or-later.
Third-party notices (icons and fonts) are in [NOTICE.md](NOTICE.md).

### :heart: If this project is useful to you, consider supporting it

[![Sponsor on GitHub](https://img.shields.io/badge/GitHub-Sponsor-ea4aaa.svg?logo=githubsponsors)](https://github.com/sponsors/donataso)
[![PayPal.me](https://img.shields.io/badge/PayPal.me-donataso-blue.svg?logo=paypal)](http://paypal.me/donataso)
