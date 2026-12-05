# G-code

LinuxCNC [G-code](https://linuxcnc.org/docs/html/gcode/overview.html) for
the Z and X axes. Positions are radius; in `G7` X words are diameters.
Transport, commands and replies:
[protocol.md](protocol.md).

## Dialects

| Id          | Use                        | End of program     |
|-------------|----------------------------|--------------------|
| `linuxcnc`  | Programs, MDI lines        | `M2`, `M30` or `%` |
| `lathecode` | Programs made by LatheCode | End of file        |
| `ngc`       | Routines                   | None               |

- [LatheCode](https://kachurovskiy.com/lathecode/) starts in G1 mode.
  `G32` is the synchronized move; `G33`, `G7` and `K` are refused. On a
  `G32` line `F` is the lead; a later `G32` without `F` keeps it. X is
  radius, whatever the `diameterMode` setting.
- A `; Axes expected:` header other than `Z+ points right, X+ points down`
  is refused.

## Codes

| Code            | Notes                                             |
|-----------------|---------------------------------------------------|
| `G0`, `G1`      | `G1` needs `F`. The feed override applies to `G1` |
| `G33`           | Needs an axis word and `K`. No `F`                |
| `G38.2`–`G38.5` | One axis word, `F`. Modal                         |
| `G80`           | Clears the motion mode                            |
| `G10 L20 P<n>`  | `P0` is the active system, `P1`–`P6` are G54–G59  |
| `G53`           | Needs `G0` or `G1`, `G90` and an axis word        |
| `G54`–`G59`     | Select the work system                            |
| `G18`           | Sets `_plane` only                                |
| `G20`, `G21`    |                                                   |
| `G90`, `G91`    |                                                   |
| `G94`           | The only feed mode                                |
| `G7`, `G8`      | Diameter and radius mode for X words              |
| `M0`, `M1`      | Pause until start. No optional stop switch        |
| `M2`, `M30`     | End the program                                   |

- Words: `G M Z X F K L P Q S T`. A letter is used once, except `G` and
  `M`. Code numbers are exact to one decimal.
- An axis word without a motion code uses the last motion code. A program
  and an MDI session start with none: that is an error.
- `F` is units per minute along the path. A program starts with no `F`.
- `G0` uses the rapid speed setting of the axis. In a program, `G0` and
  `G1` pause while the spindle is stopped. In MDI and routine calls they
  do not.
- `G38.2`/`.3` stop on contact, `.4`/`.5` when it opens. `.2`/`.4` give an
  error if the input does not change before the target. A move is an
  error if the input already has the ending state. The axis stops with no
  deceleration. The result is in `#5061`, `#5063`, `#5070` and
  `#<_probe_motor>`.
- `G80` with axis words is an error, unless the line has `G10`.
- `G10` needs an axis word and no motion code other than `G80`.
- Without home switches, machine zero is the power-on position.

### Ignored codes

`M3`, `M4`, `M5`, `M8`, `S`, `T`, `G17`, `G40`, `G49`, `G64` and `G97` log
a warning and do nothing. `M7` does the same when no Mist output is
assigned. `G17` still sets `_plane`. `P` and `Q` of `G64` are accepted. A
warning comes once per code in a run of a program or routine call, and each
time in an MDI line. `S` must not be negative. `T` must be a whole number,
0 or more.

### Mist

- `M7` turns the Mist output on. `M9`, `M2` and `M30` turn it off, also the
  end of a LatheCode file.
- The axes stop before it changes.
- `M0`, `M1`, feed hold and a closing `%` keep it on. Mist from MDI stays on
  into a job.
- Stop, estop, an error in a job and a failed MDI step turn it off. Jog and
  handwheel do not.
- The Mist switch toggles the output at once, in any mode. See
  [pins.md](pins.md#switches).

### Refused codes

All other codes and words are refused: for example `G2`, `G3`, `G4`,
`G28`, `G30`, `G76`, `G92`, `G95`, `G96`, `G59.1`–`G59.3`, `M6`, `M98`,
`M99`, and axis words other than `Z` and `X`. `G10` takes only `L20`.

Also errors: two codes of one modal group on a line (`G80` with another
motion code is allowed, the other counts); `K` without `G33`; `L` without
`G10`; `P` or `Q` without `G10` or `G64`.

### Order in a line

Values are read, assignments stored, the comment runs. Then: `F`,
`M7`/`M9`, `G20`/`G21`, `G7`/`G8`, `G90`/`G91`, `G18`, `G54`–`G59`, `G10`/`G38`/move,
`M0`/`M1`/`M2`/`M30`. So `G21 F100` reads `F` in the unit before `G21`.

## Program start and end

- A program starts with `G90`, `G17`, no `F`, no motion mode (LatheCode:
  `G1`), the active work system and the current tool position. A program
  and the MDI session have separate modal state.
- The start unit is the `units` setting, for all dialects and MDI. A
  program without a literal `G20` or `G21` logs a warning at load with that
  unit.
- A `linuxcnc` program and MDI start in `G7` when the `diameterMode`
  setting is on, else in `G8`.
- `M2` and `M30` select G54 with its stored offsets, `G17`, `G90`, `G94`,
  motion mode `G1`, and clear `F`. `G20`/`G21`, `G7`/`G8` and all
  parameters stay.
  They turn the Mist output off. Spindle, compensation and overrides have
  no state.
- The end of a LatheCode file does the `M2` actions.
- A `linuxcnc` program needs `M2` or `M30` as a literal number (also in a
  block or a sub), or a closing `%`. Otherwise the load is refused. A
  routine, an MDI line and a call need no end.
- A run that reaches the end of the file without `M2`/`M30` stops with an
  error, unless the file ends with `%`. A `%` end does not do the `M2`
  actions.
- After an `M2` or `M30` outside all blocks, only `sub` blocks are read.

## Lines

- `/` at the start of a line in a program, routine or call: with the
  `blockDelete` setting on, the whole line is skipped, O-words and comments
  included. With it off, the line runs as if the `/` were not there. After
  an `N` word it is an error in both cases. In MDI a `/` line is an error,
  whatever the setting is.
- A change of `blockDelete` parses the active program again at once. If
  that gives an error, the setting applies, the program stays active, and
  `start` is refused with the error. Routines and calls use the new value at
  their next parse.
- An `N` word is allowed only at the start of a line.
- `%` as the first non-blank line starts the percent form. The next `%`
  line ends the file. Any other `%` line is an error.
- A line from the serial console, the display or the WebSocket can be
  shorter than a line in a file.

## Parameters

Programs and `M2` do not clear parameters. MDI and jobs share them. Names
of the main level keep their values until reboot. Numbers go up to `#5601`.
A number out of range is an error. `#31` and up are 0 until set. Positions
are in program units.

### Numbered parameters

- `#5021`–`#5029`: machine position. X `#5021`, Z `#5023`. Read-only.
- `#5061`–`#5070`: last G38 move. X `#5061`, Z `#5063`. `#5070` is 1 if the
  input changed. Writable.
- `#5161`–`#5169`, `#5181`–`#5189`, `#5210`–`#5219`: G28, G30 and G92. No
  code uses them.
- `#5220`: active system, 1 (G54) to 6 (G59). A select and `M2` write it.
  A write selects no system.
- `#5221` and up: stored offsets, in mm, 20 numbers per system. G54: X
  `#5221`, Z `#5223`. A write to the offsets of the active system applies
  when that system is selected after another one. `M2` applies the G54
  offsets. The numbers of the other axes and of G59.1–G59.3 have no effect.
- `#5400`–`#5413`: tool data, 0. Read-only.
- `#5420`–`#5428`: position in the work system. X `#5420`, Z `#5422`.
  Read-only.
- `#5599`: `DEBUG` switch. 1 at boot.
- `#5399`, `#5600`, `#5601`: plain numbers.
- Saved when nothing runs or moves:
  `#5161`–`#5169`, `#5181`–`#5189`, `#5210`–`#5220` and the offsets. At
  boot, a `#5220` that is not G54–G59 gives G54.

### Predefined names

Read-only. A write is an error.

- As in LinuxCNC: `_x`, `_z`, `_abs_x`, `_abs_z`, `_metric`, `_imperial`,
  `_absolute`, `_incremental`, `_feed`, `_motion_mode`, `_plane`,
  `_coord_system`, `_line`, `_call_level`, `_value`, `_value_returned`.
- `_motion_mode` is 800 without a motion mode; G38.2–G38.5 give 382–385.
  `_plane` is 170, or 180 after `G18`.
- `_lathe_diameter_mode` is 1 in `G7`, `_lathe_radius_mode` 1 in `G8`.
- Constants: `_units_per_minute`, `_feed_override` 1; `_units_per_rev`,
  `_rpm`, `_spindle_on` 0.
- `_vmajor`, `_vminor`: from a version tag `M.N.m`: `M.N` and `0.m`; 0
  without a tag.
- `_mist`: 1 while the Mist output is on, else 0. In MDI it includes the
  queued lines.
- Other LinuxCNC names (`_y`, `_ccomp`, ...) are constants: the
  LinuxCNC value where it is fixed, else 0.
- `_ini[...]` and `_hal[...]` are not supported.

### Names that LinuxCNC does not have

All are read-only.

- `#<_probe_motor>`: motor position of the probed axis at the last G38
  trip, without backlash compensation.
- `#<_probe_contact>`: 1 if the probe input has contact.
- `#<_spindle_at_speed>`: always 1.
- `#<_has_x>`, `#<_has_probe>`: 1 if the X motor or probe capability works.
- Each settings field as `#<_name>`, snake case, `Du`, `DuPerMin` and
  `DuPerSec2` dropped: `probeFeedDuPerMin` is `#<_probe_feed>`. Lengths,
  speeds and accelerations read in program units.

## Expressions

As in LinuxCNC, with these points: `EQ`, `NE`, `GE`, `LE` use the LinuxCNC
tolerance; `GT`, `LT` are exact. `AND`, `OR`, `XOR` have one precedence
level. `EXISTS` takes `#<name>` only and looks up a local name in the
current call level only.

## O-words

As in LinuxCNC, with these points:

- All `elseif` conditions are evaluated, also after the taken branch. The
  result is then ignored.
- `repeat [x]` rounds x to the nearest whole number, ties to even.
- `break` and `continue` close the inner blocks. `continue` goes to the
  condition.
- A `sub` can come after its call, also after `M2`. It is an error if the
  main program passes it after a call of it.
- Arguments that a call does not give are 0. `#<_value>` keeps its value
  until the next `return` or `endsub`.
- O-words are refused in MDI.

## Comments and log

- `;` comments never run. Of the `( )` comments of a line only the last one
  runs. Comments on O-word lines and in skipped blocks do not run.
- Keywords: `MSG,` `PRINT,` `LOG,` `DEBUG,` `ABORT,`, any case, no blank
  inside. Other comments, `LOGOPEN`, `LOGAPPEND`, `LOGCLOSE` and `PY...`
  too, are plain comments.
- The text loses leading and trailing blanks and is cut if too long.
- `MSG` is the job phase and replaces no parameter. `ABORT` ends the job
  with its text as the error.
- `PRINT` is a push and an info log line. `LOG` is an info log line.
  `DEBUG` is a debug log line, only if `#5599` is above 0.
- Parameters in `PRINT`, `LOG`, `DEBUG` and `ABORT` are replaced by their
  values. `%d`, `%f`, `%.<n>f` (n one digit) set the decimals until the end
  of the comment. A `%` that makes no format is printed as it is. A
  parameter that cannot be read prints `######`.
- Log module: `gcode`. Warnings: ignored codes, a program without a start
  unit. Errors: a refused upload, start, call or MDI line, and a job error.
  With the `ngcLogging` setting off, the `PRINT`, `LOG` and `DEBUG` lines
  and these warnings and errors are not logged. The `PRINT` push and the
  error replies stay. A dry run logs nothing.

## Routines

- A program saved as `ngc` is a routine. Its name (lower case, no blanks)
  is its label. It must define `o<label> sub`. Names are unique. It is
  never the active program.
- A saved routine replaces the built-in one with the same label
  (`main/lib/GcodeStore/routines/`).
- `call` finds its sub in this order: a sub of the same routine, a sub of
  the main program that it has passed, a saved routine, a built-in
  routine, a sub of the main program that comes later.
- A routine shares the modal state of its caller.
- Built-in routines (axis 0 is Z, 1 is X; direction -1 or 1):
  - `o<probe> call [<axis>] [<dir>]`: see [probe.md](probe.md).
  - `o<zero> call [<z>] [<x>]`: rapid to work zero on each axis given 1,
    Z first. Skips X without the X motor capability.
  - `o<backlash> call [<axis>] [<dir>] [<runs>]`: see
    [calibration.md](calibration.md). Prints `backlash <mm>`.

## MDI

- Parameters and expressions are evaluated when the line is queued. A line
  is queued whole or refused.
- The modal state stays between lines. With an empty queue, a line starts
  from the current position.
- A UI line (`@`) runs on a fresh modal state and changes only the
  position of the session.
- The start unit is the `units` setting until the session has a `G20` or
  `G21`. `G7`/`G8` follows the `diameterMode` setting until the session has
  a `G7` or `G8`. A UI line always uses both settings.
- `M0`, `M1`, `MSG` and `ABORT` do nothing. `M2` and `M30` do the `M2`
  actions and end nothing.
- `PRINT`, `LOG` and `DEBUG` take one queue slot, take their values when
  the line is accepted and go out when the moves before them end.
- A line is refused while a G38 move is queued.

## Load and checks

- A program is parsed, then run dry to count its motion steps. A routine is
  only parsed.
- All syntax errors are found at save, also in code that never runs. A
  program that does not fit the parser memory gives `program too complex`.
- A program with a known count of 0 steps is refused, unless it has an
  `M7` or `M9`. Mist steps are not in the count.
- The count is unknown after a G38 move, a routine call, a call of a sub
  before the main program passes it, `ABORT`, and any value known only at
  run time: a position, a work offset, a probe result, the probe input, the
  mist state, a global number that the program did not write.

### Capability checks

- Without the X motor capability, a program or call line with an X word is
  refused. An X word is `X` and a digit, sign, dot, `#` or `[`, outside
  comments and `<names>`.
- `start` and a call run the program dry before any move, routines
  included, up to the first value known only at run time. They refuse an X
  move without the X motor and a G38 move without the probe. Routines are
  not checked by text.
- Each move is checked again when it starts.

## Differences from LinuxCNC

Described above: ignored and refused codes, mist, start unit, modal state of
programs and MDI, `M2` actions, end of a LatheCode file, saved numbers,
extra and constant names, block delete, comments, log, MDI.

### Stricter

- All syntax errors are found at save, also in code that never runs.
- A `linuxcnc` program with no `%` and no literal `M2`/`M30` is refused.
  `M#1` or a routine that ends the program does not count.
- Sizes are limited: line length, words and assignments per line, named
  parameters, subs, depth of blocks, calls and expressions. Lines and
  nested calls are below the LinuxCNC limits. A program that does not fit
  is refused.
- A duplicate `sub` name is refused. A `sub` inside a block is refused.
- A `/` line in MDI is an error.
- A computed label, `o[<expr>]` or `o#<n>`, is for `call` only.
- A label belongs to one block of its sub, or of the main program.
- `break` and `continue` need the label of an open `while` or `do`.
- `return` outside a sub and `endsub` with the label of another sub are
  refused.
- Only one sign before a value: `--1` is refused.
- `0 ** -1` and a negative base with a non-integer power are errors.
- `MOD` by 0 is an error, also in a condition.
- `#<a>=5 #<b>=#<a>` is an error if `a` is new.
- `EXISTS[#1]` is refused.

### Other

- A routine is a saved program. LinuxCNC reads it from a file.
- In LinuxCNC a loop left by `break`, `continue` or `return`, or a
  recursive loop, can change how a later loop runs. Here no loop changes
  another.
