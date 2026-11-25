# G-code

## Differences from LinuxCNC

Stricter:

- All syntax errors are found at save, also in code that never runs.
- `%`, and M2/M30 as a literal number, are looked for at load. A program
  with neither is refused, also if `M#1` or a routine would end it.
- The number of subs per program is limited. Duplicate `sub` names are
  refused.
- A `sub` inside a block is refused.
- Computed labels, `o[<expr>]` and `o#<n>`, are for `call` only.
- A label belongs to one block of its sub, or of the main program.
- `break` and `continue` need the label of an open `while` or `do`.
- `return` outside a sub is refused.
- `endsub` with the label of another sub is refused.
- Only one sign before a value: `--1` is refused.
- `0 ** -1`, and a negative base with a power that is not an integer, are
  errors.
- `MOD` by 0 is an error, also in a condition.
- `#<a>=5 #<b>=#<a>` is an error if `a` is new.
- `EXISTS` takes named parameters only.
- A write to the offsets of G55–G59 needs home switches, as `G10 L20`.

Other:

- `/` lines are skipped; block delete cannot be turned off.
- A line that comes by the serial console, the display or the WebSocket can
  be shorter than a LinuxCNC line.
- The text of a `MSG`, `PRINT`, `DEBUG`, `LOG` or `ABORT` comment loses its
  leading and trailing blanks and is cut if it is too long. A `PRINT` or
  `ABORT` text that grows by its parameters is cut too.
- `PY`, `PYRUN` and `PYRELOAD` comments are plain comments.
- `%` and `%.` that do not make a format are printed as they are. LinuxCNC
  drops the `%` of `%.`.
- `PRINT`, `LOG` and `DEBUG` go to the log of the firmware.
- In MDI, `MSG` and `ABORT` do nothing.
- If a program calls a `sub` before it passes it, the step count of the
  program is unknown, and the check for axes and probe at job start stops
  at that call. Each move is still checked when it runs.
- A `break` or `return` out of a loop does not change how other loops run.
- A LatheCode program needs no M2 or M30: its end of file does the M2 actions.
- M2 and M30 do the LinuxCNC actions, except those of the ignored codes.
- A program and the MDI session start with no motion mode (LatheCode: G1), and
  each has its own modal state. LinuxCNC keeps one state: after M2 it is G1.
- The start unit is the units setting, not the ini file. A program without
  G20/G21 logs a warning at load with that unit; a G20/G21 that a
  computed code gives is not seen.
- M3–M5, M7–M9, S, T, G40, G49, G64 and G97 do nothing and log a warning:
  each code once for each run of a program or routine call, an MDI line each
  time. G17 only sets the plane. G96 is refused.
- `P` and `Q` of G64 are accepted, a negative one too.
- `#<_spindle_at_speed>` is always 1. LinuxCNC has no such name.
- The predefined names of LinuxCNC that the firmware does not use (`_y`,
  `_mist`, `_ccomp`, ...) are constants: the LinuxCNC value where it is
  fixed, else 0. `_vmajor` and `_vminor` come from the firmware version
  (a tag `M.N.m` gives `M.N` and `0.m`); without a tag they are 0.
- The offsets of the other axes and of G59.1–G59.3 are plain saved numbers
  with no effect.
- The saved numbers are saved only with home switches. A `#5220` that is
  not G54–G59 gives G54 at boot, as `#5220` outside 1–9 does in LinuxCNC;
  G59.1–G59.3 do not exist.
- Selecting the active system again does not load a changed offset, as in
  LinuxCNC.
- `#5599`, `#5600`, `#5601` and `#5399` are plain numbers. LinuxCNC sets
  the last three from I/O.
- `_rpm` and `_spindle_on` are 0 and `_feed_override` is 1: M3 and S are
  ignored.
- `_plane` is G17 until G18, `_motion_mode` is 800 without a motion mode. G38.2
  to G38.5 are modal and give 382 to 385.
- In a dry run, a global number that the program did not write is unknown,
  so the step count of the program is unknown.
