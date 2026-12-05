import { describe, expect, it } from "vitest"
import { activeErrorText } from "./active"
import type { GcodeActiveInfo } from "./api"

const base: GcodeActiveInfo = {
  name: "p",
  dialect: "linuxcnc",
  size: 10,
  steps: 1,
  id: "a",
  version: 1,
  error: null,
  errorLine: 0,
}

describe("activeErrorText", () => {
  it("is null without an active program or an error", () => {
    expect(activeErrorText(null)).toBeNull()
    expect(activeErrorText(undefined)).toBeNull()
    expect(activeErrorText(base)).toBeNull()
  })

  it("shows the line with the error", () => {
    expect(activeErrorText({ ...base, error: "O-word not closed", errorLine: 7 })).toBe("line 7: O-word not closed")
  })

  it("shows the error alone without a line", () => {
    expect(activeErrorText({ ...base, error: "unknown dialect" })).toBe("unknown dialect")
  })
})
