// Dialect-neutral G-code pieces, mirroring main/lib/Gcode/GcodeCore.{hpp,cpp}:
// tokenizer, interpreted Step, Dialect interface.

import type { Interpreter } from "./interpreter"

export const DU_PER_MM = 10000
export const DU_PER_INCH = 254000

export const MAX_WORDS = 16
export const MAX_LINE_LEN = 255 // a line and its NUL, as LinuxCNC LINELEN

export interface Word {
  letter: string
  value: number
}

// set-position: G10 L20, the axes in mask read zDu/xDu in system wcs. reset-wcs: M2/M30,
// G54 with its stored offsets, zDu/xDu the position in it.
export type StepKind =
  | "rapid"
  | "feed"
  | "thread"
  | "pause"
  | "optional-pause"
  | "end"
  | "set-position"
  | "select-wcs"
  | "reset-wcs"

export const WCS_COUNT = 6

export const AXIS_Z = 1
export const AXIS_X = 2

// One interpreted motion/control action. For the motion kinds zDu/xDu are
// absolute targets.
export interface Step {
  kind: StepKind
  zDu: number
  xDu: number
  feed: number // du/min for Feed, lead du per spindle rev for Thread
  line: number
  axes?: number
  wcs?: number
}

export interface StepSink {
  emit(step: Step): void
}

// Turns one dialect's lines into the standard (LinuxCNC) words the
// Interpreter runs.
export interface Dialect {
  id(): string
  // Resets interp and the dialect's own state for a new program.
  begin(interp: Interpreter, startZDu: number, startXDu: number, unitScaleDu?: number, diameter?: boolean): void
  translate(words: Word[]): string | null
  // The end of the file does the M2 actions.
  endsAtEof?(): boolean
}

function isSpace(c: string): boolean {
  return c === " " || c === "\t" || c === "\r" || c === "\n"
}

// Plain decimals only; anything after the digits starts the next word.
// Returns null if there are no digits at the given position.
function parseNumber(s: string, pos: number): { value: number; end: number } | null {
  let p = pos
  while (p < s.length && isSpace(s[p])) {
p++
}

  let negative = false
  if (s[p] === "+" || s[p] === "-") {
    negative = s[p] === "-"
    p++
  }

  let anyDigits = false
  let intPart = 0
  while (p < s.length && s[p] >= "0" && s[p] <= "9") {
    intPart = intPart * 10 + (s.charCodeAt(p) - 48)
    anyDigits = true
    p++
  }

  let fracPart = 0
  let fracScale = 1
  if (s[p] === ".") {
    p++
    while (p < s.length && s[p] >= "0" && s[p] <= "9") {
      fracScale *= 10
      fracPart = fracPart * 10 + (s.charCodeAt(p) - 48)
      anyDigits = true
      p++
    }
  }

  if (!anyDigits) {
return null
}

  let value = intPart + fracPart / fracScale
  if (negative) {
value = -value
}
  return { value, end: p }
}

const LINE_NUMBER_RE = /^n\d+(\.\d+)?/

function failed(error: string): { error: string; words: Word[] } {
  return { error, words: [] }
}

// Splits one source line into words, as the firmware lexer does: a line that
// starts with '/' is skipped, spaces have no meaning, a '(...)' comment sits
// between words and may not nest or stay open, ';' ends the line, an N word is
// only at the start. A lone "%" line has no words. terminated: the line has
// its "\n" in the file. blockDelete off: a line with '/' runs as if the '/' were
// not there. null on success, else an error string.
export function tokenize(text: string, terminated = true, blockDelete = true): { error: string | null; words: Word[] } {
  if (text.length + (terminated ? 1 : 0) >= MAX_LINE_LEN - 1) {
    return failed("line too long")
  }
  let buf = ""
  let slash = false
  let inComment = false
  for (let i = 0; i < text.length; i++) {
    const c = text[i]
    if (inComment) {
      if (c === "(") {
        return failed("nested comment")
      }
      inComment = c !== ")"
      continue
    }
    if (c === ";") {
      break
    }
    if (c === "\n" && i + 1 < text.length) {
      return failed("newline inside line")
    }
    if (isSpace(c)) {
      continue
    }
    if (c === "/" && buf === "" && !slash) {
      slash = true
      continue
    }
    inComment = c === "("
    buf += c.toLowerCase()
  }
  if (inComment) {
    return failed("unclosed comment")
  }
  if ((slash && blockDelete) || (buf === "%" && !slash)) {
    return { error: null, words: [] }
  }

  let i = 0
  if (buf[0] === "n") {
    const number = LINE_NUMBER_RE.exec(buf)
    if (!number) {
      return failed("bad line number")
    }
    i = number[0].length
  }

  const words: Word[] = []
  while (i < buf.length) {
    const c = buf[i]
    if (c === "(") {
      i++
      continue
    }
    if (c < "a" || c > "z") {
      return failed("malformed word")
    }
    if (c === "n") {
      return failed("N word not first")
    }
    i++
    const num = parseNumber(buf, i)
    if (!num) {
      return failed("malformed word")
    }
    i = num.end
    if (words.length >= MAX_WORDS) {
      return failed("too many words")
    }
    words.push({ letter: c.toUpperCase(), value: num.value })
  }
  return { error: null, words }
}

// The end of the file: the M2 actions of a dialect that has no M2 of its own.
export function finishProgram(dialect: Dialect, interp: Interpreter, sink: StepSink): string | null {
  if (!dialect.endsAtEof?.() || interp.hasEnded()) {
    return null
  }
  return interp.programEnd(0, sink)
}

export function interpretLine(
  dialect: Dialect,
  interp: Interpreter,
  text: string,
  lineNo: number,
  sink: StepSink,
  terminated = true,
  blockDelete = true,
): string | null {
  const { error, words } = tokenize(text, terminated, blockDelete)
  if (error) {
return error
}
  if (words.length === 0) {
return null
}
  const err = dialect.translate(words)
  if (err) {
    return err
  }
  return interp.line(words, lineNo, sink)
}
