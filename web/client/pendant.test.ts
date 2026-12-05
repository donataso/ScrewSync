import { describe, expect, it } from "vitest"
import { buttonTargets, changedEncoders, connectedMap, LAYER2_ID, targetOptions, UNUSED_ID, withBaseButton, type PendantJson } from "./pendant"

const doc = (connected: boolean): PendantJson => ({
  pendant: { connected, typeId: 1, encoders: 3, buttons: 2, leds: 1, ota: false },
  types: [
    { typeId: 1, encoders: [{ target: "zHandwheel", target2: "rapidEncoder", invert: true }], buttons: ["", "stop"], buttons2: ["home"], leds: [] },
    { typeId: 7, encoders: [], buttons: ["home"], buttons2: [], leds: [] },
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
        { target: "zHandwheel", target2: "rapidEncoder", invert: true },
        { target: "", target2: "", invert: false },
        { target: "", target2: "", invert: false },
      ],
      buttons: ["", "stop"],
      buttons2: ["home", ""],
      leds: [""],
    })
  })

  it("is null with no pendant", () => {
    expect(connectedMap(doc(false))).toBeNull()
  })
})

describe("withBaseButton", () => {
  const map = { typeId: 1, encoders: [], buttons: ["stop", "home"], buttons2: ["mist", "jogZPlus"], leds: [] }

  it("drops the layer 2 target of a layer button", () => {
    expect(withBaseButton(map, 1, LAYER2_ID)).toMatchObject({ buttons: ["stop", LAYER2_ID], buttons2: ["mist", ""] })
  })

  it("keeps the layer 2 target of a function", () => {
    expect(withBaseButton(map, 0, "home")).toMatchObject({ buttons: ["home", "home"], buttons2: ["mist", "jogZPlus"] })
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

describe("buttonTargets", () => {
  const targets = { ...doc(true), buttonTargets: [{ id: "stop" }, { id: "pendantOta" }] }

  it("lists pendant OTA only for a pendant with OTA", () => {
    expect(buttonTargets(targets).map((t) => t.id)).toEqual(["stop"])
    expect(buttonTargets({ ...targets, pendant: { ...targets.pendant, ota: true } }).map((t) => t.id)).toEqual(["stop", "pendantOta"])
  })
})

describe("layer 2 Not used", () => {
  it("keeps unused layer 2 targets of the stored map", () => {
    const stored = {
      ...doc(true),
      types: [{ typeId: 1, encoders: [{ target: "zHandwheel", target2: UNUSED_ID, invert: false }], buttons: ["stop"], buttons2: [UNUSED_ID], leds: [] }],
    }
    expect(connectedMap(stored)).toMatchObject({
      encoders: [{ target: "zHandwheel", target2: UNUSED_ID }, { target2: "" }, { target2: "" }],
      buttons2: [UNUSED_ID, ""],
    })
  })

  it("is not added to the target list as the current target", () => {
    expect(targetOptions([{ id: "stop" }], [], UNUSED_ID)).toEqual(["stop"])
    expect(targetOptions([{ id: "stop" }], [], LAYER2_ID)).toEqual(["stop"])
  })

  it("is dropped when the button becomes a layer button", () => {
    const map = { typeId: 1, encoders: [], buttons: ["stop"], buttons2: [UNUSED_ID], leds: [] }
    expect(withBaseButton(map, 0, LAYER2_ID).buttons2).toEqual([""])
    expect(withBaseButton(map, 0, "home").buttons2).toEqual([UNUSED_ID])
  })
})
