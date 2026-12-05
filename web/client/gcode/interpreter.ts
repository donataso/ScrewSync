// Standard (LinuxCNC) interpreter: G0/G1/G33, G7/G8, G10 L20 P0-P6, G20/G21,
// G90/G91, G94/G17/G18, G54-G59, G53, M0/M1/M2/M30, G80, F, K, T. M7 and M9
// are accepted and give no step: the preview has no mist state. Ignored:
// M3-M5, M8, S, G17, G40, G49, G64, G97. Z/X axes only. Positions are
// radius; in G7 every X word is a diameter. Positions are in the active work system. G53 is not modal: it moves in
// machine coordinates on its own line (G0/G1, G90). G10 L20 P0 is the active
// system, P1-P6 are G54-G59. G38.x is refused: only the firmware probes.
// Mirrors main/lib/Gcode/GcodeInterpreter.{hpp,cpp}.

import { AXIS_X, AXIS_Z, DU_PER_INCH, DU_PER_MM, WCS_COUNT, type StepKind, type StepSink, type Word } from "./core"

const INT32_MAX = 2147483647
const INT32_MIN = -2147483648

// Converts a word's raw value (in current units) to du, rejecting anything
// that would overflow int32.
function scaledValueToDu(value: number, unitScaleDu: number): number | null {
  const scaled = value * unitScaleDu
  if (!Number.isFinite(scaled) || scaled > INT32_MAX || scaled < INT32_MIN) {
return null
}
  // Half away from zero, like the firmware's llround.
  return Math.sign(scaled) * Math.round(Math.abs(scaled))
}

function axisTargetDu(
  value: number,
  currentDu: number,
  absolute: boolean,
  unitScaleDu: number,
  offsetDu = 0,
): number | null {
  const rawDu = scaledValueToDu(value, unitScaleDu)
  if (rawDu === null) {
return null
}
  const target = (absolute ? rawDu : currentDu + rawDu) - offsetDu
  if (target < INT32_MIN || target > INT32_MAX) {
return null
}
  return target
}

function fitsInt32(value: number): number | null {
  return value < INT32_MIN || value > INT32_MAX ? null : value
}

// G/M numbers in tenths (G38.2 = 382); anything finer is refused.
function exactTenths(value: number): number | null {
  if (!(value >= 0 && value <= 1000)) {
    return null
  }
  const tenths = value * 10
  const rounded = Math.round(tenths)
  if (Math.abs(tenths - rounded) > 1e-6) {
    return null
  }
  return rounded
}

// How LinuxCNC reads an integer: 0.0001 tolerance.
function integerValue(value: number): number | null {
  const whole = Math.floor(value)
  if (value - whole > 0.9999) {
    return Math.ceil(value)
  }
  return value - whole > 0.0001 ? null : whole
}

export enum Motion {
  None,
  Rapid,
  Feed,
  Thread,
}

const NONE = -1
const G0 = 0
const G1 = 10
const G7 = 70
const G10 = 100
const G20 = 200
const G33 = 330
const G53 = 530
const G54 = 540
const G64 = 640
const G80 = 800
const G90 = 900
const G91 = 910

const GROUP_NONMODAL = 0
const GROUP_MOTION = 1
const GROUP_PLANE = 2
const GROUP_DISTANCE = 3
const GROUP_UNITS = 6
const GROUP_WCS = 12
const GROUP_CONTROL = 13
const GROUP_DIAMETER_MODE = 15
const G_GROUPS = 16

const M_GROUP_STOP = 4
const M_GROUPS = 9

// The modal group of a G code, as in the LinuxCNC table; NONE if the firmware has no such code.
function gGroup(code: number): number {
  switch (code) {
    case G0:
    case G1:
    case G33:
    case G80:
      return GROUP_MOTION
    case G10:
    case G53:
      return GROUP_NONMODAL
    case 170:
    case 180:
      return GROUP_PLANE
    case G90:
    case G91:
      return GROUP_DISTANCE
    case 940:
      return 5
    case G20:
    case 210:
      return GROUP_UNITS
    case 400:
      return 7
    case 490:
      return 8
    case G64:
      return GROUP_CONTROL
    case 970:
      return 14
    case G7:
    case 80:
      return GROUP_DIAMETER_MODE
    default:
      return code >= G54 && code <= 590 && code % 10 === 0 ? GROUP_WCS : NONE
  }
}

function mGroup(code: number): number {
  switch (code) {
    case 0:
    case 1:
    case 2:
    case 30:
      return M_GROUP_STOP
    case 3:
    case 4:
    case 5:
      return 7
    case 7:
    case 8:
    case 9:
      return 8
    default:
      return NONE
  }
}

export class Interpreter {
  private motion: Motion = Motion.None
  private absolute = true
  private unitScaleDu: number = DU_PER_MM
  private diameter = false
  private feedDuPerMin = 0
  private feedSet = false
  private zDu = 0
  private xDu = 0
  private active = 0
  private offsetDu: number[][] = Array.from({ length: WCS_COUNT }, () => [0, 0])
  private lastLine = 0
  private ended = false

  begin(startZDu: number, startXDu: number, motion: Motion = Motion.None, unitScaleDu: number = DU_PER_MM, diameter = false): void {
    this.motion = motion
    this.absolute = true
    this.unitScaleDu = unitScaleDu
    this.diameter = diameter
    this.feedDuPerMin = 0
    this.feedSet = false
    this.zDu = startZDu
    this.xDu = startXDu
    this.active = 0
    this.offsetDu = Array.from({ length: WCS_COUNT }, () => [0, 0])
    this.lastLine = 0
    this.ended = false
  }

  hasEnded(): boolean {
    return this.ended
  }

  // The M2/M30 actions and the end step. lineNo 0: the last line that ran.
  programEnd(lineNo: number, sink: StepSink): string | null {
    const line = lineNo || this.lastLine
    const stored = this.offsetDu[0]
    const applied = this.offsetDu[this.active]
    if (this.active !== 0 || applied[0] !== stored[0] || applied[1] !== stored[1]) {
      const z = fitsInt32(this.zDu + applied[0] - stored[0])
      const x = fitsInt32(this.xDu + applied[1] - stored[1])
      if (z === null || x === null) {
        return "value out of range"
      }
      this.active = 0
      this.zDu = z
      this.xDu = x
      sink.emit({ kind: "reset-wcs", zDu: z, xDu: x, feed: 0, line, wcs: 0 })
    }
    this.motion = Motion.Feed
    this.absolute = true
    this.feedDuPerMin = 0
    this.feedSet = false
    this.ended = true
    sink.emit({ kind: "end", zDu: this.zDu, xDu: this.xDu, feed: 0, line })
    return null
  }

  line(words: Word[], lineNo: number, sink: StepSink): string | null {
    if (this.ended) {
      return null
    }
    this.lastLine = lineNo
    const g: number[] = new Array(G_GROUPS).fill(NONE)
    const m: number[] = new Array(M_GROUPS).fill(NONE)
    const has: Record<string, boolean> = {}
    const val: Record<string, number> = {}

    for (const w of words) {
      switch (w.letter) {
        case "G": {
          const code = exactTenths(w.value)
          if (code === null) {
            return "unsupported command"
          }
          if (code >= 382 && code <= 385) {
            return "only in MDI"
          }
          const group = gGroup(code)
          if (group === NONE) {
            return "unsupported command"
          }
          if (code === G80 && g[group] !== NONE) {
            break
          }
          if (g[group] !== NONE && g[group] !== G80) {
            return "two G codes of one group"
          }
          g[group] = code
          break
        }
        case "M": {
          const code = exactTenths(w.value)
          if (code === null || code % 10 !== 0) {
            return "unsupported command"
          }
          const group = mGroup(code / 10)
          if (group === NONE) {
            return "unsupported command"
          }
          if (m[group] !== NONE) {
            return "two M codes of one group"
          }
          m[group] = code / 10
          break
        }
        case "T": {
          if (has.T) {
            return "duplicate word"
          }
          has.T = true
          const tool = integerValue(w.value)
          if (tool === null || tool < 0) {
            return "bad tool number"
          }
          break
        }
        case "F":
        case "K":
        case "Z":
        case "X":
        case "L":
        case "P":
        case "Q":
        case "S":
          if (has[w.letter]) {
            return "duplicate word"
          }
          has[w.letter] = true
          val[w.letter] = w.value
          break
        default:
          return "unsupported axis"
      }
    }

    const hasF = has.F === true
    const hasK = has.K === true
    const hasZ = has.Z === true
    const hasX = has.X === true
    const fVal = val.F ?? 0
    const kVal = val.K ?? 0
    const zVal = val.Z ?? 0
    const diameter = g[GROUP_DIAMETER_MODE] === NONE ? this.diameter : g[GROUP_DIAMETER_MODE] === G7
    const xVal = diameter ? (val.X ?? 0) / 2 : (val.X ?? 0)
    const motionG = g[GROUP_MOTION]
    const hasG10 = g[GROUP_NONMODAL] === G10
    const hasG53 = g[GROUP_NONMODAL] === G53
    const hasAxis = hasZ || hasX

    let motionToBe = NONE
    if (motionG !== NONE) {
      if (motionG === G80) {
        if (hasAxis && !hasG10) {
          return "axis words with G80"
        }
      } else {
        if (hasG10) {
          return "axis words conflict"
        }
        if (!hasAxis && motionG !== G0 && motionG !== G1) {
          return "G33 requires axis move"
        }
      }
      motionToBe = motionG
    } else if (hasAxis && !hasG10) {
      if (this.motion === Motion.None) {
        return "no motion mode"
      }
      motionToBe = this.motion === Motion.Rapid ? G0 : this.motion === Motion.Feed ? G1 : G33
    }

    if (hasG53) {
      if (motionToBe !== G0 && motionToBe !== G1) {
        return "G53 requires G0 or G1"
      }
      if (g[GROUP_DISTANCE] === G91 || (g[GROUP_DISTANCE] !== G90 && !this.absolute)) {
        return "G53 requires G90"
      }
      if (!hasAxis) {
        return "G53 requires axis move"
      }
    }
    if (hasG10 && (val.L !== 20 || has.P !== true || !Number.isInteger(val.P) || val.P < 0 || val.P > WCS_COUNT)) {
      return "only G10 L20 P0-P6"
    }

    if (hasK && motionToBe !== G33) {
      return "K requires G33"
    }
    if (has.L && !hasG10) {
      return "L requires G10"
    }
    if (has.P && !hasG10 && g[GROUP_CONTROL] !== G64) {
      return "P requires G10 or G64"
    }
    if (has.Q && !hasG10 && g[GROUP_CONTROL] !== G64) {
      return "Q requires G10 or G64"
    }
    if (motionToBe === G33) {
      if (!hasK) {
        return "G33 requires K"
      }
      if (hasF) {
        return "F with G33"
      }
    }
    if (has.S && val.S < 0) {
      return "value out of range"
    }

    if (hasF) {
      const fDu = fVal > 0 ? scaledValueToDu(fVal, this.unitScaleDu) : null
      if (fDu === null || fDu <= 0) {
        return "value out of range"
      }
      this.feedDuPerMin = fDu
      this.feedSet = true
    }

    if (g[GROUP_UNITS] !== NONE) {
      this.unitScaleDu = g[GROUP_UNITS] === G20 ? DU_PER_INCH : DU_PER_MM
    }
    this.diameter = diameter
    if (g[GROUP_DISTANCE] !== NONE) {
      this.absolute = g[GROUP_DISTANCE] === G90
    }
    if (motionG !== NONE) {
      this.motion = motionG === G0 ? Motion.Rapid : motionG === G1 ? Motion.Feed : motionG === G33 ? Motion.Thread : Motion.None
    }

    let leadDu = 0
    if (hasK) {
      const k = kVal > 0 ? scaledValueToDu(kVal, this.unitScaleDu) : null
      if (k === null || k <= 0) {
        return "value out of range"
      }
      leadDu = k
    }

    const axes = (hasZ ? AXIS_Z : 0) | (hasX ? AXIS_X : 0)
    const selectWcs = g[GROUP_WCS] === NONE ? -1 : (g[GROUP_WCS] - G54) / 10

    if (selectWcs >= 0) {
      const from = this.offsetDu[this.active]
      const to = this.offsetDu[selectWcs]
      const z = fitsInt32(this.zDu + from[0] - to[0])
      const x = fitsInt32(this.xDu + from[1] - to[1])
      if (z === null || x === null) {
        return "value out of range"
      }
      this.active = selectWcs
      this.zDu = z
      this.xDu = x
      sink.emit({ kind: "select-wcs", zDu: z, xDu: x, feed: 0, line: lineNo, wcs: selectWcs })
    }

    if (hasG10) {
      const p = val.P
      const system = p === 0 ? this.active : p - 1
      if (!axes) {
        return "G10 requires axis"
      }
      let newZDu = this.zDu
      let newXDu = this.xDu
      if (hasZ) {
        const z = scaledValueToDu(zVal, this.unitScaleDu)
        if (z === null) {
          return "value out of range"
        }
        newZDu = z
      }
      if (hasX) {
        const x = scaledValueToDu(xVal, this.unitScaleDu)
        if (x === null) {
          return "value out of range"
        }
        newXDu = x
      }
      const activeOffset = this.offsetDu[this.active]
      let zOffsetDu = this.offsetDu[system][0]
      let xOffsetDu = this.offsetDu[system][1]
      if (hasZ) {
        const o = fitsInt32(this.zDu + activeOffset[0] - newZDu)
        if (o === null) {
          return "value out of range"
        }
        zOffsetDu = o
      }
      if (hasX) {
        const o = fitsInt32(this.xDu + activeOffset[1] - newXDu)
        if (o === null) {
          return "value out of range"
        }
        xOffsetDu = o
      }
      this.offsetDu[system] = [zOffsetDu, xOffsetDu]
      if (system === this.active) {
        this.zDu = newZDu
        this.xDu = newXDu
      }
      sink.emit({ kind: "set-position", zDu: newZDu, xDu: newXDu, feed: 0, line: lineNo, axes, wcs: system })
    } else if (axes) {
      let newZDu = this.zDu
      let newXDu = this.xDu
      const shift = hasG53 ? this.offsetDu[this.active] : [0, 0]
      if (hasZ) {
        const z = axisTargetDu(zVal, this.zDu, this.absolute, this.unitScaleDu, shift[0])
        if (z === null) {
          return "value out of range"
        }
        newZDu = z
      }
      if (hasX) {
        const x = axisTargetDu(xVal, this.xDu, this.absolute, this.unitScaleDu, shift[1])
        if (x === null) {
          return "value out of range"
        }
        newXDu = x
      }

      if (newZDu !== this.zDu || newXDu !== this.xDu) {
        let kind: StepKind
        let feed: number
        if (this.motion === Motion.Rapid) {
          kind = "rapid"
          feed = 0
        } else if (this.motion === Motion.Feed) {
          if (!this.feedSet) {
            return "no feed rate"
          }
          kind = "feed"
          feed = this.feedDuPerMin
        } else {
          kind = "thread"
          feed = leadDu
        }
        this.zDu = newZDu
        this.xDu = newXDu
        sink.emit({ kind, zDu: newZDu, xDu: newXDu, feed, line: lineNo })
      } else if (this.motion === Motion.Thread) {
        return "G33 requires axis move"
      }
    }

    const stop = m[M_GROUP_STOP]
    if (stop === 2 || stop === 30) {
      return this.programEnd(lineNo, sink)
    }
    if (stop !== NONE) {
      sink.emit({ kind: stop === 0 ? "pause" : "optional-pause", zDu: this.zDu, xDu: this.xDu, feed: 0, line: lineNo })
    }

    return null
  }
}
