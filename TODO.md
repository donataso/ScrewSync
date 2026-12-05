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
- G54–G59 without home sensors, as in LinuxCNC: the offsets and the
  active system are always saved and restored. Without homing, machine
  zero is the power-on position. Show the system choice on the display
  and the web client.
- Diameter mode, as LinuxCNC G7/G8. A setting gives the default, G-code
  overrides it. In G7 every X word is a diameter; X depths in the modes
  are diametral. Stored values and `#<_x>` stay radius. M2/M30 do not
  reset it. The readout follows the setting; the keypad sends G7/G8 as it
  sends G20/G21.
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
