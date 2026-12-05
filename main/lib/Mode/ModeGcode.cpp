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
#include "ModeInternal.hpp"
#include "ModeSteps.hpp"
#include "GcodeDialects.hpp"
#include "GcodeMeta.hpp"
#include "GcodeParser.hpp"
#include "GcodeProgram.hpp"
#include "Console.hpp"
#include "GcodeStore.hpp"
#include "Outputs.hpp"
#include "Pins.hpp"
#include "Settings.hpp"
#include "Wcs.hpp"
#include <stdio.h>
#include <string.h>
#include <zephyr/logging/log.h>
#include <initializer_list>

LOG_MODULE_DECLARE(gcode, LOG_LEVEL_INF);

// Runs the active G-code program, or one routine call, line by line at
// execution time; ModeSteps runs each step.
namespace
{
    using namespace Mode::Detail;

    constexpr uint32_t LINES_PER_TICK = 64;
    constexpr size_t QUEUE_LEN = Gcode::LINE_STEPS_MAX;
    constexpr uint32_t PRESCAN_TICKS_MAX = 4096;

    enum class Phase : uint8_t
    {
        Parse,
        Move,
        Paused, // M0/M1: axes stay claimed until start
    };

    struct Routines : Gcode::RoutineSource
    {
        const Gcode::Ast *find(const char *label, const char *&error) override
        {
            return GcodeStore::routine(label, error);
        }
    };

    struct Job
    {
        Gcode::Step pending[QUEUE_LEN];
        size_t pendingCount;
        size_t pendingIndex;

        Phase phase;
        bool spindleGated;
        uint32_t executedSteps; // motion steps completed, for display progress
        StepMotion motion;
    };

    uint8_t g_dummyParams[1];
    Gcode::Program g_program;
    Routines g_routines;
    Job g_job;
    constexpr size_t CALL_ARENA = 4096;
    uint8_t g_callMem[CALL_ARENA];
    Gcode::Ast g_callAst;
    const char *g_call = nullptr;
    char g_error[96];

    struct WarnLog : Gcode::WarnSink
    {
        void warn(uint8_t, const char *text) override
        {
            if (ngcLoggingOn()) {
                LOG_WRN("%s", text);
            }
        }
    };

    WarnLog g_warnLog;

    struct QueueSink : Gcode::StepSink
    {
        void emit(const Gcode::Step &step) override
        {
            if (g_job.pendingCount < QUEUE_LEN) {
                g_job.pending[g_job.pendingCount++] = step;
            }
        }
    };

    const char *formatError()
    {
        if (!g_program.errorLine()) {
            snprintf(g_error, sizeof(g_error), "%s", g_program.error());
        } else if (*g_program.errorRoutine()) {
            snprintf(g_error, sizeof(g_error), "%s line %lu: %s", g_program.errorRoutine(),
                     (unsigned long)g_program.errorLine(), g_program.error());
        } else {
            snprintf(g_error, sizeof(g_error), "line %lu: %s", (unsigned long)g_program.errorLine(), g_program.error());
        }
        return g_error;
    }

    const char *unavailableMove(const Gcode::Step &s, int32_t fromXDu)
    {
        const char *refusal = s.xDu != fromXDu ? Stepper::unavailable(Stepper::Axis::X) : nullptr;
        if (!refusal && s.kind == Gcode::StepKind::Probe) {
            refusal = Pins::unavailable(PinMap::Feature::Probe);
        }
        return refusal;
    }

    struct ScanSink : Gcode::StepSink
    {
        int32_t xDu;
        const char *refusal = nullptr;

        void emit(const Gcode::Step &s) override
        {
            switch (s.kind) {
            case Gcode::StepKind::Rapid:
            case Gcode::StepKind::Feed:
            case Gcode::StepKind::Thread:
            case Gcode::StepKind::Probe:
                if (!refusal) {
                    refusal = unavailableMove(s, xDu);
                }
                xDu = s.xDu;
                break;
            case Gcode::StepKind::SelectWcs:
            case Gcode::StepKind::ResetWcs:
                xDu = s.xDu;
                break;
            case Gcode::StepKind::SetPosition:
                if (s.axes & Gcode::AXIS_X) {
                    xDu = s.xDu;
                }
                break;
            default:
                break;
            }
        }
    };

    const char *scanUnavailable(Gcode::Dialect *dialect, const Gcode::Ast &ast, const char *text, size_t len, int32_t zDu, int32_t xDu)
    {
        const char *xRefusal = Stepper::unavailable(Stepper::Axis::X);
        if (!xRefusal && !Pins::unavailable(PinMap::Feature::Probe)) {
            return nullptr;
        }
        if (xRefusal && GcodeMeta::hasXWord(text, len)) {
            return xRefusal;
        }
        static Gcode::Params params;
        params.clear();
        g_program.begin({dialect, &params, &paramSource(), &g_routines, true, nullptr, nullptr, startUnitScaleDu(), false, startDiameter()}, ast, zDu, xDu, wcsState());
        ScanSink sink;
        sink.xDu = xDu;
        for (uint32_t i = 0; i < PRESCAN_TICKS_MAX && !sink.refusal; i++) {
            Gcode::Program::Status status = g_program.next(sink, LINES_PER_TICK);
            if (status == Gcode::Program::Status::End || status == Gcode::Program::Status::Error) {
                break;
            }
        }
        return sink.refusal;
    }

    const char *claimEnabled()
    {
        bool any = false;
        for (Stepper::Axis axis : {Stepper::Axis::Z, Stepper::Axis::X}) {
            if (!Stepper::isDisabled(axis)) {
                claim(axis);
                any = true;
            }
        }
        return any ? nullptr : "axis disabled";
    }

    const char *startMode(int64_t)
    {
        const char *text;
        size_t len;
        const Gcode::Ast *ast;
        Gcode::Dialect *dialect;
        if (g_call) {
            len = strlen(g_call);
            g_callAst.init(g_callMem, sizeof(g_callMem));
            uint32_t line;
            const char *parseError = Gcode::parse(g_call, len, g_callAst, line, false, Settings::g_active.blockDelete);
            if (parseError) {
                return parseError;
            }
            if (!g_callAst.size() || g_callAst.at(0).kind != Gcode::Node::Call) {
                return "not a call";
            }
            const char *refusal = claimEnabled();
            if (refusal) {
                return refusal;
            }
            text = g_call;
            ast = &g_callAst;
            dialect = Gcode::find("linuxcnc");
        } else {
            GcodeStore::ActiveInfo info = GcodeStore::active();
            if (!info.present) {
                return "no program loaded";
            }
            if (info.error) {
                if (info.errorLine) {
                    snprintf(g_error, sizeof(g_error), "line %lu: %s", (unsigned long)info.errorLine, info.error);
                    return g_error;
                }
                return info.error;
            }
            dialect = Gcode::find(info.dialect);
            if (!dialect) {
                return "unknown dialect";
            }
            const char *refusal = claim(Stepper::Axis::Z);
            if (!refusal) {
                refusal = claim(Stepper::Axis::X);
            }
            if (refusal) {
                return refusal;
            }
            text = GcodeStore::activeText(len);
            ast = GcodeStore::activeProgram();
            if (!text || !ast) {
                return "no program loaded";
            }
        }
        int32_t zDu = (int32_t)Wcs::position(Stepper::Axis::Z);
        int32_t xDu = (int32_t)Wcs::position(Stepper::Axis::X);
        GcodeStore::resetRoutines();
        const char *refusal = scanUnavailable(dialect, *ast, text, len, zDu, xDu);
        if (refusal) {
            GcodeStore::resetRoutines();
            return refusal;
        }
        g_job = {};
        g_job.spindleGated = g_call == nullptr;
        GcodeStore::resetRoutines();
        g_program.begin({dialect, &params(), &paramSource(), &g_routines, false, &printSink(), &g_warnLog, startUnitScaleDu(), Outputs::hasMist(), startDiameter()}, *ast, zDu, xDu, wcsState());
        return nullptr;
    }

    bool resumeMode()
    {
        if (g_job.phase != Phase::Paused) {
            return false;
        }
        g_job.phase = Phase::Parse;
        return true;
    }

    void probeDone()
    {
        int32_t z = (int32_t)Wcs::position(Stepper::Axis::Z);
        int32_t x = (int32_t)Wcs::position(Stepper::Axis::X);
        bool onZ = g_job.motion.mainAxis == Stepper::Axis::Z;
        int32_t tripZ = onZ ? g_job.motion.probeTripDu : z;
        int32_t tripX = onZ ? x : g_job.motion.probeTripDu;
        g_program.probeDone(z, x, tripZ, tripX, g_job.motion.probeFound, g_job.motion.probeMotorDu);
    }

    void tickMode(int64_t spindlePos)
    {
        if (g_job.phase == Phase::Paused) {
            return;
        }
        if (g_job.phase == Phase::Move) {
            const Gcode::Step &s = g_job.pending[g_job.pendingIndex];
            const char *error;
            bool done = g_job.motion.drive(s, spindlePos, g_job.spindleGated, error);
            if (error) {
                finish(error);
            } else if (done) {
                if (s.kind == Gcode::StepKind::Probe) {
                    probeDone();
                }
                g_job.pendingIndex++;
                g_job.executedSteps++;
                g_job.phase = Phase::Parse;
            }
            return;
        }

        if (g_job.pendingIndex >= g_job.pendingCount) {
            g_job.pendingCount = 0;
            g_job.pendingIndex = 0;
            QueueSink sink;
            Gcode::Program::Status status = g_program.next(sink, LINES_PER_TICK);
            if (status == Gcode::Program::Status::Error) {
                const char *error = formatError();
                if (ngcLoggingOn()) {
                    LOG_ERR("%s", error);
                }
                finish(error);
                return;
            }
            if (status == Gcode::Program::Status::End) {
                finish();
                return;
            }
            if (status == Gcode::Program::Status::Busy) {
                return;
            }
        }

        const Gcode::Step &s = g_job.pending[g_job.pendingIndex];
        switch (s.kind) {
        case Gcode::StepKind::Rapid:
        case Gcode::StepKind::Feed:
        case Gcode::StepKind::Thread:
        case Gcode::StepKind::Probe:
        {
            const char *refusal = unavailableMove(s, (int32_t)Wcs::position(Stepper::Axis::X));
            if (refusal) {
                finish(refusal);
                break;
            }
            g_job.motion.begin(s, spindlePos);
            g_job.phase = Phase::Move;
            break;
        }
        case Gcode::StepKind::Pause:
        case Gcode::StepKind::OptionalPause:
            g_job.pendingIndex++;
            g_job.phase = Phase::Paused;
            break;
        case Gcode::StepKind::Print:
        case Gcode::StepKind::End:
            g_job.pendingIndex++;
            finish();
            break;
        case Gcode::StepKind::SetPosition:
        case Gcode::StepKind::SetOffset:
        case Gcode::StepKind::SelectWcs:
        case Gcode::StepKind::ResetWcs:
        case Gcode::StepKind::MistOn:
        case Gcode::StepKind::MistOff:
        {
            g_job.pendingIndex++;
            const char *refusal = applyMachineStep(s);
            if (refusal) {
                finish(refusal);
            }
            break;
        }
        }
    }

    void progressMode(Mode::Progress &out)
    {
        if (g_job.phase == Phase::Paused) {
            out.phase = "paused";
        } else if (*g_program.message()) {
            out.phase = g_program.message();
        } else if (g_job.phase == Phase::Move) {
            out.phase = "move";
        } else {
            out.phase = "line";
        }
        out.waiting = g_job.phase == Phase::Paused;
        out.step = g_job.executedSteps;
    }
}

namespace Mode::Detail
{
    const Ops GCODE = {true, g_dummyParams, sizeof(g_dummyParams), nullptr, 0, startMode, tickMode,
                       nullptr, nullptr, progressMode, nullptr, nullptr, resumeMode};

    void gcodeSetCall(const char *line)
    {
        g_call = line;
    }

    Gcode::WarnSink &warnSink()
    {
        return g_warnLog;
    }
}
