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
#ifndef GcodeProgram_h
#define GcodeProgram_h

#include "GcodeAst.hpp"
#include "GcodeCore.hpp"
#include "GcodeEval.hpp"
#include "GcodeInterpreter.hpp"

// Runs a parsed program one statement at a time, with O-word flow and
// routine calls. A line is evaluated only after the steps before it are
// done. No Zephyr dependency; no heap.
namespace Gcode
{
    struct RoutineSource
    {
        virtual const Ast *find(const char *label, const char *&error) = 0;
        virtual ~RoutineSource()
        {}
    };

    class Program : private WarnSink
    {
    public:
        enum class Status : uint8_t
        {
            Steps, // the line's steps went to the sink
            Busy,  // line budget used, no step yet
            End,
            Error,
        };

        struct Setup
        {
            Dialect *dialect;
            Params *params;
            ParamSource *source;
            RoutineSource *routines;
            bool dryRun; // ends where values are not known: see unknown()
            PrintSink *printer = nullptr; // (PRINT, ...) lines
            WarnSink *warnings = nullptr; // ignored codes; silent in a dry run
            int32_t unitScaleDu = DU_PER_MM; // the unit before G20/G21
            bool mistOutput = false; // M7, M9 and the end give mist steps
            bool diameter = false; // G7 before G7/G8
        };

        void begin(const Setup &setup, const Ast &ast, int32_t startZDu, int32_t startXDu, const WcsState &wcs = {});
        Status next(StepSink &sink, uint32_t maxLines);

        // Error: the reason, the routine ("" = the program) and its line.
        // An ABORT has line 0.
        const char *error() const
        {
            return error_;
        }
        const char *errorRoutine() const
        {
            return errorRoutine_;
        }
        uint32_t errorLine() const
        {
            return errorLine_;
        }
        // The last (MSG, ...) text.
        const char *message() const
        {
            return message_;
        }
        bool unknown() const
        {
            return unknown_;
        }

        // After a G38 move: where the axes are, the trip point, and the
        // probed axis's motor position there.
        void probeDone(int32_t zDu, int32_t xDu, int32_t tripZDu, int32_t tripXDu, bool found, int32_t motorDu);

    private:
        void warn(uint8_t id, const char *text) override;
        bool storeActiveWcs();

        struct Frame
        {
            const Ast *ast;
            uint32_t pc;
            uint32_t repeatBase;
        };

        static constexpr size_t REPEAT_MAX = 16;

        Status fail(const char *reason);
        Status line(const Stmt &stmt, StepSink &sink);
        Status flow(const Stmt &stmt, uint32_t after);
        Status call(const Stmt &stmt);
        Status pass(const Stmt &stmt);
        Status leave(const Stmt &stmt);
        Status evalReturn(const Stmt &stmt, bool passing);
        Context context();

        Setup setup_;
        Interpreter interp_;
        Frame frames_[CALL_DEPTH + 1];
        size_t depth_;
        int32_t repeats_[REPEAT_MAX];
        size_t repeatCount_;
        LineValues values_;
        double args_[LOCAL_COUNT];
        char printText_[MESSAGE_MAX * 2];
        uint16_t warned_;
        char warnText_[MESSAGE_MAX + LABEL_MAX + 32];
        uint32_t lineNo_;
        const char *error_;
        char errorText_[MESSAGE_MAX + 1];
        char errorRoutine_[LABEL_MAX + 1];
        uint32_t errorLine_;
        char message_[MESSAGE_MAX + 1];
        bool unknown_;
        bool jumped_;
        bool ended_;
        uint8_t passed_[SUB_MAX / 8];
        uint8_t called_[SUB_MAX / 8];
    };
}

#endif
