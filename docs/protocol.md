# ScrewSync — Command Protocol

Shared command set used by `main/` <-> `web/`, the display and the
serial console. One command dispatcher in `main/`, fed by thin transport
adapters (serial shell, WebSocket to `web/`, display UART). Firmware ->
display output is Nextion attribute-set commands, not this protocol's
replies; see `docs/screen.md`.

## Framing

- Serial console: line-oriented text, one command per line (`\n`-terminated),
  human-typeable over serial.
- Display (`main/lib/Nextion/Ui`): lead byte + command line + `FF FF FF`,
  sharing the stream with Nextion's own `FF FF FF`-terminated return
  frames; the lead byte is one Nextion never starts a return frame with.
  `ok` replies are dropped, `err` is shown as a toast. See `docs/screen.md`.
- Web (WebSocket, `main/lib/WebUi/WsCommand.cpp`): JSON. Request
  `{"type":"cmd","line":"<verb> [args...]","id":<n>}`. `id` (a non-negative
  integer) is optional. With an `id`, the client gets exactly one message
  with the same `id`: `{"type":"error","msg":"<reason>"}` on a failure;
  the query's own message (`settings`, `wifi` for `wifi status`, `cal`,
  `display`, `commands`, `ws`) for a query; else
  `{"type":"reply","msg":"<text after ok>"}`. Changes are still broadcast
  as the typed pushes below, without an `id`. Without an `id`, a failure
  gets the `error` message and a success gets no reply of its own.
- All JSON on the wire -- either direction -- is built with
  `zephyr/data/json.h` (`json_obj_encode_buf`/descriptors), never by hand
  with `snprintf`/string concatenation.

## Requests

- `<verb> [args...]` (e.g. `mode thread`, `jog step next`), or a G-code
  line (see [MDI](#mdi)).
- `settings set-all <json>`: applies every field present in one JSON object
  (bulk import, or a settings form saving several fields at once), through
  the same per-field validation as `settings set <field> <value>`, instead
  of one round trip per field.
- Speed settings are in du/min (field names with `DuPerMin`). Acceleration
  settings are in du/s² (`DuPerSec2`). The firmware computes the step
  rates from them and the axis `motorSteps` and `screwPitchDu`.
- Homing settings, per axis (suffix `Z` or `X`): `homeFastDuPerMin`,
  `homeSlowDuPerMin` (du/min), `homeLatchBackOffDu`, `homePullOffDu`,
  `homePositionDu` (du). Global: `requireHoming` (bool).
- NGC settings (bool, both on by default): `ngcLogging` (see
  [gcode.md](gcode.md#comments-and-log)) and `blockDelete` (see
  [gcode.md](gcode.md#lines)). They are in the backup and readable as
  `#<_ngc_logging>` and `#<_block_delete>`.
- `units`: 0 mm, 1 inch. `diameterMode` (bool): X readout and the X
  values of the modes as diameters, and the start `G7`/`G8` of G-code. See
  [manual.md](manual.md#diameter-mode).
- Feature switches (bool): `xMotorEnabled`, `homingEnabled`, `probeEnabled`,
  `pendantEnabled` (see [pendant.md](pendant.md)).
  A capability is its switch on and its function wired. A change applies
  after a reboot. Saving settings removes the functions of a feature that
  is off from the saved pin map.
- A switch that is missing from the saved settings, from a `settings reset`
  or from a backup is set at load: `xMotorEnabled` on; `homingEnabled` and
  `probeEnabled` on if their function is wired, else off. In a backup that
  has `pins`, the wiring is read from those pins, else from the saved pin map.
- A command that needs a missing capability gets `err <feature> disabled`
  (switch off) or `err <feature> not wired` (switch on, no function), with
  `<feature>` = `X motor`, `homing` or `probe`. This covers `power on x`,
  X jogs, X moves in MDI, `home`, and the modes that need X (`turn`,
  `thread`, `part`, `slot`, `ellipse`) or the probe (`probe`).
- At boot, a saved mode that needs a missing capability is replaced by
  `gear`.
- `bootState`: the state at power-on. `0` estop, `1` estop off with motors
  off, `2` estop off with motors on. A reset pin, USB serial/JTAG reset or
  software restart (`reboot`, WiFi change, firmware update) counts as
  power-on. Other restarts (watchdog, brownout) and an active estop input
  give estop.
- Serial/UART replies are `ok [data]` / `err <reason>`.
- Any command on any transport gets `err busy: flashing` instead of
  running while machine state is `flashing`.
- While machine state is `estop`, `start`, `home`, `jog`, `spindle angle`, MDI
  lines and `o<...>` calls get `err busy: estop`. All other commands run.
- `jog step [[custom] <deci-microns>|next]`: shows or sets the jog step.
  `custom` sets the custom step and selects it, also on a preset value.
  `next` selects the next preset, then the custom step, then the first
  preset.
- `jog speed <du/min|0>`: sets one top speed of jogs for both axes, capped
  at each axis's rapid speed. 0 clears it. Handwheels do not use it.
- `jog fine [on|off|toggle]`: handwheel travel x0.1. Not saved.
- While a mode runs or is paused, MDI or homing runs, `jog z|x +|-` gets
  `err jog <axis>: stop first` on both axes, and handwheel turns are
  dropped. `power`, `jog step <value>`, `jog fine <value>` and `jog speed` get
  `err ...: stop first`.
- `estop` / `estop on` / `estop off`: `estop` alone replies
  `ok state=<name>`. `estop on` trips the EStop. `estop off` clears it. It
  does not enable the motors. While `flashing`, `estop on` gets
  `err busy: flashing`. While an estop input is active, `estop off` gets
  `err busy: estop input active`.
- `home`: homes X (if the X motor exists), then Z. It is refused unless the
  machine is idle, without the homing capability, without a home input
  (`err no home switch`) and while an
  axis is off. `stop` ends it. A failure shows in `error` and the axis is not
  homed.
- `unhome`: clears the homed state of both axes. Refused unless the machine
  is idle.
- `spindle angle [<deg>]`: makes the current spindle angle `<deg>` (0
  without a value). Refused unless the machine is idle.
- While `requireHoming` is on, with home switches, and an axis is not homed:
  `start`, `jog`, `o<...>` calls and MDI lines with a move get `err not homed`.
  G-code that does not move (G54–G59, `G10 L20`) runs.
- `power on|off [z|x]`: turns the motors on or off, both axes without an
  axis. `power on` gets `err busy: estop` in estop. `power on x` gets the
  X motor error when the X motor capability is missing; the `status` push
  then has `enabled` false for X.

## MDI

- A line that starts with G, M, T, F, X or Z, then a digit, sign or dot,
  or with `#` or `(`, is G-code (LinuxCNC dialect), e.g. `G91 G0 Z-1`,
  `#<depth> = 0.5`, `(PRINT, hi)`. Reply: `ok free=<n> steps=<k> done=<d>` when queued,
  else `err <reason>`. The language is in [gcode.md](gcode.md), "MDI".
- `@` before a line marks a UI line (display, switches, web buttons). It
  gives every mode it needs, e.g. `@G21 G91 G0 Z1`.
- The reply to an accepted line is `ok free=<n> steps=<k> done=<d>`:
  `n` is the number of free steps in the MDI queue, `k` the steps this
  line queued (a PRINT is one step) and `d` the count of completed MDI
  steps when the line was queued. On WebSocket it is
  `{"type":"reply","msg":"free=<n> steps=<k> done=<d>"}`. The line is done
  when the completed count reaches `d` plus the steps queued before it
  and `k`. One line can make several steps; a line that does not fit gives
  `err queue full`. The `status` push carries `mdiFree` and `mdiDone` (the
  completed count; a stop or failure does not count the dropped steps)
  and goes out when either changes. A client sends the next line only
  while it has free steps.
- Lines queue while a move runs; a full queue gives `err queue full`.
  Refused while a mode runs. `stop` stops both axes and clears the queue.
- MDI owns both axes while it moves; a jog stops it.
- The result of a G38 move is a push:
  `probe z|x found=0|1 pos=<work du> motor=<du>` on the serial console,
  `{"type":"probe","msg":"z|x found=… pos=… motor=…"}` on the WebSocket.
  `motor` is `#<_probe_motor>` in du.

## G-code language

The language, its parameters and its comments are in [gcode.md](gcode.md).

## Routine calls

- `o<name> call [<arg>]...` runs a routine (see [gcode.md](gcode.md),
  "Routines") as a G-code job, whatever the selected mode. It is refused
  while a job or MDI runs. It claims only the enabled axes.

## Modes

- `mode [<name>]` selects (refused while running) or reports mode, run
  state, phase, pass and the last job error. `start [zero]` (`zero`: the routine
  `o<zero>` first, then the mode starts where it ends), `stop`, `skip` (next
  depth pass of a multi-pass mode).
- `prepare`: opens the run view of the selected mode on the display, as
  Prepare. Refused without a display or while running.
- `back`: closes a shown message, else the run view, as a tap and Back on
  the display. Refused without a display or with nothing to close.
- `override [status] | + | - | reset [all]`: feed override of the running job
  or MDI move, percent of the set feed, clamped to `Mode::OVERRIDE_*_PCT`.
  Refused when nothing runs or in thread; back to 100 on each `start` and
  when MDI starts from an empty queue. `reset all` also clears the jog
  speed, and is not refused.
- Parameters, one verb per mode: `<mode> [status]` lists `name=value ...`;
  `<mode> <param> <value>` sets one. Lengths/pitches in deci-microns,
  speeds in deci-microns per minute, tapers as half-angle degrees (+ =
  diameter grows toward the chuck, regardless of feed direction), `axis
  z|x`, `dir -|+`, `hand rh|lh`, `spindle fwd|rev`, flags `on|off`. While
  a mode, MDI or homing runs, a param of any mode gets `err <mode> <param>: stop first`,
  except `dir` of a running `gear` or `async`.
- Spindle-fed modes (turn, thread, part, ellipse) cut in the `spindle`
  rotation and stop with `wrong spindle direction` on the other.
- `thread preset <group> <designation>` fills pitch, depth, taper and
  `angle` (included flank angle) from the thread table. `flank
  off|on|side`: radial, alternating or one-side flank infeed. Each pass
  shifts along Z to slide down the flank the previous pass cut; `side`
  always shifts ahead in the cut direction. `spring on`: one extra pass at full depth.
- `turn finish <du>`: finish allowance, 0 = no finish pass. The `passes`
  cut the depth less the finish, then one pass cuts to the full depth at
  `finish-feed` (start refused while it is 0). `turn spring on`: one extra
  pass at full depth, at `finish-feed` when `finish` is set. Neither counts
  in `passes`.
- `threads groups | list <group> [<offset>] | reset`: thread table names,
  paged designations (`next` = offset to continue from), back to the
  built-in defaults.
- `probe` is a display panel, not a mode: it has no params, and `start`
  is refused.

## Calibration

- `cal count`: the raw spindle encoder count. See `docs/calibration.md`.
  Over the WebSocket the reply is `{"type":"cal","msg":"<reply>"}`.

## Thread table (HTTP)

- `GET /threads`: the whole table, `{"groups":[{name, depthExternal,
  depthInternal, taper, flankAngle}], "entries":[{group, designation, majorDu,
  pitchDu}], "overrides":[{group, designation, depthExternalDu,
  depthInternalDu, hasTaper, taper}]}`. Group depths are factors of the
  pitch; taper is diameter change per length, + = growing toward the chuck
  (external; internal flips it). `overrides` lists only entries with their
  own depth (0 = group's) or taper (`hasTaper`).
- `POST /threads`: replaces the whole table (same JSON, `overrides`
  optional). Validated as a whole, then stored in full; replies `ok` or the
  reason. Names and designations may not contain spaces or commas.

## Pin map (HTTP)

- `GET /pins`: the board and the saved map.
- `GET /pins/functions`: the function table. Each function has `features`:
  the features it belongs to (`xMotor`, `homing`, `probe`). The pin editor
  hides the functions of a feature that is off.
- `POST /pins`: validates and saves a map. Refused unless idle. Applies
  after a reboot.

## Capabilities (HTTP)

- `GET /capabilities`: `{"has_x_motor":bool,"has_endstops":bool,
  "has_probe":bool}`, from the pin map in use. A capability is its switch on
  and its function wired. `has_x_motor`: the X motor switch is on and an X
  motor is assigned. `has_endstops`: the homing switch is on and a home
  input is assigned. `has_probe`: the probe switch is on and a probe input
  is assigned. Also `has_pendant` (see [pendant.md](pendant.md#protocol)).

## Backup (HTTP)

- `GET /backup`: one JSON file, `{"settings":{...}, "run":{jogStepDu,
  mode, "modes":[{mode, params}]},
  "threads":{...}, "pins":{...}, "pendant":{...}, "configVersion":n}`.
  `settings` is the `settings` push's
  fields, `threads` the `/threads` shape, `params` the `<mode> status`
  line, `pins` the `GET /pins` shape, `pendant` the pendant maps (see
  [pendant.md](pendant.md#protocol)).
- `configVersion`: the settings format of the file. A file without it is
  version 0. On restore, older settings are converted to the current
  format, as the saved settings are at boot.
- A `settings` section without a feature switch gets the default of a
  missing switch (see "Requests").
- `POST /backup`: refused unless idle. Every section present is validated
  first, then all are applied; absent sections and fields keep their current
  values. `pins` is saved only if it differs from the saved map, and applies
  after a reboot. Replies `ok` or the reason.
- In `settings`, the old fields `speedStart`, `speedRapid`,
  `speedManualMove` (steps/s) and `acceleration`, `deceleration`
  (steps/s²) with the axis suffix are converted to the `DuPerMin` and
  `DuPerSec2` fields, with the
  `motorSteps` and `screwPitchDu` of the same file, else of the active
  settings. A new field in the file wins. `speedRapid` wins over `speedManualMove`.

## G-code (HTTP)

- Dialects: `lathecode`, `linuxcnc`, `ngc` (see [gcode.md](gcode.md),
  "Dialects"). An `ngc` program is a routine. A saved routine can not be
  replaced or deleted while a G-code job runs.
- Upload body: `<dialect>\t<name>\n`, then the program text. The checks
  of an upload are in [gcode.md](gcode.md), "Load and checks". A failure
  replies 400 `{"ok":false,"error","line"}` (line 0 = not tied to a line).
- `POST /gcode/save`: stores a new program. `POST /gcode/run`: makes it the
  active program without saving. `POST /gcode/update?id=`: replaces a saved
  one; an empty dialect, name or program keeps the stored one.
  `POST /gcode/select?id=`: loads a saved program as the active one.
  Success replies `{"ok":true,"id","active"}`.
- `GET /gcode`: `{"programs":[{id, name, dialect, size}], "free", "active"}`.
  `active` is `null` or `{name, dialect, size, steps, id, version, error,
  errorLine}` (`id` null if unsaved, `steps` = motion moves, null if
  unknown, `error` null or why the program does not parse with the current
  settings, `errorLine` its 1-based line, 0 if none; `start` is refused
  with it).
- `GET /gcode/program?id=` / `GET /gcode/active`: program text.
  `POST /gcode/delete?id=`.
- The web client does not send or upload a program that has an X word when
  `has_x_motor` is false, or a program or routine that has G38 when
  `has_probe` is false. A routine with an X word is sent. It shows the
  reason instead.
- `start` and `o<...> call` check the capabilities before any move (see
  [gcode.md](gcode.md), "Capability checks"). An X word or an X move
  without the X motor capability gets `err X motor disabled` or
  `err X motor not wired`. A G38 move without the probe capability gets
  `err probe disabled` or `err probe not wired`.
- Anything that would change the active program is refused while a G-code
  job runs.
- `POST /display-preview?ox=&oy=&s=`: baseline JPEG for the display's
  G-code panel. Image px = (`ox`, `oy`) + (Z, X) mm × `s`; used to place
  the live tool marker.

## Pushes (WebSocket)

Each pushed on connect, periodically where it's live telemetry, and again
right after any command changes that domain:

- `{"type":"status", ...}` -- axis work position (`posDu`)/moving, spindle RPM, `state`
  (`"idle"|"running"|"flashing"|"estop"` -- see `docs/design.md` "Machine
  state"). Web reads this field rather than inferring busy/flashing from
  anything else; firmware mirrors the same state to the display. Also the
  mode, `job` (`phase`, `pass`, `passes`), `feedOverride` (percent),
  `error` (why the last job ended
  on its own), `params` (the current mode's `name=value ...`) and
  `probeContact` (the live probe input state), `homing` (homing runs),
  `wcs` (the active system, `"G54"`–`"G59"`), `mdiFree` (free steps in
  the MDI queue) and `mdiDone` (completed MDI steps). Each axis object
  has `homed`.
- `{"type":"capabilities","has_x_motor":bool,"has_endstops":bool,"has_probe":bool}`
  -- sent once on connect, same values as `GET /capabilities`.
- `{"type":"inputs","pins":{"<gpio>":0|1,...}}` -- raw level of each sampled
  connector pin, keyed by GPIO number as in `GET /pins`. Sampled pins: the
  non-encoder inputs of the active pin map and the unused connector pins.
  Outputs, encoders and reserved pins are not in it. Pushed only to clients
  that sent `inputs on`: once on subscribe, then on each change, with a
  minimum interval between pushes. The level has no invert applied. The
  firmware samples the pins only while a client is subscribed. `inputs off`
  or a disconnect ends the subscription. Both commands are handled by the
  WebSocket session and send no reply.
- `{"type":"settings", ...}` -- machine config.
- `{"type":"wifi", ...}` -- WiFi status.
- `{"type":"scan", ...}` -- WiFi scan results.
- `{"type":"metrics", ...}` -- system load/uptime/heap.
- `{"type":"probe","msg":"..."}` -- a G38 result; see "MDI".
- `{"type":"print","msg":"..."}` -- a `(PRINT, ...)` line, `print <text>`
  on the serial console. `LOG` and `DEBUG` lines are not pushed.
- `{"type":"cal","msg":"..."}` -- a `cal` reply; see "Calibration".
- `{"type":"error","msg":"..."}` -- only on a failed command.
- `{"type":"reply","msg":"...","id":n}` -- see "Web" above.

## Introspection

- A `commands` query lists the live command set (syntax/description) --
  clients pull the grammar from the device rather than hardcoding it.

## Display UI upload (display UART)

Separate from the line-oriented command set above -- binary, and not a
protocol of our own design. The display stays on its stock, closed Nextion
firmware (see `docs/screen.md`); `main/lib/Nextion` just replays
Nextion's own documented TTL serial upload protocol (`whmi-wri`) to push a
`.tft` compiled from the `nxwright`/Nextion Editor source in `displays/nextion/5in/`:

- Try `connect` at each of `CONNECT_BAUD_CANDIDATES` (preceded by an empty
  command) until a `comok` reply.
- Send `whmi-wri <fileSize>,<UPLOAD_BAUD>,0`; switch to `UPLOAD_BAUD` if
  connected at another baud.
- Wait for ACK byte `0x05` -- display accepted the upload.
- Stream the `.tft` in `PACKET_SIZE` packets, waiting for `0x05` after each
  one (including the final, possibly partial, packet).
- Switch to `LINK_BAUD`, the UI's operating baud (`displays/nextion/5in/program.nx`),
  and wait for byte `0x88` (display flashed and restarted).

`main/lib/WebUi`'s `POST /update-display` drives this from the uploaded
`.tft`'s `Content-Length`, relaying the body straight through as it arrives.
