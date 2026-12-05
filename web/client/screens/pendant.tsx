"use client"

import { useEffect, useRef, useState } from "react"
import { fetchPendant, fetchPinFunctions, savePendant, sendCommand } from "../api"
import { SaveBar, useFooterBar } from "../footer-bar"
import { disabledFeatures, parseMachineConfig } from "../machine-config"
import {
  buttonTargets,
  changedEncoders,
  connectedMap,
  ENCODER_TARGET_LABELS,
  LAYER2_ID,
  UNUSED_ID,
  PENDANT_BUTTON_TARGETS,
  targetOptions,
  withBaseButton,
  type PendantEncoderJson,
  type PendantJson,
  type PendantTypeJson,
} from "../pendant"
import { CONFIGURE_LOCK_MESSAGE, useCanConfigure } from "../state-provider"
import type { PendantLivePush } from "../types"
import { Button, LockNotice, Panel, Select, Toggle } from "../ui/primitives"
import { useToast } from "../ui/toast"
import { wsPendant, wsSubscribe } from "../ws"

const MOVED_MARK_MS = 500
const TARGET_WIDTH = "w-48"

interface FnInfo {
  label: string
  group: string
}

interface Loaded {
  doc: PendantJson
  fns: Record<string, FnInfo>
  disabled: string[]
}

interface Live {
  held: boolean[]
  layer: boolean
  moved: Set<number>
}

function usePendantLive(onConnectedChange: () => void): Live {
  const [held, setHeld] = useState<boolean[]>([])
  const [layer, setLayer] = useState(false)
  const [moved, setMoved] = useState<Set<number>>(new Set())
  const last = useRef<PendantLivePush | null>(null)
  const timers = useRef(new Map<number, ReturnType<typeof setTimeout>>())
  const onChange = useRef(onConnectedChange)
  onChange.current = onConnectedChange

  useEffect(() => {
    const timersNow = timers.current
    const mark = (i: number) => {
      clearTimeout(timersNow.get(i))
      setMoved((m) => new Set(m).add(i))
      timersNow.set(
        i,
        setTimeout(() => {
          timersNow.delete(i)
          setMoved((m) => {
            const next = new Set(m)
            next.delete(i)
            return next
          })
        }, MOVED_MARK_MS),
      )
    }
    wsPendant(true)
    const unsubscribe = wsSubscribe({
      onPendant: (live) => {
        const prev = last.current
        last.current = live
        setHeld(live.held)
        setLayer(live.layer)
        changedEncoders(prev?.encoders, live.encoders).forEach(mark)
        if (prev && prev.connected !== live.connected) {
          onChange.current()
        }
      },
      onConnected: (connected) => {
        if (connected) {
          wsPendant(true)
        }
      },
    })
    return () => {
      unsubscribe()
      wsPendant(false)
      timersNow.forEach(clearTimeout)
      timersNow.clear()
    }
  }, [])
  return { held, layer, moved }
}

export function PendantScreen() {
  const [loaded, setLoaded] = useState<Loaded | null>(null)
  const [error, setError] = useState<string | null>(null)
  const [version, setVersion] = useState(0)

  async function load() {
    const [doc, fns, config] = await Promise.all([fetchPendant(), fetchPinFunctions(), sendCommand("settings get")])
    const disabled = config.status === "ok" ? disabledFeatures(parseMachineConfig(config.data)) : []
    const fnInfo = Object.fromEntries(fns.functions.map((f) => [f.id, { label: f.label, group: f.group }]))
    setLoaded({ doc, fns: { ...fnInfo, ...PENDANT_BUTTON_TARGETS }, disabled })
    setVersion((v) => v + 1)
  }

  useEffect(() => {
    load().catch((e: Error) => setError(e.message))
  }, [])

  const live = usePendantLive(() => load().catch((e: Error) => setError(e.message)))

  if (!loaded) {
    return (
      <div className="flex flex-col gap-4">
        <h1 className="text-lg font-semibold">Pendant</h1>
        <Panel>
          <p className="text-sm text-muted-foreground">{error ? `Could not load the pendant map: ${error}` : "Loading..."}</p>
        </Panel>
      </div>
    )
  }
  return <PendantEditor key={version} loaded={loaded} live={live} reload={load} />
}

function PendantEditor({ loaded, live, reload }: { loaded: Loaded; live: Live; reload: () => Promise<void> }) {
  const { held, moved } = live
  const initial = connectedMap(loaded.doc)
  const [saved, setSaved] = useState<PendantTypeJson | null>(initial)
  const [map, setMap] = useState<PendantTypeJson | null>(initial)
  const [busy, setBusy] = useState(false)
  const canConfigure = useCanConfigure()
  const toast = useToast()
  const dirty = JSON.stringify(map) !== JSON.stringify(saved)
  const editable = canConfigure && !busy

  useFooterBar(
    map && (
      <SaveBar
        dirty={dirty}
        saveDisabled={busy || !canConfigure}
        discardDisabled={busy}
        resetDisabled={busy || !canConfigure}
        onSave={save}
        onDiscard={() => setMap(saved)}
        onReset={clear}
      />
    ),
  )

  async function save() {
    if (!map) {
      return
    }
    setBusy(true)
    try {
      const r = await savePendant(map)
      if (!r.ok) {
        toast.push(`Not saved: ${r.message}`, "bad")
        return
      }
      setSaved(map)
      toast.push("Saved.", "good")
      await reload().catch((e: Error) => toast.push(`Could not load the pendant map: ${e.message}`, "bad"))
    } finally {
      setBusy(false)
    }
  }

  async function blink(led: number) {
    const r = await sendCommand(`pendant blink ${led + 1}`)
    if (r.status !== "ok") {
      toast.push(`Not blinked: ${r.status === "denied" ? r.msg : "no reply"}`, "bad")
    }
  }

  async function enterOta() {
    if (
      !window.confirm(
        "Put the pendant into firmware update mode?\n\n" +
          "It stops working on the machine and opens the WiFi network ScrewSync-Pendant (no password). " +
          "Join it and open http://192.168.4.1 to upload the signed pendant image.\n\n" +
          "Push any pendant button to leave without updating.",
      )
    ) {
      return
    }
    const r = await sendCommand("pendant ota")
    if (r.status !== "ok") {
      toast.push(`Not started: ${r.status === "denied" ? r.msg : "no reply"}`, "bad")
    }
  }

  function clear() {
    if (map) {
      setMap({
        ...map,
        encoders: map.encoders.map(() => ({ target: "", target2: "", invert: false })),
        buttons: map.buttons.map(() => ""),
        buttons2: map.buttons2.map(() => ""),
        leds: map.leds.map(() => ""),
      })
    }
  }

  const fnLabel = (id: string) => loaded.fns[id]?.label ?? id
  const setEncoder = (i: number, change: Partial<PendantEncoderJson>) =>
    map && setMap({ ...map, encoders: map.encoders.map((x, j) => (j === i ? { ...x, ...change } : x)) })
  const encoderSelect = (value: string, emptyLabel: string, layer2: boolean, onChange: (id: string) => void) => (
    <Select className={TARGET_WIDTH} value={value} disabled={!editable} onChange={(ev) => onChange(ev.target.value)}>
      <option value="">{emptyLabel}</option>
      {layer2 && <option value={UNUSED_ID}>Not used</option>}
      {targetOptions(loaded.doc.encoderTargets, loaded.disabled, value === UNUSED_ID ? "" : value).map((id) => (
        <option key={id} value={id}>
          {ENCODER_TARGET_LABELS[id] ?? fnLabel(id)}
        </option>
      ))}
    </Select>
  )
  const others = loaded.doc.types.filter((t) => t.typeId !== map?.typeId)

  return (
    <div className="flex flex-col gap-4">
      <h1 className="text-lg font-semibold">Pendant</h1>
      {!canConfigure && <LockNotice>{CONFIGURE_LOCK_MESSAGE}</LockNotice>}
      {!map ? (
        <Panel>
          <p className="text-sm text-muted-foreground">No pendant connected.</p>
        </Panel>
      ) : (
        <>
          <p className="text-sm text-muted-foreground">Type {map.typeId}. Turn a wheel or push a button to find its row.</p>
          {map.encoders.length > 0 && (
            <Panel title="Encoders">
              <div className="flex flex-col gap-2">
                <LayerHeader layer={live.layer} />
                {map.encoders.map((e, i) => (
                  <Row key={i} label={`Encoder ${i + 1}`} active={moved.has(i)}>
                    {encoderSelect(e.target, "Not used", false, (id) => setEncoder(i, { target: id }))}
                    {encoderSelect(e.target2, "Same as base", true, (id) => setEncoder(i, { target2: id }))}
                    <label className="flex items-center gap-2 text-sm text-muted-foreground">
                      <Toggle checked={e.invert} disabled={!editable} label="Invert" onChange={(v) => setEncoder(i, { invert: v })} />
                      Invert
                    </label>
                  </Row>
                ))}
              </div>
            </Panel>
          )}
          {map.buttons.length > 0 && (
            <Panel title="Buttons">
              <div className="flex flex-col gap-2">
                <LayerHeader layer={live.layer} />
                {map.buttons.map((id, i) => (
                  <Row key={i} label={`Button ${i + 1}`} active={held[i] ?? false}>
                    <FnSelect
                      className={TARGET_WIDTH}
                      value={id}
                      options={targetOptions(buttonTargets(loaded.doc), loaded.disabled, id === LAYER2_ID ? "" : id)}
                      fns={loaded.fns}
                      layerChoice
                      disabled={!editable}
                      onChange={(v) => setMap(withBaseButton(map, i, v))}
                    />
                    {id !== LAYER2_ID && (
                      <FnSelect
                        className={TARGET_WIDTH}
                        value={map.buttons2[i]}
                        options={targetOptions(
                          buttonTargets(loaded.doc),
                          loaded.disabled,
                          map.buttons2[i] === UNUSED_ID ? "" : map.buttons2[i],
                        )}
                        fns={loaded.fns}
                        emptyLabel="Same as base"
                        unusedChoice
                        disabled={!editable}
                        onChange={(v) => setMap({ ...map, buttons2: map.buttons2.map((x, j) => (j === i ? v : x)) })}
                      />
                    )}
                  </Row>
                ))}
              </div>
            </Panel>
          )}
          {map.leds.length > 0 && (
            <Panel title="LEDs">
              <div className="flex flex-col gap-2">
                {map.leds.map((id, i) => (
                  <Row key={i} label={`LED ${i + 1}`} active={false}>
                    <FnSelect
                      value={id}
                      options={targetOptions(loaded.doc.ledTargets, loaded.disabled, id)}
                      fns={loaded.fns}
                      disabled={!editable}
                      onChange={(v) => setMap({ ...map, leds: map.leds.map((x, j) => (j === i ? v : x)) })}
                    />
                    <Button onClick={() => blink(i)}>Blink</Button>
                  </Row>
                ))}
              </div>
            </Panel>
          )}
          {loaded.doc.pendant.ota && (
            <Panel title="Firmware">
              <Button disabled={!canConfigure} onClick={enterOta}>
                Update pendant firmware
              </Button>
            </Panel>
          )}
        </>
      )}
      {others.length > 0 && (
        <Panel title="Other saved types">
          <ul className="text-sm text-muted-foreground">
            {others.map((t) => (
              <li key={t.typeId}>Type {t.typeId}: not connected</li>
            ))}
          </ul>
        </Panel>
      )}
    </div>
  )
}

function LayerHeader({ layer }: { layer: boolean }) {
  return (
    <div className="flex flex-wrap items-center gap-3 text-xs font-medium text-muted-foreground">
      <span className="h-2.5 w-2.5 shrink-0" aria-hidden />
      <span className="w-24" />
      <span className={TARGET_WIDTH}>Base</span>
      <span className={`${TARGET_WIDTH} ${layer ? "text-primary" : ""}`}>Layer 2{layer ? " (active)" : ""}</span>
    </div>
  )
}

function Row({ label, active, children }: { label: string; active: boolean; children: React.ReactNode }) {
  return (
    <div className="flex flex-wrap items-center gap-3">
      <span className={`h-2.5 w-2.5 shrink-0 rounded-full ${active ? "bg-primary" : "bg-muted"}`} aria-hidden />
      <span className="w-24 text-sm font-medium">{label}</span>
      {children}
    </div>
  )
}

function FnSelect({
  className,
  value,
  options,
  fns,
  emptyLabel = "Not used",
  layerChoice = false,
  unusedChoice = false,
  disabled,
  onChange,
}: {
  className?: string
  value: string
  options: string[]
  fns: Record<string, FnInfo>
  emptyLabel?: string
  layerChoice?: boolean
  unusedChoice?: boolean
  disabled: boolean
  onChange: (id: string) => void
}) {
  const groups = new Map<string, string[]>()
  for (const id of options) {
    const group = fns[id]?.group ?? ""
    groups.set(group, [...(groups.get(group) ?? []), id])
  }
  return (
    <Select className={className} value={value} disabled={disabled} onChange={(e) => onChange(e.target.value)}>
      <option value="">{emptyLabel}</option>
      {layerChoice && <option value={LAYER2_ID}>Layer 2 (hold)</option>}
      {unusedChoice && <option value={UNUSED_ID}>Not used</option>}
      {[...groups].map(([group, ids]) => (
        <optgroup key={group} label={group}>
          {ids.map((id) => (
            <option key={id} value={id}>
              {fns[id]?.label ?? id}
            </option>
          ))}
        </optgroup>
      ))}
    </Select>
  )
}
