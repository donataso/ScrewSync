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
#include "GcodePredefined.hpp"
#include "GcodeInterpreter.hpp"
#include <stdlib.h>
#include <string.h>

namespace
{
    using namespace Gcode;

    enum class Id : uint8_t
    {
        Line,
        CallLevel,
        X,
        Z,
        AbsX,
        AbsZ,
        Metric,
        Imperial,
        Absolute,
        Incremental,
        Feed,
        Rpm,
        SpindleOn,
        MotionMode,
        Plane,
        CoordSystem,
        UnitsPerMinute,
        UnitsPerRev,
        LatheDiameterMode,
        LatheRadiusMode,
        FeedOverride,
        SpindleAtSpeed,
        VersionMajor,
        VersionMinor,
        Count,
    };

    constexpr const char *NAMES[(size_t)Id::Count] = {
        "_line",
        "_call_level",
        "_x",
        "_z",
        "_abs_x",
        "_abs_z",
        "_metric",
        "_imperial",
        "_absolute",
        "_incremental",
        "_feed",
        "_rpm",
        "_spindle_on",
        "_motion_mode",
        "_plane",
        "_coord_system",
        "_units_per_minute",
        "_units_per_rev",
        "_lathe_diameter_mode",
        "_lathe_radius_mode",
        "_feed_override",
        "_spindle_at_speed",
        "_vmajor",
        "_vminor",
    };

    struct Constant
    {
        const char *name;
        double value;
    };

    constexpr Constant CONSTANTS[] = {
        {"_y", 0},
        {"_a", 0},
        {"_b", 0},
        {"_c", 0},
        {"_u", 0},
        {"_v", 0},
        {"_w", 0},
        {"_abs_y", 0},
        {"_abs_a", 0},
        {"_abs_b", 0},
        {"_abs_c", 0},
        {"_abs_u", 0},
        {"_abs_v", 0},
        {"_abs_w", 0},
        {"_ccomp", 400},
        {"_inverse_time", 0},
        {"_tool_offset", 0},
        {"_retract_r_plane", 1},
        {"_retract_old_z", 0},
        {"_spindle_rpm_mode", 1},
        {"_spindle_css_mode", 0},
        {"_ijk_absolute_mode", 0},
        {"_spindle_cw", 0},
        {"_mist", 0},
        {"_flood", 0},
        {"_speed_override", 1},
        {"_adaptive_feed", 0},
        {"_feed_hold", 0},
        {"_current_tool", 0},
        {"_current_pocket", 0},
        {"_selected_pocket", 0},
        {"_selected_tool", 0},
        {"_remap_level", 0},
        {"_task", 1},
        {"_metric_machine", 1},
    };

    double g_versionMajor = 0;
    double g_versionMinor = 0;

    bool isDigit(char c)
    {
        return c >= '0' && c <= '9';
    }

    constexpr int32_t MOTION_MODE_NONE = 800;
    constexpr int32_t MOTION_MODE_THREAD = 330;
    constexpr int32_t COORD_SYSTEM_FIRST = 540;

    const Constant *findConstant(const char *name)
    {
        for (const Constant &c : CONSTANTS) {
            if (!strcmp(name, c.name)) {
                return &c;
            }
        }
        return nullptr;
    }

    bool findId(const char *name, Id &out)
    {
        for (size_t i = 0; i < (size_t)Id::Count; i++) {
            if (!strcmp(name, NAMES[i])) {
                out = (Id)i;
                return true;
            }
        }
        return false;
    }

    int32_t motionMode(Interpreter::Motion motion)
    {
        switch (motion) {
        case Interpreter::Motion::Rapid:
            return 0;
        case Interpreter::Motion::Feed:
            return 10;
        case Interpreter::Motion::Thread:
            return MOTION_MODE_THREAD;
        default:
            return MOTION_MODE_NONE;
        }
    }

    double position(const Interpreter &interp, size_t axis, bool machine)
    {
        int64_t du = axis == 0 ? interp.zDu() : interp.xDu();
        if (machine) {
            du += interp.wcs().appliedDu[axis];
        }
        return (double)du / interp.unitScaleDu();
    }
}

namespace Gcode
{
    bool parseVersion(const char *text, double &major, double &minor)
    {
        major = 0;
        minor = 0;
        const char *p = text[0] == 'v' ? text + 1 : text;
        const char *q = p;
        for (int part = 0; part < 3; part++) {
            if (!isDigit(*q)) {
                return false;
            }
            while (isDigit(*q)) {
                q++;
            }
            if (part < 2 && *q++ != '.') {
                return false;
            }
        }
        if (*q && *q != '-') {
            return false;
        }
        char *rest;
        major = strtod(p, &rest);
        minor = strtod(rest, nullptr);
        return true;
    }

    void setVersion(const char *text)
    {
        parseVersion(text, g_versionMajor, g_versionMinor);
    }

    bool isPredefinedName(const char *name)
    {
        Id id;
        if (findId(name, id) || !strcmp(name, PROBE_MOTOR) || !strcmp(name, RETURN_VALUE) || !strcmp(name, RETURN_RETURNED)) {
            return true;
        }
        return findConstant(name) != nullptr;
    }

    bool stateName(const char *name, const Context &ctx, double &value, bool &live)
    {
        Id id;
        live = false;
        if (!ctx.interp) {
            return false;
        }
        if (const Constant *c = findConstant(name)) {
            value = c->value;
            return true;
        }
        if (!findId(name, id)) {
            return false;
        }
        const Interpreter &interp = *ctx.interp;
        switch (id) {
        case Id::Line:
            value = ctx.line;
            break;
        case Id::CallLevel:
            value = (double)ctx.params->depth();
            break;
        case Id::X:
        case Id::AbsX:
            value = position(interp, 1, id == Id::AbsX);
            live = true;
            break;
        case Id::Z:
        case Id::AbsZ:
            value = position(interp, 0, id == Id::AbsZ);
            live = true;
            break;
        case Id::Metric:
            value = interp.unitScaleDu() == DU_PER_MM;
            break;
        case Id::Imperial:
            value = interp.unitScaleDu() == DU_PER_INCH;
            break;
        case Id::Absolute:
            value = interp.absolute();
            break;
        case Id::Incremental:
            value = !interp.absolute();
            break;
        case Id::Feed:
            value = (double)interp.feedDuPerMin() / interp.unitScaleDu();
            break;
        case Id::Rpm:
        case Id::SpindleOn:
        case Id::UnitsPerRev:
        case Id::LatheDiameterMode:
            value = 0;
            break;
        case Id::MotionMode:
            value = motionMode(interp.motion());
            break;
        case Id::Plane:
            value = interp.plane();
            break;
        case Id::CoordSystem:
            value = COORD_SYSTEM_FIRST + 10 * interp.wcs().active;
            live = true;
            break;
        case Id::VersionMajor:
            value = g_versionMajor;
            break;
        case Id::VersionMinor:
            value = g_versionMinor;
            break;
        case Id::UnitsPerMinute:
        case Id::LatheRadiusMode:
        case Id::FeedOverride:
        case Id::SpindleAtSpeed:
            value = 1;
            break;
        default:
            return false;
        }
        return true;
    }

    bool stateNumber(int32_t n, const Context &ctx, double &value, bool &live)
    {
        live = false;
        value = 0;
        if (!ctx.interp) {
            return false;
        }
        bool machine = n >= 5021 && n <= 5029;
        if (machine || (n >= 5420 && n <= 5428)) {
            int32_t axis = n - (machine ? 5021 : 5420);
            if (axis == 0 || axis == 2) {
                value = position(*ctx.interp, axis == 0 ? 1 : 0, machine);
                live = true;
            }
        }
        return true;
    }
}
