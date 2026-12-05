import { describe, expect, it } from "vitest"
import { tokenize } from "./core"

describe("tokenize", () => {
  it("strips ';' and '(...)' comments", () => {
    expect(tokenize("G1 X10 ; trailing comment")).toEqual({ error: null, words: [{ letter: "G", value: 1 }, { letter: "X", value: 10 }] })
    const inline = tokenize("G1 (inline) X10")
    expect(inline.error).toBeNull()
    expect(inline.words).toHaveLength(2)
    expect(inline.words[1]).toEqual({ letter: "X", value: 10 })
  })

  it("treats a comment-only or empty line as no words", () => {
    expect(tokenize("(only a comment)")).toEqual({ error: null, words: [] })
    expect(tokenize("")).toEqual({ error: null, words: [] })
  })

  it("ignores a lone '%' line", () => {
    expect(tokenize("%")).toEqual({ error: null, words: [] })
    expect(tokenize("  %  ")).toEqual({ error: null, words: [] })
  })

  it("errors on a '%' followed by other content", () => {
    expect(tokenize("%G1").error).toBe("malformed word")
  })

  it("drops N<num> words", () => {
    const r = tokenize("N10 G1 X5")
    expect(r.error).toBeNull()
    expect(r.words).toEqual([{ letter: "G", value: 1 }, { letter: "X", value: 5 }])
  })

  it("treats \\r as whitespace", () => {
    const r = tokenize("G1\rX5\r")
    expect(r.error).toBeNull()
    expect(r.words).toEqual([{ letter: "G", value: 1 }, { letter: "X", value: 5 }])
  })

  it("is case-insensitive on letters", () => {
    const r = tokenize("g1 x5")
    expect(r.error).toBeNull()
    expect(r.words).toEqual([{ letter: "G", value: 1 }, { letter: "X", value: 5 }])
  })

  it("rejects malformed words", () => {
    expect(tokenize("G1 X").error).toBe("malformed word")
    expect(tokenize("1G5").error).toBe("malformed word")
  })

  it("limits the line length as LinuxCNC does", () => {
    const line = (n: number) => "G1 X" + "1".repeat(n - 4)
    expect(tokenize(line(252)).error).toBeNull()
    expect(tokenize(line(253)).error).toBe("line too long")
    expect(tokenize(line(253), false).error).toBeNull()
    expect(tokenize(line(254), false).error).toBe("line too long")
  })

  it("skips a line that starts with '/'", () => {
    for (const text of ["/G1 X5", "  / G1 X5", "//G1 X5", "/G1 X[", "/N-5 G1 X5 N6"]) {
      expect(tokenize(text), text).toEqual({ error: null, words: [] })
    }
    expect(tokenize("/G1 (open").error).toBe("unclosed comment")
    expect(tokenize("G1 /X5").error).toBe("malformed word")
    expect(tokenize("N10 /G1 X5").error).toBe("malformed word")
    expect(tokenize("(c) /G1 X5").error).toBe("malformed word")
  })

  it("runs a line that starts with '/' as if the '/' were not there when block delete is off", () => {
    expect(tokenize("/G1 X5", true, false)).toEqual({ error: null, words: [{ letter: "G", value: 1 }, { letter: "X", value: 5 }] })
    expect(tokenize("  / N10 G1 X5", true, false).words).toHaveLength(2)
    expect(tokenize("/", true, false)).toEqual({ error: null, words: [] })
    expect(tokenize("//G1 X5", true, false).error).toBe("malformed word")
    expect(tokenize("/G1 X[", true, false).error).toBe("malformed word")
    expect(tokenize("/G1 (open", true, false).error).toBe("unclosed comment")
    expect(tokenize("/%", true, false).error).toBe("malformed word")
    for (const blockDelete of [true, false]) {
      expect(tokenize("G1 /X5", true, blockDelete).error).toBe("malformed word")
      expect(tokenize("N10 /G1 X5", true, blockDelete).error).toBe("malformed word")
      expect(tokenize("(c) /G1 X5", true, blockDelete).error).toBe("malformed word")
    }
  })

  it("keeps the comment rules of the firmware", () => {
    expect(tokenize("G1 (a (b) c)").error).toBe("nested comment")
    expect(tokenize("G1 (a").error).toBe("unclosed comment")
    expect(tokenize("G1 X1 (a;b) Z2").words).toHaveLength(3)
    expect(tokenize("G1 X1 ; (a (b").error).toBeNull()
    expect(tokenize("G1 X(c)1").error).toBe("malformed word")
    expect(tokenize("G1 X1 (c) 2").error).toBe("malformed word")
    expect(tokenize("N10 (c) G1 (c) X1 (c)").words).toHaveLength(2)
    expect(tokenize("G1 X1\nG1 X2").error).toBe("newline inside line")
    expect(tokenize("G1 X1\n").error).toBeNull()
  })

  it("takes an N word only at the start, as an unsigned integer", () => {
    expect(tokenize("N10.5 G1").words).toEqual([{ letter: "G", value: 1 }])
    expect(tokenize("N1 0 G1").words).toEqual([{ letter: "G", value: 1 }])
    for (const text of ["N-5 G1", "N+5 G1", "N.5 G1", "N5. G1", "N#1 G1", "N[1] G1", "N G1", "(c) N5 G1"]) {
      expect(tokenize(text).error, text).toMatch(/^(bad line number|malformed word|N word not first)$/)
    }
    expect(tokenize("N-5 G1").error).toBe("bad line number")
    expect(tokenize("G1 N5").error).toBe("N word not first")
    expect(tokenize("N5 N6 G1").error).toBe("N word not first")
  })

  it("ignores spaces inside words", () => {
    expect(tokenize("G 1 X 1 2").words).toEqual([{ letter: "G", value: 1 }, { letter: "X", value: 12 }])
  })

  it("rejects too many words", () => {
    const words = Array.from({ length: 20 }, (_, i) => `X${i}`).join(" ")
    expect(tokenize(words).error).toBe("too many words")
  })

  it("parses plain decimals with sign", () => {
    const r = tokenize("X-1.5 Y+2.25")
    expect(r.error).toBeNull()
    expect(r.words[0]).toEqual({ letter: "X", value: -1.5 })
    expect(r.words[1]).toEqual({ letter: "Y", value: 2.25 })
  })
})
