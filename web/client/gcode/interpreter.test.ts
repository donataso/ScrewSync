import { describe, expect, it } from "vitest"
import { DU_PER_INCH, DU_PER_MM, finishProgram, interpretLine, type Step, type StepSink } from "./core"
import { find } from "./dialects"
import { Interpreter } from "./interpreter"

function run(dialectId: string, lines: string[], unitScaleDu?: number): { steps: Step[]; error: string | null } {
  const dialect = find(dialectId)!
  const interp = new Interpreter()
  dialect.begin(interp, 0, 0, unitScaleDu)
  const steps: Step[] = []
  const sink: StepSink = { emit: (s) => steps.push(s) }
  for (let i = 0; i < lines.length; i++) {
    const error = interpretLine(dialect, interp, lines[i], i + 1, sink)
    if (error) {
      return { steps, error }
    }
  }
  return { steps, error: finishProgram(dialect, interp, sink) }
}

describe("interpreter codes", () => {
  it("refuses two codes of one modal group", () => {
    for (const line of ["G0 G1 X1", "G90 G91", "G20 G21", "G54 G55", "G17 G18", "M3 M5", "M7 M9", "M8 M9", "M0 M2", "G10 G53"]) {
      expect(run("linuxcnc", [line]).error, line).not.toBeNull()
    }
    expect(run("linuxcnc", ["G90 G21 G17 G94 G54 G40 G49 G64 G97 M3 M7 M0"]).error).toBeNull()
  })

  it("accepts M7 and M9 and gives no step", () => {
    const r = run("linuxcnc", ["M7", "G0 X1", "M9 G0 X2", "M7 M2"])
    expect(r.error).toBeNull()
    expect(r.steps.map((s) => s.kind)).toEqual(["rapid", "rapid", "end"])
  })

  it("lets another motion code win over G80", () => {
    const r = run("linuxcnc", ["G80 G1 X1 F10", "G1 G80 X2"])
    expect(r.error).toBeNull()
    expect(r.steps.map((s) => s.xDu)).toEqual([DU_PER_MM, 2 * DU_PER_MM])
  })

  it("refuses axis words without a motion code", () => {
    expect(run("linuxcnc", ["X1"]).error).not.toBeNull()
    expect(run("linuxcnc", ["G1 F10 X1", "G80", "X2"]).error).not.toBeNull()
    expect(run("linuxcnc", ["G80 X1"]).error).not.toBeNull()
  })

  it("refuses words that no code uses", () => {
    for (const line of ["S-1", "G1 F10 X1 P1", "G1 F10 X1 Q1", "G17 P1", "M3 P1", "G33 Z-1 K1 F10", "T1 T2", "T-1", "T1.5", "G96 S100", "G38.2 Z-1 F10"]) {
      expect(run("linuxcnc", [line]).error, line).not.toBeNull()
    }
    expect(run("linuxcnc", ["G64 P-1 Q-1", "S100", "T0", "T1.00005"]).error).toBeNull()
  })

  it("does the M2 actions and nothing after", () => {
    const r = run("linuxcnc", ["G55", "G0 Z1", "M2", "G0 Z5"])
    expect(r.error).toBeNull()
    expect(r.steps.map((s) => s.kind)).toEqual(["select-wcs", "rapid", "reset-wcs", "end"])
  })

  it("does the M2 actions at the end of a LatheCode file, once", () => {
    expect(run("lathecode", ["G55", "G1 X1 F10"]).steps.map((s) => s.kind)).toEqual(["select-wcs", "feed", "reset-wcs", "end"])
    expect(run("lathecode", ["G1 X1 F10", "M30"]).steps.map((s) => s.kind)).toEqual(["feed", "end"])
    expect(run("ngc", ["G0 X1"]).steps.map((s) => s.kind)).toEqual(["rapid"])
  })

  it("starts in the given unit", () => {
    expect(run("linuxcnc", ["G1 F1 X1"], DU_PER_INCH).steps[0].xDu).toBe(DU_PER_INCH)
    expect(run("lathecode", ["X1 F1"], DU_PER_INCH).steps[0].xDu).toBe(DU_PER_INCH)
    expect(run("linuxcnc", ["G21 G1 F1 X1"], DU_PER_INCH).steps[0].xDu).toBe(DU_PER_MM)
  })

  it("reads F in the unit before the line and K in the unit after it", () => {
    const f = run("linuxcnc", ["G21", "G1 F10 X1", "G20 F10 X2"])
    expect(f.steps[1].feed).toBe(10 * DU_PER_MM)
    expect(f.steps[1].xDu).toBe(2 * DU_PER_INCH)
    expect(run("linuxcnc", ["G21", "G33 Z-1 K1", "G20 G33 Z-2 K1"]).steps[1].feed).toBe(DU_PER_INCH)
  })
})
