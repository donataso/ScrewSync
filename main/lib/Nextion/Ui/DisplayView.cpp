/*
 * This file is part of the ScrewSync project.
 * Copyright (c) 2026 Donatas Olsevičius
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU Affero General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but
 * WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
 * Affero General Public License for more details.
 *
 * You should have received a copy of the GNU Affero General Public License
 * along with this program. If not, see <http://www.gnu.org/licenses/>.
 */
#include "DisplayInternal.hpp"
#include "GcodeCore.hpp"
#include "GcodeStore.hpp"
#include "HomeInput.hpp"
#include "JogStep.hpp"
#include "Machine.hpp"
#include "RunSettings.hpp"
#include "RunView.hpp"
#include "Wifi.hpp"
#include "display_config.hpp"
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/atomic.h>
#include <zephyr/sys/util.h>
#include <initializer_list>

using namespace Display::Detail;
using namespace Display::Theme;
using namespace Nextion;
using namespace Nextion::Ui;

LOG_MODULE_DECLARE(display);

namespace
{
    constexpr int LOCK_NONE = 0;
    constexpr int LOCK_JOB = 1;
    // MDI or homing: the display takes only estop.
    constexpr int LOCK_ALL = 2;

    uint32_t g_lastPushMs = 0;
    RunView g_runView;
    // Set by Display::prepare, taken by the push.
    atomic_t g_armRequested = ATOMIC_INIT(0);
    atomic_t g_closeRequested = ATOMIC_INIT(0);

    // RAM files are lost when the display restarts.
    atomic_t g_previewLoaded = ATOMIC_INIT(0);
    Display::PreviewMapping g_previewMapping;

    void pushAxis(char letter, const Status::Axis &a, bool locked, bool full)
    {
        bool z = letter == 'z';
        int on = z ? COLOR_Z : COLOR_X;
        int onPressed = z ? COLOR_Z_PRESSED : COLOR_X_PRESSED;
        char key[KEY_MAX];
        char text[24];

        snprintf(key, sizeof(key), "%cOn.val", letter);
        pushNum(key, a.enabled);

        formatLength((double)(!z && diameterMode() ? 2 * a.posDu : a.posDu), text, sizeof(text));
        snprintf(key, sizeof(key), "%cPos.txt", letter);
        pushText(key, "%s", text);
        snprintf(key, sizeof(key), "%cPos", letter);
        pushColor(key, "pco", a.enabled ? COLOR_TEXT : COLOR_DIM);

        bool usable = a.enabled && !locked;
        snprintf(key, sizeof(key), "%cZero", letter);
        pushColor(key, "bco", usable ? COLOR_ZERO : COLOR_AXIS_OFF);
        pushColor(key, "bco2", usable ? COLOR_ZERO_PRESSED : COLOR_AXIS_OFF);
        pushColor(key, "pco", usable ? COLOR_TEXT : COLOR_DIM);

        static const char *const JOG[] = {"Minus", "Plus"};
        static const char *const PROBE_Z[] = {"probeLeft", "probeRight"};
        static const char *const PROBE_X[] = {"probeUp", "probeDown"};
        auto pushAxisButton = [&](const char *name, bool active, bool dim) {
            pushColor(name, "bco", active ? on : COLOR_AXIS_OFF);
            pushColor(name, "bco2", active ? onPressed : COLOR_AXIS_OFF);
            pushColor(name, "pco", dim ? COLOR_DIM : COLOR_TEXT);
        };
        snprintf(key, sizeof(key), "%cEnable", letter);
        pushAxisButton(key, a.enabled, !a.enabled || locked);
        if (!full) {
            return;
        }
        for (const char *suffix : JOG) {
            snprintf(key, sizeof(key), "%c%s", letter, suffix);
            pushAxisButton(key, usable, !usable);
        }
        for (const char *name : z ? PROBE_Z : PROBE_X) {
            pushAxisButton(name, usable, !usable);
        }
    }

    void pushJogStep(int32_t stepDu, bool locked)
    {
        const int32_t *presets = Jog::stepPresets(inchUnits());
        bool custom = RunSettings::jogStepCustom();
        char key[KEY_MAX];
        char label[24];
        for (size_t i = 0; i < Jog::STEP_PRESET_COUNT; i++) {
            bool selected = !custom && presets[i] == stepDu;
            snprintf(key, sizeof(key), "step%u", (unsigned)i);
            pushSelected(key, selected);
            pushColor(key, "pco", locked ? COLOR_DIM : COLOR_TEXT);
            formatLength(presets[i], label, sizeof(label));
            trimZeros(label);
            snprintf(key, sizeof(key), "step%u.txt", (unsigned)i);
            pushText(key, "%s", label);
            snprintf(key, sizeof(key), "stepDu%u.val", (unsigned)i);
            pushNum(key, presets[i]);
        }
        pushSelected("stepCustom", custom);
        pushColor("stepCustom", "pco", locked ? COLOR_DIM : COLOR_TEXT);
        formatLength(stepDu, label, sizeof(label));
        trimZeros(label);
        pushText("stepCustom.txt", "%s", custom ? label : "...");
        int32_t lastCustom = RunSettings::customJogStepDu();
        formatLength(lastCustom, label, sizeof(label));
        trimZeros(label);
        pushText("stepLast.txt", "%s", lastCustom ? label : "");
    }

    void pushArmed(bool startable)
    {
        bool toStart = startable && Mode::startPrompt() == Mode::StartPrompt::OfferZero;
        pushColor("goStart", "bco", toStart ? COLOR_START : COLOR_AXIS_OFF);
        pushColor("goStart", "pco", toStart ? COLOR_TEXT : COLOR_DIM);
        pushColor("startHere", "bco", startable ? COLOR_START : COLOR_AXIS_OFF);
        pushColor("startHere", "pco", startable ? COLOR_TEXT : COLOR_DIM);
    }

    // Returns whether the run state, the run view or the skip layout (narrow stop + skip) toggled.
    bool pushRun(Mode::Id current, bool running, bool homing, bool ready, const Mode::Progress &job, RunState view)
    {
        bool active = (running && !job.waiting) || homing;
        bool runChanged = pushNum("running.val", active);
        pushNum("ready.val", ready);
        pushNum("needZero.val", (int)Mode::startPrompt());
        pushNum("prepares.val", RunView::available(current));
        bool viewChanged = pushNum("runView.val", (int)view);
        bool passCount = running && active && job.passes > 1;
        bool canSkip = passCount && Mode::canSkip(current);
        if (canSkip) {
            pushText("stopPass.txt", "STOP %d/%d", (int)job.pass, (int)job.passes);
        } else if (passCount) {
            pushText("startStop.txt", "STOP %d/%d", (int)job.pass, (int)job.passes);
        } else if (active) {
            pushText("startStop.txt", "STOP");
        } else {
            pushText("startStop.txt", RunView::available(current) ? "PREPARE" : "START");
        }
        bool startable = ready && !keypadOpen();
        int startStopColor = COLOR_AXIS_OFF;
        if (active) {
            startStopColor = COLOR_STOP;
        } else if (startable) {
            startStopColor = COLOR_START;
        }
        pushColor("startStop", "bco", startStopColor);
        pushColor("startStop", "pco", active || startable ? COLOR_TEXT : COLOR_DIM);
        bool armed = view == RunState::Armed;
        if (armed) {
            pushArmed(startable);
        }
        pushText("skip.txt", "%s", armed ? "BACK" : "SKIP");
        bool skipChanged = pushNum("canSkip.val", canSkip);
        return runChanged || viewChanged || skipChanged;
    }

    // Returns whether the override row's visibility toggled.
    bool pushOverride(Mode::Id current, bool running, int32_t pct, RunState view)
    {
        bool inView = RunView::available(current) ? view == RunState::Running : panelPage() == 0;
        bool shown = Mode::hasFeedOverride(current) && inView;
        if (shown) {
            pushText("ovrMinus.txt", "-%d%%", (int)Mode::OVERRIDE_STEP_PCT);
            pushText("ovrPlus.txt", "+%d%%", (int)Mode::OVERRIDE_STEP_PCT);
            pushText("ovr.txt", "%d%%", (int)pct);
            bool changed = pct != 100;
            pushColor("ovr", "bco", changed ? COLOR_ZERO : COLOR_BUTTON);
            pushColor("ovr", "bco2", changed ? COLOR_ZERO_PRESSED : COLOR_BUTTON_PRESSED);
            pushColor("ovr", "pco", running ? COLOR_TEXT : COLOR_DIM);
            pushColor("ovrMinus", "pco", running && pct > Mode::OVERRIDE_MIN_PCT ? COLOR_TEXT : COLOR_DIM);
            pushColor("ovrPlus", "pco", running && pct < Mode::OVERRIDE_MAX_PCT ? COLOR_TEXT : COLOR_DIM);
        }
        return pushNum("ovrOn.val", shown);
    }

    // Shown to 0.1 mm or 0.01 in, so it is pushed only when that changes.
    bool pushLeadIn(RunState view, int32_t rpm)
    {
        double du;
        bool shown = view != RunState::Closed && Mode::leadInDu(du);
        if (shown) {
            if (rpm == 0) {
                pushText("leadIn.txt", "Lead-in: start spindle to get the reading");
            } else {
                double stepDu = inchUnits() ? 254 : 1000;
                char text[24];
                formatLength(round(du / stepDu) * stepDu, text, sizeof(text));
                trimZeros(text);
                pushText("leadIn.txt", "Lead-in: %s %s", text, unitSuffix());
            }
            pushColor("leadIn", "pco", rpm == 0 ? COLOR_ERROR : COLOR_TEXT);
        }
        return pushNum("leadInOn.val", shown);
    }

    int previewPx(int origin, int span, float imagePx)
    {
        int px = origin + (int)lroundf(imagePx) - TOOL_SIZE / 2;
        return CLAMP(px, origin, origin + span - TOOL_SIZE);
    }

    // Returns whether the tool marker's visibility toggled.
    bool pushTool(const Status::Snapshot &s)
    {
        Display::PreviewMapping m = g_previewMapping;
        bool shown = atomic_get(&g_previewLoaded) && m.pxPerMm > 0;
        if (shown) {
            float zMm = (float)((double)s.z.posDu / Gcode::DU_PER_MM);
            float xMm = (float)((double)s.x.posDu / Gcode::DU_PER_MM);
            pushNum("gcodeTool.x", previewPx(PREVIEW_X, PREVIEW_W, m.originX + zMm * m.pxPerMm));
            pushNum("gcodeTool.y", previewPx(PREVIEW_Y, PREVIEW_H, m.originY + xMm * m.pxPerMm));
        }
        return pushNum("gcodeToolOn.val", shown);
    }

    // Program name, progress and pause state; returns whether a visibility flag changed.
    bool pushGcode(Mode::Id current, const Status::Snapshot &s)
    {
        bool changed = pushNum("gcodeOn.val", current == Mode::Id::Gcode);
        if (current != Mode::Id::Gcode) {
            return changed;
        }
        GcodeStore::ActiveInfo info = GcodeStore::active();
        changed |= pushNum("gcodeLoaded.val", info.present);
        if (info.present) {
            changed |= pushTool(s);
            pushText("gcodeName.txt", "%s", info.name);
            if (info.stepsKnown) {
                pushText("gcodeProgress.txt", "%lu/%lu steps", (unsigned long)s.job.step, (unsigned long)info.steps);
            } else {
                pushText("gcodeProgress.txt", "%lu steps", (unsigned long)s.job.step);
            }
        } else {
            const char *ip = Wifi::ip();
            pushText("gcodeEmpty.txt", "Load from web: %s", ip && *ip ? ip : "-");
        }
        changed |= pushNum("gcodePaused.val", s.job.waiting);
        return changed;
    }

    bool pushProbe(Mode::Id current, const Status::Snapshot &s)
    {
        bool changed = pushNum("probeOn.val", current == Mode::Id::Probe);
        if (current != Mode::Id::Probe) {
            return changed;
        }
        const char *phase;
        if (s.running) {
            phase = s.job.phase;
        } else if (*s.error) {
            phase = s.error;
        } else {
            phase = "ready";
        }
        pushText("probePhase.txt", "%s", phase);
        pushColor("probeLight", "bco", s.probeContact ? COLOR_START : COLOR_AXIS_OFF);
        return changed;
    }

    void pushMode(const Status::Snapshot &s)
    {
        Mode::Id current = Mode::current();
        bool layoutChanged = pinsOpen() ? pushPins() : networkOpen() ? pushNetwork()
                                                                     : pushPanel(current, s.params, s.busy);
        if (atomic_clear(&g_armRequested)) {
            g_runView.arm(current);
        }
        if (atomic_clear(&g_closeRequested)) {
            g_runView.cancel();
        }
        RunState view = g_runView.update(current, s.running);
        layoutChanged |= pushRun(current, s.running, s.homing, s.ready, s.job, view);
        layoutChanged |= pushOverride(current, s.running, s.feedOverridePct, view);
        layoutChanged |= pushRunDir(current, s.params, view == RunState::Running && !Mode::gcodeRunning());
        layoutChanged |= pushLeadIn(view, s.rpm);
        layoutChanged |= pushNum("picOn.val", current == Mode::Id::Gcode && atomic_get(&g_previewLoaded));
        layoutChanged |= pushGcode(current, s);
        layoutChanged |= pushProbe(current, s);
        if (layoutChanged) {
            writeCommand("click layoutSync,1");
        }
    }

    void pushJobError(const char *error, bool running)
    {
        static const char *shown = "";
        if (running) {
            shown = "";
        } else if (error != shown) {
            shown = error;
            if (*error) {
                showToast(error);
            }
        }
    }

    void pushEstop()
    {
        bool tripped = Machine::state() == Machine::State::EStop;
        if (!pushNum("estop.val", tripped)) {
            return;
        }
        writeCommand("click estopSync,1");
    }

    constexpr int HOME_NONE = 0;
    constexpr int HOME_ALL = 1;
    constexpr int HOME_BUSY = 2;
    constexpr int HOME_NO_SENSORS = 3;
    constexpr int HOME_LOCKED = 4;
    constexpr int WCS_COUNT = 6;

    int homeState(const Status::Snapshot &s)
    {
        if (s.homing) {
            return HOME_BUSY;
        }
        if (s.busy) {
            return HOME_LOCKED;
        }
        bool zHomed = !HomeInput::present(Stepper::Axis::Z) || s.z.homed;
        bool xHomed = !HomeInput::present(Stepper::Axis::X) || s.x.homed;
        return zHomed && xHomed ? HOME_ALL : HOME_NONE;
    }

    void pushHome(const Status::Snapshot &s)
    {
        bool sensors = HomeInput::sensors();
        bool changed = pushNum("homeState.val", sensors ? homeState(s) : HOME_NO_SENSORS);
        pushText("wcsBtn.txt", "%s", s.wcs);
        pushColor("wcsBtn", "pco", s.busy ? COLOR_DIM : COLOR_TEXT);
        for (int i = 0; i < WCS_COUNT; i++) {
            char key[KEY_MAX];
            snprintf(key, sizeof(key), "wcs%d", i);
            pushSelected(key, s.wcs[2] == '4' + i);
        }
        if (changed) {
            writeCommand("click layoutSync,1");
        }
    }

    bool hasHeader(uint8_t shown)
    {
        for (uint8_t p : HEADER_PAGES) {
            if (p == shown) {
                return true;
            }
        }
        return false;
    }

    void pushHeader(const Status::Snapshot &s, bool mdiPage)
    {
        pushText("rpm.txt", "%d", (int)s.rpm);
        pushText("angle.txt", "%.1f\xC2\xB0", (double)s.angleDeg);
        int lock = s.busy ? LOCK_ALL : LOCK_NONE;
        if (pushNum("locked.val", s.running ? LOCK_JOB : lock)) {
            writeCommand("click lockSync,1");
        }
        Mode::Id current = Mode::current();
        char label[24];
        snprintf(label, sizeof(label), "%s", mdiPage ? "MDI" : ModeCells::label(current));
        for (char *c = label; *c; c++) {
            *c = (char)toupper((unsigned char)*c);
        }
        if (pushText("modeName.txt", "%s", label)) {
            writeCommand("click modeSync,1");
        }
        pushMenu(current, s.busy, !mdiPage);
    }

    void pushMdiPage(const Status::Snapshot &s)
    {
        pushAxis('z', s.z, s.busy, false);
        pushAxis('x', s.x, s.busy, false);
        pushMdi(s);
        pushJobError(s.error, s.running);
        pushEstop();
    }

    void pushMain(const Status::Snapshot &s)
    {
        pushNum("unitsInch.val", inchUnits());
        pushNum("diaMode.val", diameterMode());
        pushSelected("unitMm", !inchUnits());
        pushSelected("unitIn", inchUnits());
        for (const char *name : {"unitMm", "unitIn", "xRadius", "xDiameter"}) {
            pushColor(name, "pco", s.busy ? COLOR_DIM : COLOR_TEXT);
        }
        pushAxis('z', s.z, s.busy, true);
        pushAxis('x', s.x, s.busy, true);
        pushJogStep(s.jogStepDu, s.busy);
        pushMode(s);
        pushPinsView();
        pushNetworkView();
        pushJobError(s.error, s.running);
        pushEstop();
        pushSelected("xRadius", !diameterMode());
        pushSelected("xDiameter", diameterMode());
        pushText("versionValue.txt", "%s", FW_VERSION);
    }
}

namespace Display::Detail
{
    void pushStatus()
    {
        uint32_t now = k_uptime_get_32();
        if (now - g_lastPushMs < DISPLAY_UPDATE_INTERVAL_MS) {
            return;
        }
        g_lastPushMs = now;
        if (page() == PAGE_THREADS) {
            pushPicker();
            return;
        }
        if (!hasHeader(page())) {
            return;
        }

        Status::Snapshot s = Status::get();
        pushHeader(s, page() == PAGE_MDI);
        if (page() == PAGE_MAIN) {
            pushMain(s);
        } else if (page() == PAGE_MDI) {
            pushMdiPage(s);
        }
        pushHome(s);
    }

    void armRunView(bool armed)
    {
        if (armed) {
            g_runView.arm(Mode::current());
        } else {
            g_runView.cancel();
        }
        pushSoon();
    }

    bool runViewOpen()
    {
        return (g_runView.armed || atomic_get(&g_armRequested)) && !atomic_get(&g_closeRequested);
    }

    bool requestRunViewClose()
    {
        if (!runViewOpen()) {
            return false;
        }
        atomic_set(&g_closeRequested, 1);
        pushSoon();
        return true;
    }

    void pushSoon()
    {
        g_lastPushMs = 0;
    }

    void clearPreview()
    {
        atomic_set(&g_previewLoaded, 0);
    }
}

namespace Display
{
    bool sendPreview(const uint8_t *jpeg, size_t len, const PreviewMapping &mapping)
    {
        if (!Nextion::pause()) {
            return false;
        }
        bool ok = Nextion::twfile(PREVIEW_PATH, jpeg, len);
        if (ok) {
            // Re-setting the path redraws a picture already showing.
            writeRaw("gcodePic.path=\"\"");
            char cmd[48];
            snprintf(cmd, sizeof(cmd), "gcodePic.path=\"%s\"", PREVIEW_PATH);
            writeRaw(cmd);
        }
        g_previewMapping = mapping;
        atomic_set(&g_previewLoaded, ok);
        Nextion::release();
        LOG_INF("preview %s, %u bytes", ok ? "sent" : "failed", (unsigned)len);
        return ok;
    }
}

namespace Display
{
    const char *prepare()
    {
        if (!connected()) {
            return "no display";
        }
        if (Mode::running()) {
            return "running";
        }
        if (!RunView::available(Mode::current())) {
            return "mode has no prepare";
        }
        atomic_set(&g_armRequested, 1);
        pushSoon();
        return nullptr;
    }

    bool prepareDue()
    {
        return RunView::available(Mode::current()) && !g_runView.armed && !atomic_get(&g_armRequested);
    }
}
