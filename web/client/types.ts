export interface AxisStatus {
  posDu: number
  moving: boolean
  enabled: boolean
  homed: boolean
}

export interface GearStatus {
  pitchDu: number
  axis: "z" | "x"
  stopAfterDu: number
}

export type MachineState = "idle" | "running" | "flashing" | "estop"

export interface StatusPush {
  z: AxisStatus
  x: AxisStatus
  rpm: number
  angleDeg: number
  state: MachineState
  mode: string
  running: boolean
  units: "mm" | "inch"
  jogStepDu: number
  gear: GearStatus
  probeContact: boolean
  homing: boolean
  wcs: string
  mdiFree: number
  mdiDone: number
  job: JobStatus
  error: string
}

export interface JobStatus {
  phase: string
  pass: number
  passes: number
}

export type CmdOutcome =
  | { status: "ok"; msg: string; data?: unknown }
  | { status: "denied"; msg: string }
  | { status: "unconfirmed" }

export interface ScanResult {
  aps: { ssid: string; rssi: number; locked: boolean }[]
}

export type WifiMode = "off" | "connecting" | "station" | "ap" | "disconnected"

export interface SavedNetwork {
  ssid: string
  pref: boolean
}

export interface WifiPush {
  mode: WifiMode
  ip: string
  rssi: number
  ssid: string
  apName: string
  enabled: boolean
  fallback: boolean
  savedCount: number
  saved: SavedNetwork[]
}

export interface InputsPush {
  pins: Record<string, 0 | 1>
}

export interface PendantLivePush {
  connected: boolean
  /** Layer 2 is held. */
  layer: boolean
  encoders: number[]
  held: boolean[]
}

export interface Capabilities {
  has_x_motor: boolean
  has_endstops: boolean
  has_probe: boolean
  has_pendant: boolean
}
