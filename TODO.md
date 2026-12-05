# TODO

- G-code and ngc export and import.
- Custom modes as ngc routines. Native modes stay. The mode and its fields
  are structured comments in the file, so export and import carry them:
  ```
  (MODE, Knurl)
  (PARAM, depth, mm, 0.3, required)
  (PARAM, passes, count, 3)
  (PARAM, dir, choice, -|+, -)
  o<knurl> sub
  ...
  o<knurl> endsub
  ```
  One generic display page with parameter slots and Start/Stop. Values
  persist in `RunSettings` by routine name. The header is parsed at save
  on the device and on the web client. Open: comment syntax, field types,
  named or positional binding, values of removed fields, pass number and
  skip pass.
- DRO from glass scales, per axis: a present scale is the source of truth
  for position, otherwise motor steps. Needs a DRO panel; fixed stops in
  machine coordinates can be revisited then. Scale functions need their
  own default encoder filter, short enough for their fastest edges.
- add joystick support
- Pin map: reset to board defaults from the display menu, with a
  confirmation.
- Default pass count per entry in the thread library.
- Stepper driver alarm input support.
- Security: main firmware configuration and pendant OTA AP are
  unprotected.
- NGC. Never more lenient than LinuxCNC (branch 2.9, `src/emc/rs274ngc`);
  stricter is allowed, case by case.
  - G92: uses `#5210`–`#5219`. The parameters exist.
  - G28/G30: use `#5161`–`#5169` and `#5181`–`#5189`. The parameters exist.
  - G2/G3: refuse them while G17 is selected.
  - G4, G7, G76, G95.
  - Spindle speed and spindle-at-speed: M3–M5, S, G96, G97. Until then
    `_rpm` and `_spindle_on` are 0, and `_spindle_at_speed` is 1.
- Lock controls while an operation runs or is paused (`M0`/`M1`).
  - Allowed: Stop, E-stop, feed overrides, `dir` in Gear, skip step,
    coolant/mist (also from a mapped button), read-only actions (page
    navigation, DRO, status, logs), Start to resume a pause.
  - Refused, with a message: jog and handwheel on every axis, from every
    source (display, web, serial, pendant); all other mode parameters,
    pitch included; mode change; settings; zero; G-code and MDI start.
  - Firmware refuses the command, so every source gets the same rule.
  - Display: buttons for refused actions are disabled while locked.
  - Web: the MDI input is disabled while locked.
- Display MDI window with an on-screen keypad that has all characters
  useful in G-code.
- Live reverse in Gear and Async.
  - `dir` becomes live in Async too.
  - Running view: direction button for Gear and Async, hidden when taper
    is set.
  - With stop-after set, a live reverse runs only back to the start
    position of the operation (not zero after Start here), so the axis
    moves between start and end. Without stop-after, it runs until stopped
    or reversed.
  - Gear has no phase guard on reverse: a reverse re-links to the spindle
    at once and does not keep the thread phase. Document this in the
    manual.
