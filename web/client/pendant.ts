export interface PendantTargetJson {
  id: string
  features?: string[]
}

export interface PendantEncoderJson {
  target: string
  /** "" = the base target. */
  target2: string
  invert: boolean
}

/** One type's map, by channel index. "" = not mapped. */
export interface PendantTypeJson {
  typeId: number
  encoders: PendantEncoderJson[]
  buttons: string[]
  /** Layer 2 targets, "" = the base target. */
  buttons2: string[]
  leds: string[]
}

/** A base button target: holds layer 2 while pushed. */
export const LAYER2_ID = "layer2"

/** GET /pendant. */
export interface PendantJson {
  pendant: { connected: boolean; typeId: number; encoders: number; buttons: number; leds: number }
  types: PendantTypeJson[]
  encoderTargets: PendantTargetJson[]
  buttonTargets: PendantTargetJson[]
  ledTargets: PendantTargetJson[]
}

export const ENCODER_TARGET_LABELS: Record<string, string> = {
  zHandwheel: "Z handwheel",
  xHandwheel: "X handwheel",
  jogStepEncoder: "Jog step",
  feedEncoder: "Feed override",
  rapidEncoder: "Rapid speed",
}

/** The connected type's map, one entry per channel the pendant reports. */
export function connectedMap(doc: PendantJson): PendantTypeJson | null {
  const p = doc.pendant
  if (!p.connected) {
    return null
  }
  const stored = doc.types.find((t) => t.typeId === p.typeId)
  return {
    typeId: p.typeId,
    encoders: Array.from({ length: p.encoders }, (_, i) => ({
      target: stored?.encoders[i]?.target ?? "",
      target2: stored?.encoders[i]?.target2 ?? "",
      invert: stored?.encoders[i]?.invert ?? false,
    })),
    buttons: Array.from({ length: p.buttons }, (_, i) => stored?.buttons[i] ?? ""),
    buttons2: Array.from({ length: p.buttons }, (_, i) => stored?.buttons2?.[i] ?? ""),
    leds: Array.from({ length: p.leds }, (_, i) => stored?.leds[i] ?? ""),
  }
}

/** Sets a button's base target; a layer button has no layer 2 target. */
export function withBaseButton(map: PendantTypeJson, i: number, id: string): PendantTypeJson {
  return {
    ...map,
    buttons: map.buttons.map((x, j) => (j === i ? id : x)),
    buttons2: map.buttons2.map((x, j) => (j === i && id === LAYER2_ID ? "" : x)),
  }
}

/** Target ids without a disabled feature; current stays listed so the select shows it. */
export function targetOptions(targets: PendantTargetJson[], disabled: string[], current: string): string[] {
  const ids = targets.filter((t) => !t.features?.some((f) => disabled.includes(f))).map((t) => t.id)
  return current && !ids.includes(current) ? [...ids, current] : ids
}

/** Indexes whose count differs between two live pushes. */
export function changedEncoders(prev: number[] | undefined, next: number[]): number[] {
  if (!prev || prev.length !== next.length) {
    return []
  }
  return next.flatMap((count, i) => (count !== prev[i] ? [i] : []))
}
