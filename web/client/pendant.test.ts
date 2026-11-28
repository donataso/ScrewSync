import { describe, expect, it } from "vitest"
import { changedEncoders, connectedMap, targetOptions, type PendantJson } from "./pendant"

const doc = (connected: boolean): PendantJson => ({
  pendant: { connected, typeId: 1, encoders: 3, buttons: 2, leds: 1 },
  types: [
    { typeId: 1, encoders: [{ target: "zHandwheel", invert: true }], buttons: ["", "stop"], leds: [] },
    { typeId: 7, encoders: [], buttons: ["home"], leds: [] },
  ],
  encoderTargets: [],
  buttonTargets: [],
  ledTargets: [],
})

describe("connectedMap", () => {
  it("pads the stored map to the reported channels", () => {
    expect(connectedMap(doc(true))).toEqual({
      typeId: 1,
      encoders: [
        { target: "zHandwheel", invert: true },
        { target: "", invert: false },
        { target: "", invert: false },
      ],
      buttons: ["", "stop"],
      leds: [""],
    })
  })

  it("is null with no pendant", () => {
    expect(connectedMap(doc(false))).toBeNull()
  })
})

describe("targetOptions", () => {
  const targets = [{ id: "stop" }, { id: "home", features: ["homing"] }]

  it("drops targets of disabled features", () => {
    expect(targetOptions(targets, ["homing"], "")).toEqual(["stop"])
    expect(targetOptions(targets, [], "")).toEqual(["stop", "home"])
  })

  it("keeps the current target", () => {
    expect(targetOptions(targets, ["homing"], "home")).toEqual(["stop", "home"])
  })
})

describe("changedEncoders", () => {
  it("lists the moved encoders", () => {
    expect(changedEncoders([1, 2, 3], [1, 5, 2])).toEqual([1, 2])
    expect(changedEncoders(undefined, [1])).toEqual([])
    expect(changedEncoders([1], [1, 2])).toEqual([])
  })
})
