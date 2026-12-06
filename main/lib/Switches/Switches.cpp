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
#include "Switches.hpp"
#include "SwitchDebounce.hpp"
#include "JogButton.hpp"
#include "JogStepDial.hpp"
#include "Command.hpp"
#include "Display.hpp"
#include "Events.hpp"
#include "Handwheel.hpp"
#include "Mode.hpp"
#include "Outputs.hpp"
#include "Pendant.hpp"
#include "PendantButton.hpp"
#include "Pins.hpp"
#include "display_config.hpp"
#include <stdio.h>
#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/atomic.h>

LOG_MODULE_REGISTER(switches, LOG_LEVEL_INF);

using PinMap::Fn;

static_assert((size_t)Fn::ModeProbe - (size_t)Fn::ModeGear + 1 == Mode::COUNT, "one mode switch per mode");

namespace
{
    constexpr int32_t POLL_PERIOD_MS = 5;
    constexpr uint8_t DEBOUNCE_SAMPLES = 4;
    constexpr size_t COMMAND_MAX = 32;
    // The same timing as the display's jog buttons.
    constexpr uint32_t JOG_HOLD_DELAY_MS = 3 * JOG_REPEAT_INTERVAL_MS;
    constexpr int DIAL_JOG_STEP = 0;
    constexpr int DIAL_FEED = 1;

    struct JogFn
    {
        Fn fn;
        const char *axisDir;
    };

    const JogFn JOG_FNS[] = {
        {Fn::JogZPlus, "z +"},
        {Fn::JogZMinus, "z -"},
        {Fn::JogXPlus, "x +"},
        {Fn::JogXMinus, "x -"},
    };

    struct Target
    {
        const char *action;
        // Jog button: "<axis> <dir>", else nullptr.
        const char *jog;
        bool mist;
        JogButton button;
        bool prepareStart;
        bool stop;
    };

    struct Switch
    {
        gpio_dt_spec pin;
        SwitchDebounce debounce;
        Target target;
    };

    struct PendantSwitch
    {
        PendantButton input;
        Fn fn = Fn::Count;
        Fn nextFn = Fn::Count;
        Target target;
    };

    Switch g_switches[PinMap::MAX_ASSIGNMENTS];
    size_t g_count = 0;
    PendantSwitch g_pendant[Switches::MAX_PENDANT_SWITCHES];
    struct k_spinlock g_pendantLock;
    char g_reply[Command::MAX_REPLY_LEN];
    bool g_dial = false;
    bool g_feedDial = false;
    atomic_t g_enabledDials = ATOMIC_INIT(0);
    int64_t g_feedCount = 0;

    K_THREAD_STACK_DEFINE(g_pollStack, 4096);
    struct k_thread g_pollThreadData;

    // False if the command was refused.
    bool apply(const char *line)
    {
        Command::apply(line, g_reply, sizeof(g_reply));
        if (strncmp(g_reply, "ok", 2) == 0) {
            return true;
        }
        LOG_WRN("switch %s: %s", line, g_reply);
        Events::publishRefusal(g_reply);
        return false;
    }

    void run(const char *action)
    {
        while (*action) {
            size_t len = strcspn(action, ";");
            char line[COMMAND_MAX];
            if (len < sizeof(line)) {
                memcpy(line, action, len);
                line[len] = '\0';
                apply(line);
            }
            action += len + (action[len] == ';');
        }
    }

    void toggleMist()
    {
        const char *refusal = Outputs::toggleMist();
        if (refusal) {
            LOG_WRN("switch mist: %s", refusal);
            Events::publishRefusal(refusal);
        }
    }

    void jog(Target &t, bool down, uint32_t nowMs)
    {
        char line[COMMAND_MAX];
        switch (t.button.update(down, nowMs, JOG_HOLD_DELAY_MS, JOG_REPEAT_INTERVAL_MS)) {
        case JogButton::Event::Tap:
            snprintf(line, sizeof(line), "jog %s", t.jog);
            apply(line);
            break;
        case JogButton::Event::Hold:
            snprintf(line, sizeof(line), "jog %s hold", t.jog);
            if (!apply(line)) {
                t.button.blocked = true;
            }
            break;
        case JogButton::Event::Release:
            snprintf(line, sizeof(line), "jog %s release", t.jog);
            apply(line);
            break;
        case JogButton::Event::None:
            break;
        }
    }

    // The screen's start button, without its stop.
    void prepareOrStart()
    {
        if (Mode::running() || Display::sendMdi()) {
            return;
        }
        apply(!Display::connected() || Display::prepareDue() ? "prepare" : "start");
    }

    // The screen's stop, tap to dismiss and Back.
    void stopOrBack()
    {
        apply(!Mode::running() && Display::backDue() ? "back" : "stop");
    }

    void press(Target &t)
    {
        if (t.prepareStart) {
            prepareOrStart();
        } else if (t.stop) {
            stopOrBack();
        } else if (t.mist) {
            toggleMist();
        } else if (t.action) {
            run(t.action);
        }
    }

    // Stops a held jog without a tap; the button stays blocked while held.
    void cancel(Target &t, bool held)
    {
        if (t.jog && t.button.holding && !t.button.blocked) {
            char line[COMMAND_MAX];
            snprintf(line, sizeof(line), "jog %s release", t.jog);
            apply(line);
        }
        t.button = {false, false, held, 0, 0};
    }

    // Turns while no job takes a feed override are dropped.
    void feedDial()
    {
        int64_t count = Handwheel::feedOverride();
        int64_t delta = count - g_feedCount;
        g_feedCount = count;
        if (delta != 0) {
            Mode::setFeedOverride(Mode::feedOverride() + (int32_t)delta * Mode::OVERRIDE_DIAL_STEP_PCT);
        }
    }

    const char *jogOf(Fn fn)
    {
        for (const JogFn &j : JOG_FNS) {
            if (j.fn == fn) {
                return j.axisDir;
            }
        }
        return nullptr;
    }

    Target targetOf(Fn fn)
    {
        if (fn == PendantMap::OTA) {
            return {"pendant ota", nullptr, false, {}, false, false};
        }
        if ((size_t)fn >= PinMap::FN_COUNT) {
            return {};
        }
        return {PinMap::def(fn).action, jogOf(fn), fn == Fn::Mist, {}, fn == Fn::PrepareStart, fn == Fn::Stop};
    }

    void localTick(Switch &s, uint32_t nowMs)
    {
        bool pressed = s.debounce.pressed(gpio_pin_get_dt(&s.pin) > 0, DEBOUNCE_SAMPLES);
        if (s.target.jog) {
            jog(s.target, s.debounce.stable, nowMs);
        } else if (pressed) {
            press(s.target);
        }
    }

    PendantButton::Step nextStep(PendantSwitch &p, Fn &fn)
    {
        k_spinlock_key_t key = k_spin_lock(&g_pendantLock);
        fn = p.nextFn;
        PendantButton::Step step = fn == p.fn ? p.input.next() : PendantButton::Step::None;
        k_spin_unlock(&g_pendantLock, key);
        return step;
    }

    bool releaseDue(PendantSwitch &p)
    {
        k_spinlock_key_t key = k_spin_lock(&g_pendantLock);
        PendantButton peek = p.input;
        bool due = p.nextFn == p.fn && peek.next() == PendantButton::Step::Release;
        k_spin_unlock(&g_pendantLock, key);
        return due;
    }

    void runStep(PendantSwitch &p, PendantButton::Step step, uint32_t nowMs)
    {
        Target &t = p.target;
        switch (step) {
        case PendantButton::Step::Press:
            if (t.jog) {
                jog(t, true, nowMs);
            } else {
                press(t);
            }
            break;
        case PendantButton::Step::Release:
            if (t.jog) {
                jog(t, false, nowMs);
            }
            break;
        case PendantButton::Step::Adopt:
        case PendantButton::Step::None:
            cancel(t, p.input.level);
            break;
        }
    }

    void runReleases(PendantSwitch &p, uint32_t nowMs)
    {
        Fn fn;
        while (releaseDue(p)) {
            runStep(p, nextStep(p, fn), nowMs);
        }
    }

    void pendantTick(PendantSwitch &p, uint32_t nowMs)
    {
        Fn fn;
        PendantButton::Step step;
        while ((step = nextStep(p, fn)) != PendantButton::Step::None) {
            runStep(p, step, nowMs);
        }
        if (fn != p.fn) {
            cancel(p.target, p.input.level);
            p.fn = fn;
            p.target = targetOf(fn);
            p.target.button.blocked = p.input.level;
            return;
        }
        if (p.target.jog) {
            jog(p.target, p.input.level, nowMs);
        }
    }

    void pollLoop(void *, void *, void *)
    {
        while (true) {
            uint32_t nowMs = k_uptime_get_32();
            for (size_t i = 0; i < g_count; i++) {
                localTick(g_switches[i], nowMs);
            }
            for (PendantSwitch &p : g_pendant) {
                runReleases(p, nowMs);
            }
            for (PendantSwitch &p : g_pendant) {
                pendantTick(p, nowMs);
            }
            g_dial = g_dial || atomic_test_bit(&g_enabledDials, DIAL_JOG_STEP);
            if (g_dial) {
                JogStepDial::tick(nowMs);
            }
            g_feedDial = g_feedDial || atomic_test_bit(&g_enabledDials, DIAL_FEED);
            if (g_feedDial) {
                feedDial();
            }
            k_sleep(K_MSEC(POLL_PERIOD_MS));
        }
    }
}

namespace Switches
{
    void begin()
    {
        for (size_t f = 0; f < PinMap::FN_COUNT; f++) {
            Target target = targetOf((Fn)f);
            if (!target.action && !target.jog && !target.mist && !target.prepareStart) {
                continue;
            }
            for (size_t n = 0; n < Pins::count((Fn)f) && g_count < PinMap::MAX_ASSIGNMENTS; n++) {
                Switch &s = g_switches[g_count];
                if (!Pins::spec((Fn)f, n, 0, s.pin) || !gpio_is_ready_dt(&s.pin)) {
                    LOG_ERR("%s: GPIO not ready", PinMap::def((Fn)f).id);
                    continue;
                }
                gpio_pin_configure_dt(&s.pin, GPIO_INPUT);
                s.target = target;
                // A switch held at boot does not fire.
                bool held = gpio_pin_get_dt(&s.pin) > 0;
                s.debounce = {held, 0};
                s.target.button = {false, false, held, 0, 0};
                g_count++;
            }
        }
        g_dial = Pins::count(Fn::JogStepEncoder) > 0;
        g_feedDial = Pins::count(Fn::FeedEncoder) > 0;
        g_feedCount = Handwheel::feedOverride();
        if (!g_count && !g_dial && !g_feedDial && !Pendant::wired()) {
            return;
        }
        k_thread_create(&g_pollThreadData, g_pollStack, K_THREAD_STACK_SIZEOF(g_pollStack), pollLoop, nullptr,
                        nullptr, nullptr, K_PRIO_PREEMPT(7), 0, K_NO_WAIT);
    }

    void mapPendantSwitches(const Fn *fns, size_t count)
    {
        k_spinlock_key_t key = k_spin_lock(&g_pendantLock);
        for (size_t i = 0; i < MAX_PENDANT_SWITCHES; i++) {
            PendantSwitch &p = g_pendant[i];
            Fn fn = i < count ? fns[i] : Fn::Count;
            if (fn != p.nextFn) {
                p.nextFn = fn;
                p.input.pendingEdges = 0;
            }
        }
        k_spin_unlock(&g_pendantLock, key);
    }

    void postPendantSwitch(size_t i, uint8_t edges, bool held)
    {
        if (i >= MAX_PENDANT_SWITCHES) {
            return;
        }
        k_spinlock_key_t key = k_spin_lock(&g_pendantLock);
        g_pendant[i].input.post(edges, held);
        k_spin_unlock(&g_pendantLock, key);
    }

    void postPendantSwitches(const PendantPost *posts, size_t count)
    {
        k_spinlock_key_t key = k_spin_lock(&g_pendantLock);
        for (size_t n = 0; n < count; n++) {
            if (posts[n].i < MAX_PENDANT_SWITCHES) {
                g_pendant[posts[n].i].input.post(posts[n].edges, posts[n].held);
            }
        }
        k_spin_unlock(&g_pendantLock, key);
    }

    void baselinePendantSwitch(size_t i, bool held)
    {
        postPendantSwitch(i, 0, held);
    }

    void releasePendantSwitches()
    {
        for (size_t i = 0; i < MAX_PENDANT_SWITCHES; i++) {
            postPendantSwitch(i, 0, false);
        }
    }

    void enableDials(bool jogStep, bool feedOverride)
    {
        if (jogStep) {
            atomic_set_bit(&g_enabledDials, DIAL_JOG_STEP);
        }
        if (feedOverride) {
            atomic_set_bit(&g_enabledDials, DIAL_FEED);
        }
    }
}
