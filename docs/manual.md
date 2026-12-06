# Manual

How to operate ScrewSync. For wiring and flashing, see
[install.md](install.md).

## First setup

- Machine settings are on the web client. Units and radius or diameter
  are also in the display settings. See [Wi-Fi](#wi-fi).
- The settings show speeds in mm/min and accelerations in mm/s². With
  inch units, they show in/min and in/s².
- Axis directions: -Z moves toward the chuck, -X moves toward the
  centerline (ISO 841). If an axis moves the wrong way, toggle
  `invertDirectionZ` or `invertDirectionX`.
- Encoder: the spindle angle must increase when the spindle turns
  forward. If it decreases, toggle `invertEncoder`.
- Pins: to move a function to another connector pin, or to add switches
  and outputs, use the Pins page on the web client. See
  [pins.md](pins.md).

## Wi-Fi

1. With no saved network, the controller starts an open access point
   (AP). Its name is `ScrewSync-` followed by four characters of its
   hardware address.
2. Connect a phone or a computer to the AP. Open the IP address that the
   display shows, then `/wifi`.
3. Save the SSID and the password of your network. The controller
   connects to that network as a station.
4. Read the new IP address on the display, or open
   `screwsync-xxxx.local` (the AP name in lower case).

- The web client shows the saved networks. Use it to scan, to join a
  network, and to remove one.
- The Network view of the display turns Wi-Fi on or off, forces AP mode
  and shows the status and IP address. Force AP to get the AP again, for
  example after you move the machine.

## Screen

- Each mode keeps its values.
- The display and the web client show the same state.

## Features

- The X motor, Homing and Probe features can be switched off on the
  display and on the web client. A feature works when its switch is on and
  its function has pins (see [pins.md](pins.md)).
- A change is saved at once and applies after a reboot. Turning a feature
  off removes its functions from the saved pin map.
- Without the X motor, the modes that need X (Turn, Thread, Part, Slot,
  Ellipse) are hidden on the display and the web client. The web client
  hides the X settings and checks.
- Without homing, `home` is refused. Without the probe, the Probe mode is
  hidden (it works without the X motor, on Z only) and the probe settings and checks are hidden on the web client.
- A G-code program that has an X word needs the X motor. A program or
  routine with G38 needs the probe. The web client does not send it, and the
  lathe refuses to run it. A routine can read `#<_has_x>` and `#<_has_probe>`
  to skip those parts. The built-in zero routine skips X without the X motor.

## Axes and jog

- The handwheels move the axes too. The travel for one handwheel turn is
  a setting for each axis. Handwheel x0.1 makes the travel finer.
- Slow handwheel turns move the axis smoothly, not in steps.
- Handwheels do not use the jog speed. They are capped at the axis rapid
  speed.
- An optional pendant adds handwheels, an encoder and buttons. See
  [pendant.md](pendant.md).
- Physical jog buttons, a step cycle button and a step encoder can be
  added. See [pins.md](pins.md#jog).
- Turn an axis off to de-energize its motor and crank by hand. The
  readout does not count the cranking.
- At power-on, the Boot state setting sets the motors (see [Estop](#estop)).
  The motor on/off state is not saved.
- `power on|off [z|x]` turns the motors on or off, both without an axis.
- While a job, MDI or homing runs, jog and the handwheels are refused on
  all axes (see [Control lock](#control-lock)).

## Estop

- An estop stops all motion and turns both motors off. It does not restart
  the controller.
- The Boot state setting in the web client sets the state at power-on:
  Estop, Estop off with motors off, or Estop off with motors on. After any
  other restart (watchdog, crash, brownout, `reboot`, firmware update), the
  machine starts in estop. An active estop input at start also keeps the
  estop.
- After you clear the estop, turn the motors on again.
- In estop, start, jog, the handwheels, MDI, routines and motor on are
  refused. The serial and web commands are `estop on`, `estop off`,
  `power on` and `power off`.
- An estop button on an Estop input trips the estop at once. While the
  button is active, you cannot clear the estop.

## Homing

- With a home switch on each axis, homing homes X, then Z. The machine must be idle and
  the motors on. `stop` ends it.
- A home switch signal while an axis moves trips the estop.
- Cycle, require homing, sensors and wiring: see [homing.md](homing.md).

## Work coordinates

- The display and the web client show positions in the active work
  coordinate system. `G10 L20 P0 Z0` sets zero in the
  active system, `P1`–`P6` in G54–G59. The Set zero switches and the probe
  set the active system.
- Select G54–G59 on the display, the web client or with `G55` etc. Also
  before homing. The offsets are saved.
- The active system is saved. At boot it is active again.
- Without home switches, machine zero is the power-on position.
- `G53 G0 Z… X…` moves in machine coordinates, for that line only.

## Diameter mode

- The `diameterMode` setting shows X as a diameter, as LinuxCNC `G7`. Set
  it on the web client or in the display settings.
- Mode values that are X distances are diameters: Depth in Turn (axis Z),
  Thread, Part, Slot and Ellipse, Length in Turn (axis X) and Stop in Gear
  and Async (axis X). Finish and Peck stay radial, as the cut allowance
  and the depth per pass of LinuxCNC `G71`. Thread depth is diametral, as
  `G76` `K`.
- A position typed for X is a diameter.
- Jog steps and handwheels move X by radius, as the LinuxCNC AXIS GUI.
- G-code starts in `G7`. See [gcode.md](gcode.md).

## Running a job

1. Touch the tool off on the work, or probe it, and set zero on Z and X
   there. This point is the engage point.
2. Select the mode and set its values.
3. Prepare. The running view opens. Nothing moves yet.
4. Go to start or Start here. Back goes back to the mode values.

- Turn, Thread, Part, Slot and Ellipse start at zero. Go to start moves
  there first. It is inactive at zero and in the other modes.
- The running view closes when the job ends.
- G-code and Probe have no running view: Start starts the job.
- Multi-pass modes can skip to the next pass.
- During a job, the feed override changes all feeds of the job, but not
  rapids. Thread has no override. Each start resets it to 100%.
- Stop ends the job with a controlled stop.

### Control lock

- While a job runs or is paused (`M0`/`M1`), you can use: Stop, estop, the
  feed override, the direction in Gear and Async, skip, mist, and the
  actions that only show data. Start only continues a pause.
- All other actions are refused with a message: jog and the handwheels
  on all axes, from all sources, jog step, fine and speed, motor power,
  mode values, mode change, settings, zero, homing, G-code and MDI. The
  step and rapid dials are ignored.
- While MDI or homing runs, the same actions are refused. The display
  takes only estop, and STOP on the MDI page.
- The display shows the buttons of refused actions dimmed. They do
  nothing. The web client disables the MDI input, motor power, Home and
  the work coordinate system.

## Modes

- **Gear**: the axis follows the spindle at the set feed per revolution.
  Optional taper (Z only) and stop after a length.
- **Async**: the axis feeds per minute, independent of the spindle.
  Optional stop after a length.
- Gear and Async: the direction button of the running view reverses the
  feed while the job runs. Gear with a taper has no reverse. With a stop
  length, the axis moves only between its start position and the stop
  point: a reverse runs back only to the start. Without a stop length, the
  axis runs until you stop or reverse it.
- Gear has no phase guard on a reverse: the axis links to the spindle
  again at once. A reverse does not keep the thread phase.
- **Turn**: axis Z turns (depth on X), axis X faces (depth on Z). Internal
  reverses the depth direction. Finish is an allowance: the passes cut
  the depth less the finish, then one finish pass cuts to the full depth
  at the finish feed. Set the finish feed when Finish is not 0. Spring adds
  one more pass at full depth, at the finish feed when Finish is set.
- **Thread**: see [Threading](#threading).
- **Part**: X feeds in to the depth. Peck sets the depth of each pass;
  0 cuts the full depth in one pass. Internal reverses the X direction.
- **Slot**: Z feeds per minute with the spindle stopped. X steps deeper
  each pass. Internal reverses the X direction.
- **Ellipse**: a quarter ellipse on the end of the stock. The engage point
  is the corner. Length is along Z, depth is into X.
- **G-code**: see [G-code](#g-code).
- **Probe**: see [probe.md](probe.md).

## Spindle direction

- Turn, Thread, Part and Ellipse have a Fwd/Rev setting. Set it to agree
  with the spindle switch. The feed advances only in that rotation.
- If the spindle turns the other way, the job stops with "wrong spindle
  direction". This also occurs if the spindle rocks back when it brakes
  during a job.
- Use Rev for an inverted tool.
- Gear, Async and Slot ignore the spindle direction.

## Threading

- The thread library fills pitch, depth, taper and flank angle from a
  designation. You can edit all values after this. Edit the thread table
  on the web client.
- Each pass removes the same chip area; the first pass is lighter.
- Flank: each pass shifts sideways, so only one edge of the tool cuts:
  alternating sides, or one side (the leading edge cuts). Off plunges
  straight in.
- Spring: final pass at full depth.
- Thread in Rev keeps the selected hand, but feeds away from the chuck.
  Set the engage point at the chuck end, for example to thread out from a
  shoulder.

### Thread alignment

- Thread mode, G-code threading and Gear follow the spindle angle zero.
  Thus a rerun cuts in the same groove: stop, measure, run again.
- Zeroing the angle puts a new helix through the current tool position at
  angle 0, so Gear starts at once.
- Reboot, homing, unhoming, estop, a disabled motor or a change to an
  axis's screw pitch, motor steps, direction, backlash, max travel or home
  position forgets the helix.
  The next cut puts a new one through its start position at the current
  angle and starts at once.
- Thread mode, Gear and G33 start the axis from rest on a ramp that joins
  the helix at full speed. Nothing moves behind the start point. In Thread
  mode, X goes in only when Z is on the helix.
- Lead-in: the travel from the start point until the tool is on the helix
  at full depth (Thread: the deepest pass). The running view shows it at
  the current spindle speed. Keep it free in front of the work or an
  existing thread. A slower spindle or a higher Z acceleration shortens it.
- If a pass is shorter than the lead-in, X does not go in on that pass.
- At start, Gear holds the axis for up to one spindle turn, until the
  ramp starts.
- G33 has no plunge and no lead-in reading: the tool is at depth during
  the ramp. Start the G33 move ahead of the work.

### Taper sign

- Taper is a half-angle. + means the diameter increases toward the chuck,
  for all feed directions, hands and spindle directions.
- Thread presets give + for external threads. Internal flips the sign.

## G-code

- Load programs on the web client. Start them on the display.
- Dialects: LatheCode, LinuxCNC and NGC routines. The web client finds
  LatheCode by its header and a routine by its `o<name> sub`, and takes
  any other text as LinuxCNC. You can change it.
- Program zero is the tool zero: X0 on the centerline, Z0
  where the program expects it (LatheCode: the right edge of the stock).
- If the tool is not at zero, start asks you to confirm. The first move
  starts from the current tool position.
- Generate LatheCode programs with `AXES RIGHT DOWN`. The web client
  refuses other directions and offers to flip the axes.
- G1 feed is per minute along the path. G33 (LatheCode: G32) is
  synchronized to the spindle; K is the lead. The feed override applies to
  G1 only.
- `G10 L20 P0 Z… X…` makes the current position read the given values in the active work system (`P1`–`P6`: G54–G59).
- Motion pauses while the spindle is stopped and continues when it turns.
- M0/M1 pause until start. M2/M30 or stop end the program.
- LinuxCNC programs can use NGC parameters, expressions, O-words and
  routine calls ([gcode.md](gcode.md)). The web client shows
  no preview for them, and the step count is unknown when it depends on
  a probe result or a routine.

### Routines

- Save a program with the NGC dialect. Its name is its call:
  `probe` is `o<probe> call`. It must define `o<probe> sub` ...
  `o<probe> endsub`.
- The web client lists routines apart from programs. A routine can not be
  run as a program.

### MDI

- On the display MDI page, the web client MDI tab or the serial console,
  type G-code lines (LinuxCNC), e.g. `G91 G0 Z-1`.
  The modes (G90/G91, G20/G21, F) stay between lines. STOP or `stop`
  stops the move and drops the queued lines.
- Parameter and comment lines work too, e.g. `#<depth> = 0.5` and
  `(PRINT, depth #<depth>)`. PRINT output shows in the console.
- On the web client you can paste several lines at once. Each line shows
  its status. Lines are sent as the queue has room.
- After an error, the rest of the lines are skipped.
- Stop, estop and motor power go out at once and skip all unfinished
  lines.
- `G10 L20 P0 Z0` sets Z zero at the tool. `spindle angle` sets the
  spindle angle to 0.

#### On the display

<img src="images/mdi-console.png" width="400" />

- Open MDI from the mode menu.
- The keypad has the G-code letters, digits, operators and space. A line
  must start with a G-code word; parameter and comment lines are for the
  web client and the serial console.
- SEND runs the line. ↑ and ↓ step through the lines sent before.
- The log shows each sent line with its result, or its progress while it
  runs.
- While a line runs, SEND becomes STOP. All other display actions are
  refused, except estop.
- The zero buttons work as on the mode pages.

## Probe

- With a contact plate, the tool must be earthed (usually through the
  machine frame). Before you probe, touch the plate to the tool: the
  display must show contact.
- Set the probe distance and offset. The cycle is a routine you can replace; see
  [probe.md](probe.md).

## Stops

- A job also stops if you disable one of its axes, or if the display link
  is lost.
- Travel limits apply only to a homed axis. The upper limit is the home
  position. The lower limit is `maxTravelMm` below it. The axis does not
  move past them. Without homing, an axis has no travel limit.
