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
#include "Jog.hpp"
#include "JogRatio.hpp"
#include "Handwheel.hpp"
#include "Mode.hpp"
#include "Settings.hpp"
#include "RunSettings.hpp"
#include "Watchdog.hpp"
#include "display_config.hpp"
#include <math.h>
#include <zephyr/kernel.h>

namespace
{
    constexpr int32_t POLL_PERIOD_MS = 2;
    // Tolerates one late repeat before the run-ahead target runs out.
    constexpr uint32_t HOLD_HORIZON_US = 2 * JOG_REPEAT_INTERVAL_MS * 1000;

    struct AxisJog
    {
        Settings::Axis *cfg;
        int64_t (*handwheelCount)();

        struct k_mutex mutex;
        int64_t lastHandwheelCount;
        bool lastHandwheelCountValid; // false right after boot
        double stepRemainder;         // poll thread only
        bool holding;
        Jog::Smoother smoother; // poll thread only
    };

    atomic_t g_fine = ATOMIC_INIT(0);

    AxisJog g_jogZ = {&Settings::g_active.z, Handwheel::z, {}, 0, false, 0.0, false};
    AxisJog g_jogX = {&Settings::g_active.x, Handwheel::x, {}, 0, false, 0.0, false};

    AxisJog &stateOf(Stepper::Axis axis)
    {
        return axis == Stepper::Axis::Z ? g_jogZ : g_jogX;
    }

    bool swapHolding(AxisJog &s, bool holding)
    {
        k_mutex_lock(&s.mutex, K_FOREVER);
        bool was = s.holding;
        s.holding = holding;
        k_mutex_unlock(&s.mutex);
        return was;
    }

    // Edge-triggered on the handwheel, not absolute-position-triggered: if
    // the handwheel hasn't moved since the last tick, this calls nothing at
    // all -- moveTo() is the one choke point Jog/modes/manual `move` all
    // share, and unconditionally re-asserting a remembered target every
    // tick fights whichever of those actually owns the axis right now.
    // Also means an axis with no handwheel wired up is
    // naturally a no-op forever, not something that needs a separate
    // disable switch.
    void tick(AxisJog &s, Stepper::Axis axis)
    {
        int64_t handwheelCount = s.handwheelCount();

        k_mutex_lock(&s.mutex, K_FOREVER);
        int64_t lastCount = s.lastHandwheelCount;
        bool hadLast = s.lastHandwheelCountValid;
        s.lastHandwheelCount = handwheelCount;
        s.lastHandwheelCountValid = true;
        k_mutex_unlock(&s.mutex);

        if (!hadLast) {
            s.stepRemainder = 0;
            return;
        }
        uint32_t nowMs = k_uptime_get_32();
        if ((handwheelCount != lastCount || s.smoother.pending() != 0) && Mode::busy()) {
            s.smoother = Jog::Smoother();
            s.stepRemainder = 0;
            return;
        }
        if (handwheelCount != lastCount) {
            if (Mode::owns(axis)) {
                Mode::stopMotion();
            }
            double travelDu = s.cfg->handwheelTravelDu * (atomic_get(&g_fine) ? Jog::FINE_SCALE : 1.0);
            s.smoother.add(Jog::jogSteps(handwheelCount - lastCount, s.cfg->motorSteps, s.cfg->handwheelPpr,
                                         travelDu, s.cfg->screwPitchDu, s.stepRemainder),
                           nowMs);
        }
        int64_t steps = s.smoother.take(nowMs);
        if (steps != 0) {
            Stepper::followBy(axis, steps, (uint32_t)s.cfg->handwheelLagMs * 1000);
        }
    }

    void pollLoop(void *, void *, void *)
    {
        int wdt = Watchdog::add("jog");
        while (true) {
            Watchdog::feed(wdt);
            tick(g_jogZ, Stepper::Axis::Z);
            tick(g_jogX, Stepper::Axis::X);
            k_sleep(K_MSEC(POLL_PERIOD_MS));
        }
    }

    K_THREAD_STACK_DEFINE(g_pollStack, 1024);
    struct k_thread g_pollThreadData;
}

namespace Jog
{
    void begin()
    {
        k_mutex_init(&g_jogZ.mutex);
        k_mutex_init(&g_jogX.mutex);
        k_thread_create(&g_pollThreadData, g_pollStack, K_THREAD_STACK_SIZEOF(g_pollStack),
                        pollLoop, nullptr, nullptr, nullptr,
                        K_PRIO_PREEMPT(4), 0, K_NO_WAIT);
    }

    const char *tap(Stepper::Axis axis, int direction)
    {
        const char *unavailable = Stepper::unavailable(axis);
        if (unavailable) {
            return unavailable;
        }
        if (Stepper::isDisabled(axis)) {
            return "axis disabled";
        }
        if (Mode::busy()) {
            return "stop first";
        }
        direction = direction > 0 ? 1 : -1;
        int32_t stepDu = RunSettings::jogStepDu();
        if (Mode::owns(axis)) {
            Mode::stopMotion();
        }
        const Settings::Axis &cfg = *stateOf(axis).cfg;
        int64_t steps = llround((double)stepDu * cfg.motorSteps / cfg.screwPitchDu);
        if (steps < 1) {
            steps = 1;
        }
        swapHolding(stateOf(axis), false);
        Stepper::moveBy(axis, direction * steps);
        return nullptr;
    }

    const char *hold(Stepper::Axis axis, int direction)
    {
        const char *unavailable = Stepper::unavailable(axis);
        if (unavailable) {
            return unavailable;
        }
        if (Stepper::isDisabled(axis)) {
            return "axis disabled";
        }
        if (Mode::busy()) {
            return "stop first";
        }
        direction = direction > 0 ? 1 : -1;
        if (Mode::owns(axis)) {
            Mode::stopMotion();
        }
        swapHolding(stateOf(axis), true);
        Stepper::runAhead(axis, direction, HOLD_HORIZON_US);
        return nullptr;
    }

    void release(Stepper::Axis axis)
    {
        if (swapHolding(stateOf(axis), false) && !Mode::owns(axis)) {
            Stepper::stop(axis);
        }
    }

    bool fine()
    {
        return atomic_get(&g_fine) != 0;
    }

    void setFine(bool on)
    {
        atomic_set(&g_fine, on ? 1 : 0);
    }
}
