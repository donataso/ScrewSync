import { readdirSync, readFileSync } from "node:fs"
import { dirname, join } from "node:path"
import { fileURLToPath } from "node:url"
import { describe, expect, it } from "vitest"
import { AXIS_X, AXIS_Z, finishProgram, interpretLine, type Step, type StepKind, type StepSink } from "./core"
import { find } from "./dialects"
import { Interpreter } from "./interpreter"

const HERE = dirname(fileURLToPath(import.meta.url))
const VECTORS_ROOT = join(HERE, "..", "..", "tests", "gcode")

interface Expectation {
  line: number
  isError: boolean
  kind?: StepKind
  zDu?: number
  xDu?: number
  feed?: number
  axes?: number
  wcs?: number
}

function isMotionKind(kind: StepKind): boolean {
  return kind === "rapid" || kind === "feed" || kind === "thread"
}

function hasFeedField(kind: StepKind): boolean {
  return kind === "feed" || kind === "thread"
}

function parseSteps(text: string): Expectation[] {
  const out: Expectation[] = []
  for (const raw of text.split("\n")) {
    const line = raw.trim()
    if (!line || line.startsWith("#")) {
continue
}
    const toks = line.split(/\s+/)
    const lineNo = parseInt(toks[0], 10)
    if (toks[1] === "error") {
      out.push({ line: lineNo, isError: true })
      continue
    }
    const kind = toks[1] as StepKind
    const e: Expectation = { line: lineNo, isError: false, kind }
    for (const tok of toks.slice(2)) {
      if (tok.startsWith("z=")) {
e.zDu = parseInt(tok.slice(2), 10)
} else if (tok.startsWith("x=")) {
e.xDu = parseInt(tok.slice(2), 10)
} else if (tok.startsWith("f=")) {
e.feed = parseInt(tok.slice(2), 10)
} else if (tok.startsWith("w=")) {
e.wcs = parseInt(tok.slice(2), 10)
}
    }
    e.axes = (e.zDu !== undefined ? AXIS_Z : 0) | (e.xDu !== undefined ? AXIS_X : 0)
    out.push(e)
  }
  return out
}

class CollectSink implements StepSink {
  steps: Step[] = []
  emit(step: Step): void {
    this.steps.push(step)
  }
}

function runVector(dialectId: string, gcodeText: string): { steps: Step[]; errorMsg: string | null; errorLine: number } {
  const dialect = find(dialectId)
  if (!dialect) {
    throw new Error(`unknown dialect ${dialectId}`)
  }
  const interp = new Interpreter()
  dialect.begin(interp, 0, 0)
  const sink = new CollectSink()

  const lines = gcodeText.split("\n")
  let errorMsg: string | null = null
  let errorLine = 0
  for (let i = 0; i < lines.length && !errorMsg; i++) {
    const lineNo = i + 1
    const err = interpretLine(dialect, interp, lines[i], lineNo, sink, i < lines.length - 1)
    if (err) {
      errorMsg = err
      errorLine = lineNo
    }
  }
  if (!errorMsg) {
    const err = finishProgram(dialect, interp, sink)
    if (err) {
      errorMsg = err
      errorLine = lines.length
    }
  }
  return { steps: sink.steps, errorMsg, errorLine }
}

for (const dialectId of readdirSync(VECTORS_ROOT).sort()) {
const VECTORS_DIR = join(VECTORS_ROOT, dialectId)
const names = readdirSync(VECTORS_DIR)
  .filter((f) => f.endsWith(".gcode"))
  .map((f) => f.slice(0, -".gcode".length))
  .sort()

describe(`${dialectId} vectors`, () => {
  it("found test vectors", () => {
    expect(names.length).toBeGreaterThan(0)
  })

  for (const name of names) {
    it(name, () => {
      const gcodeText = readFileSync(join(VECTORS_DIR, `${name}.gcode`), "utf-8")
      const stepsText = readFileSync(join(VECTORS_DIR, `${name}.steps`), "utf-8")
      const expectations = parseSteps(stepsText)
      const { steps, errorMsg, errorLine } = runVector(dialectId, gcodeText)

      let stepIndex = 0
      for (const e of expectations) {
        if (e.isError) {
          expect(errorMsg, `expected error at line ${e.line}, got none`).not.toBeNull()
          expect(errorLine).toBe(e.line)
          expect(stepIndex).toBe(steps.length)
          return
        }
        expect(stepIndex < steps.length, `missing step at line ${e.line}`).toBe(true)
        const s = steps[stepIndex]
        expect(s.line).toBe(e.line)
        expect(s.kind).toBe(e.kind)
        if (e.kind && isMotionKind(e.kind)) {
          expect(s.zDu).toBe(e.zDu)
          expect(s.xDu).toBe(e.xDu)
        }
        if (e.kind === "select-wcs" || e.kind === "reset-wcs") {
          expect(s.wcs).toBe(e.wcs)
          expect(s.zDu).toBe(e.zDu)
          expect(s.xDu).toBe(e.xDu)
        }
        if (e.kind === "set-position") {
          expect(s.wcs).toBe(e.wcs ?? 0)
          expect(s.axes).toBe(e.axes)
          if (e.zDu !== undefined) {
            expect(s.zDu).toBe(e.zDu)
          }
          if (e.xDu !== undefined) {
            expect(s.xDu).toBe(e.xDu)
          }
        }
        if (e.kind && hasFeedField(e.kind)) {
          expect(s.feed).toBe(e.feed)
        }
        stepIndex++
      }
      expect(errorMsg).toBeNull()
      expect(stepIndex).toBe(steps.length)
    })
  }
})
}
