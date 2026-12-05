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
#ifndef GcodeParams_h
#define GcodeParams_h

#include "GcodeCore.hpp"
#include <stddef.h>
#include <stdint.h>

// NGC parameters: #1-#30 per call level, #31-#5601 global, named #<x> per
// call level, named #<_x> global. No Zephyr dependency; no heap.
namespace Gcode
{
    class Interpreter;

    constexpr int32_t NUMBER_MAX = 5601;
    constexpr int32_t CELL_FIRST = 31;
    constexpr size_t CELL_COUNT = NUMBER_MAX - CELL_FIRST + 1;
    constexpr size_t PERSIST_COUNT = 29 + 9 * 10;
    constexpr int32_t ACTIVE_WCS_NUMBER = 5220;
    constexpr int32_t DEBUG_NUMBER = 5599;
    constexpr size_t OVERLAY_MAX = 32;

    constexpr size_t LABEL_MAX = 31;
    constexpr size_t MESSAGE_MAX = 63;
    constexpr size_t LOCAL_COUNT = 30;
    constexpr size_t CALL_DEPTH = 9;
    constexpr size_t NAMED_MAX = 64;
    constexpr size_t ASSIGN_MAX = 8;
    constexpr int32_t PROBE_FIRST = 5061;
    constexpr int32_t PROBE_LAST = 5070;
    constexpr const char *PROBE_MOTOR = "_probe_motor";
    constexpr const char *MIST = "_mist";
    constexpr const char *RETURN_VALUE = "_value";
    constexpr const char *RETURN_RETURNED = "_value_returned";

    bool isReadOnlyNumber(int32_t n);

    bool wcsNumber(int32_t n, size_t &system, uint8_t &axis);

    bool isPredefinedName(const char *name);

    // The numbers that LinuxCNC saves, in order. The offsets of the work
    // systems that Wcs saves are among them.
    int32_t persistentNumber(size_t index);
    bool isPersistentNumber(int32_t n);

    // Predefined read-only "_" parameters (settings, live inputs, MIST).
    struct ParamSource
    {
        // length: value is in du and reads in program units. live: it can
        // change while a program runs.
        virtual bool get(const char *name, double &value, bool &length, bool &live) = 0;
        virtual ~ParamSource()
        {}
    };

    class Params
    {
    public:
        // nullptr cells: a dry run, which knows only the values it writes.
        void attach(double *cells);
        bool live() const
        {
            return cells_ != nullptr;
        }
        // Values of persistentNumber(i); the offsets of work systems are 0 and
        // are not loaded.
        void savePersistent(double *out) const;
        void loadPersistent(const double *in);
        bool takePersistentDirty();
        void clear();
        // Back to the main level; its values stay.
        void resetCalls();
        bool enter(const double *args, size_t count);
        void leave();
        size_t depth() const
        {
            return depth_;
        }

        // nullptr on success, else the reason. known: false if a dry run has no value.
        const char *numbered(int32_t n, double &value, bool &known) const;
        const char *setNumbered(int32_t n, double value, bool &known);
        bool named(const char *name, double &value) const;
        const char *setNamed(const char *name, double value);
        // Program units, work coordinates; motor: the probed axis's motor
        // position (#<_probe_motor>), without backlash compensation.
        void setProbe(double zValue, double xValue, bool found, double motor);
        // #<_value> and #<_value_returned>, set by return and endsub.
        void setReturn(double value, bool returned);

    private:
        struct Named
        {
            char name[LABEL_MAX + 1];
            double value;
            uint8_t level;
        };
        Named *find(const char *name, uint8_t level);
        const Named *find(const char *name, uint8_t level) const;
        uint8_t levelOf(const char *name) const;

        struct Overlay
        {
            int32_t number;
            double value;
        };
        Overlay *findOverlay(int32_t n);
        const Overlay *findOverlay(int32_t n) const;
        void resetCells();

        double locals_[CALL_DEPTH + 1][LOCAL_COUNT];
        Named named_[NAMED_MAX];
        size_t namedCount_ = 0;
        double *cells_ = nullptr;
        Overlay overlay_[OVERLAY_MAX];
        size_t overlayCount_ = 0;
        bool persistentDirty_ = false;
        double probeMotor_ = 0;
        double returnValue_ = 0;
        bool valueReturned_ = false;
        uint8_t depth_ = 0;
    };

    struct Context
    {
        Params *params;
        ParamSource *source;
        int32_t unitScaleDu;
        bool definingSub = false; // an undefined named parameter reads as 0
        bool dryRun = false; // a probe result, live or undefined value sets unknown
        bool unknown = false;
        Interpreter *interp = nullptr; // modal state and positions
        uint32_t line = 0;
    };
}

#endif
