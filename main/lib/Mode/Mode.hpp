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
#ifndef Mode_h
#define Mode_h

#include "Stepper.hpp"
#include <stddef.h>
#include <stdint.h>

// Selected operating mode, start/stop, and the per-mode parameters
// (docs/screen.md "Modes"). Parameters persist via RunSettings. One runner
// thread drives the running mode; axes it drives are owned by it.
namespace Mode
{
    enum class Id : uint8_t
    {
        Gear,
        Async,
        Turn,
        Thread,
        Part,
        Slot,
        Ellipse,
        Gcode,
        Probe, // a display panel, no job
    };
    constexpr size_t COUNT = 9;

    struct Gear
    {
        int32_t pitchDu;
        bool reverse; // feeds +Z/+X in forward rotation
        Stepper::Axis axis;
        int32_t stopAfterDu; // from the engage point, 0 = off
        float taper;         // axis Z only: X follows, + = diameter grows toward the chuck
    };

    struct Progress
    {
        const char *phase; // "" when idle
        int32_t pass;
        int32_t passes;
        bool waiting; // paused until the next start
        uint32_t step; // Gcode: motion steps executed so far
                       // phase: Gcode: the last (MSG, ...) while it runs
    };

    // Loads parameters and starts the runner. After RunSettings::load().
    void begin();

    const char *name(Id id);
    const char *unavailable(Id id);
    bool parse(const char *name, Id &out);

    Id current();
    bool running();
    // A mode runs, MDI moves or homing runs.
    bool busy();
    bool owns(Stepper::Axis axis);

    // One G-code line into the MDI queue; nullptr if accepted. ui: a UI
    // line, run without changing the MDI modal state.
    struct MdiAccepted
    {
        int32_t free;
        uint32_t steps;
        uint32_t done;
    };
    const char *mdi(const char *line, bool ui, MdiAccepted &accepted);
    int32_t mdiFree();
    uint32_t mdiDone();

    // Each returns nullptr on success, else the reason it was refused.
    const char *select(Id id);
    // fromZero: rapid Z then X to 0 first, and start the op there.
    const char *start(bool fromZero = false);
    const char *skip();

    // Feed override of the running job, percent of the set feed. Every mode
    // but thread; back to 100 on each start.
    constexpr int32_t OVERRIDE_MIN_PCT = 50;
    constexpr int32_t OVERRIDE_MAX_PCT = 200;
    constexpr int32_t OVERRIDE_STEP_PCT = 10;
    constexpr int32_t OVERRIDE_DIAL_STEP_PCT = 5;
    bool hasFeedOverride(Id id);
    bool canSkip(Id id);
    bool startsAtZero(Id id);
    // Start off zero asks to confirm, without offering to go to zero.
    bool confirmsOffZero(Id id);

    enum class StartPrompt : uint8_t
    {
        None,
        OfferZero,
        ConfirmOffZero,
    };
    // What starting the selected mode away from Z/X 0 asks first; None while running or at 0.
    StartPrompt startPrompt();
    int32_t feedOverride();
    // Clamped to the range.
    const char *setFeedOverride(int32_t pct);

    const char *setParam(Id id, const char *param, const char *value);
    // Sets every "name=value" of a describe() line at once, or only checks
    // them unless commit. Refused while that mode runs.
    const char *loadParams(Id id, const char *line, bool commit);
    bool required(Id id, const char *param);
    bool ready();
    // "name=value ..." for every parameter; false for an unimplemented mode.
    bool describe(Id id, char *out, size_t outMax);

    const char *threadPreset(const char *group, const char *designation);

    // "o<name> call [args]": runs that routine as a G-code job, whatever
    // the selected mode. G0/G1 do not wait for the spindle.
    const char *call(const char *line);
    // A G-code job (program or call) runs.
    bool gcodeRunning();
    // The probe input's contact ISR; see ProbeInput::begin().
    void probeEdge(bool contactNow);

    Gear gear();
    // Travel from the start point until the tool is on the helix at full
    // depth, at the spindle speed. False if the selected mode has none.
    bool leadInDu(double &du);
    Progress progress();

    // Why the last job ended on its own ("" if it finished normally).
    const char *lastError();

    // Stops the mode, MDI and homing and the axes, and turns mist off.
    void stop();
    // The same, but mist stays as it is.
    void stopMotion();

    void onAxisDisabled(Stepper::Axis axis);

    void restartHelix();
    void clearHelix(Stepper::Axis axis);
}

#endif
