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
#ifndef GcodeInterpreter_h
#define GcodeInterpreter_h

#include "GcodeCore.hpp"

// Standard (LinuxCNC) interpreter: G0/G1/G33, G7/G8, G10 L20 P0-P6, G20/G21,
// G90/G91, G94/G17/G18, G54-G59, G53, M0/M1/M2/M30, G38.2-.5, G80, F, K, T.
// M7, M9 and the M2/M30 end give mist steps when the machine has a mist output.
// Ignored with a warning: M3-M5, M8, M7 without a mist output, S, G17, G40,
// G49, G64, G97.
// Z/X axes only. Positions are radius; in G7 every X word is a diameter. M2/M30
// keep G7/G8. Positions are in the active work system. G53 is
// not modal: it moves in machine coordinates on its own line (G0/G1, G90).
// G10 L20 P0 is the active system, P1-P6 are G54-G59.
namespace Gcode
{
    class Interpreter
    {
    public:
        enum class Motion : uint8_t
        {
            None,
            Rapid,
            Feed,
            Thread,
            Probe
        };

        void begin(int32_t startZDu, int32_t startXDu, Motion motion = Motion::None, int32_t unitScaleDu = DU_PER_MM, bool diameter = false);
        const char *line(const Words &words, uint32_t lineNo, StepSink &sink, WarnSink *warnings = nullptr);
        // The M2/M30 actions and the End step.
        const char *programEnd(uint32_t lineNo, StepSink &sink);

        // Survives begin().
        void setMistOutput(bool present)
        {
            mistOutput_ = present;
        }

        // Keeps the modal state.
        void setPosition(int32_t zDu, int32_t xDu)
        {
            zDu_ = zDu;
            xDu_ = xDu;
        }
        int32_t zDu() const
        {
            return zDu_;
        }
        int32_t xDu() const
        {
            return xDu_;
        }
        void setUnitScaleDu(int32_t unitScaleDu)
        {
            unitScaleDu_ = unitScaleDu;
        }
        int32_t unitScaleDu() const
        {
            return unitScaleDu_;
        }
        void setDiameter(bool diameter)
        {
            diameter_ = diameter;
        }
        bool diameter() const
        {
            return diameter_;
        }
        const WcsState &wcs() const
        {
            return wcs_;
        }
        void setWcs(const WcsState &wcs)
        {
            wcs_ = wcs;
        }
        // Stored offset in mm, and its write. A write does not change the applied offset.
        double storedOffset(size_t system, uint8_t axis) const;
        const char *setStoredOffset(size_t system, uint8_t axis, double value);
        // G-code times 10: 0, 10, 330, 382-385, or 800 for none.
        int32_t motionCode() const;
        bool absolute() const
        {
            return absolute_;
        }
        int32_t feedDuPerMin() const
        {
            return feedSet_ ? feedDuPerMin_ : 0;
        }
        int32_t plane() const
        {
            return plane_;
        }

    private:
        Motion motion_;
        bool absolute_;
        int32_t unitScaleDu_;
        bool diameter_ = false;
        int32_t feedDuPerMin_;
        bool feedSet_;
        int32_t zDu_;
        int32_t xDu_;
        WcsState wcs_ = {};
        int32_t plane_ = 170;
        uint8_t probeFlags_ = 0;
        bool mistOutput_ = false;
    };
}

#endif
