# Pin mapping

Assign each function (motors, encoders, switches, outputs) to any free
connector pin from the web client. No rebuild.

## Use

1. Select a function, then its start pin. Or select a free pin, then a
   function that can start there.
2. Set the options of each signal: invert, and for inputs pull (none, up,
   down).
3. Save. The new map applies after a reboot.

- A function uses pins next to each other in one connector, in its signal
  order (for example ENA, DIR, STEP).
- Reserved pins are locked. Strapping pins give a warning: they can stop
  the board from booting if the wiring pulls them at reset.
- You can only save when the machine is idle and the map has no errors.
- Connectors can be renamed to match your wiring. An empty name sets the
  board's name back.
- A printable pin map sheet with your connector names. Keep it with the
  machine.
- The editor hides the functions of a feature that is off (X motor,
  homing, probe). Saving the settings with a feature off removes its
  functions from the saved map. See [manual.md](manual.md#features).
- The editor shows the live state of each input (not encoders), with
  "invert" applied. It follows the edited map, before you save.
- Pins that no function uses are inputs with no pull. Other inputs keep
  their own pull setting.
- Some functions can have more than one assignment, for example two Stop
  switches. Contact on any Probe input is contact.

## Encoders: hw and sw

- **hw**: a hardware pulse counter (PCNT). No CPU load, fast. The board has
  few PCNT units. The spindle encoder is always hw.
- **sw**: interrupts on each edge, decoded in software. Uses CPU time. Only
  for slow encoders, such as handwheels. Use it when no PCNT unit is free.
- Both count all four edges of A and B. Contact bounce on one line counts
  up and down again, so it cancels.

## Glitch filter

Each encoder has a filter, in µs:

- **hw**: the PCNT glitch filter. The counter ignores pulses shorter than
  this. The hardware sets the maximum.
- **sw**: the debounce time. A and B are read only after both are steady
  for this time. It is rounded up to the kernel tick.
- Handwheels default to the hw maximum, for mechanical contacts.
- A filter that is too long drops real edges. At save, the web client and
  the firmware check that the filter passes the edges of the function's
  top speed at the PPR from the settings. A filter of 0 on hw is not
  checked.
- A later PPR change in the settings is not checked. At boot, an
  out-of-limit encoder gives only a log warning.

## Switches

- Inputs are polled and debounced. A switch acts once, on the press.
- A switch held at boot does not act.
- A switch sends the same command as the display, with the same refusal
  rules. A refused command shows as a toast on the display.
- "Start here" starts the job at once, without Prepare.
- "Prepare / start here" acts as the display's start button: Prepare
  first, then start. On the MDI page, it acts as SEND. It does nothing
  while a job runs.
- "Stop" stops a running job. While no job runs, it first closes a shown
  message, then the run view, as a tap and Back on the display. With
  nothing to close, it sends `stop`.
- "Reset overrides" sets the feed override to 100% and clears the jog
  speed.
- "Handwheel x0.1" toggles fine handwheel travel. It is not saved.
- "Go to zero" moves Z to 0, then X to 0 (the routine `o<zero>`).
- "G54" to "G59" select the work coordinate system.
- "Mist" toggles the Mist output at once, also while a job runs. It is
  refused in estop.

## Home inputs

- "Z home" and "X home" are one input each.
- The default (pull up, invert on) is for a normally-open contact to GND.
  Set "invert" and "pull" to match your sensor. See
  [homing.md](homing.md#pin-settings).
- The "Home" switch sends `home`.
- Sensors, tailstock and wiring: see [homing.md](homing.md).

## Feed override encoder

- Each pulse changes the feed override of the running job by one step.
- Turns while no job with a feed override runs are ignored, with no toast.

## Jog

- Jog Z+, Z-, X+, X- buttons: a short press moves one step, a long press
  moves until the release.
- If a jog is refused (for example, the axis is off), the button does
  nothing more until you release it.
- "Jog step cycle" selects the next preset, then the custom step, then the
  first preset again.
- "Jog step encoder" sets a custom step. Each detent changes the step by
  the last digit that the display shows. A faster turn makes larger changes. On a preset,
  the first detent starts from that preset. The step is saved when the
  encoder stops.
- The step encoder counts one per quadrature cycle. To reverse it, invert
  A or B.

## Estop input

- "Estop" is one input each. You can add more than one, for example one
  button at each end of the lathe. Each edge raises an interrupt.
- The default (pull up, invert off) is for a normally-closed button to
  GND. Set "invert" and "pull" to match your button.
- An active input trips the estop. The axes stop at once.
- While an estop input is active, `estop off` is refused.

## Outputs

- "Running" is on while a job runs.
- "Estop" is on while the machine is in estop.
- "Mist" is on after `M7` or the Mist switch. It is off at boot, in estop,
  after Stop and after a job error. See [gcode.md](gcode.md#mist).

## Faults and recovery

- If no map is saved, the board defaults apply.
- At boot, an invalid assignment (bad pin, clash) is skipped and logged.
  In a clash, the first assignment stays.
- If a required function (Z motor, spindle encoder) has no pins, the
  machine has a pins fault. Axis moves are refused with `err pins: ...`
  and the display shows a toast. Settings and the web client still work.
- A motor with no pins refuses moves.
- To get the board defaults back, send `pins reset` on the serial
  console, then reboot. `pins` shows which map is in use.
- The pin map is part of the device backup. A restore applies it after a
  reboot.

## Targets

Board-specific pin notes are in the target docs, for example
[nanoels H5](targets/nanoels-h5.md#handwheels).
