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
#include "GcodeInterpreter.hpp"
#include "WcsRules.hpp"
#include <math.h>

namespace
{
    using namespace Gcode;

    // Converts a word's raw value (in current units) to du, rejecting
    // anything that would overflow int32_t before rounding -- llround on
    // an out-of-range double is undefined behaviour.
    bool scaledValueToDu(double value, int32_t unitScaleDu, int32_t &outDu)
    {
        double scaled = value * (double)unitScaleDu;
        if (!isfinite(scaled) || scaled > (double)INT32_MAX || scaled < (double)INT32_MIN) {
            return false;
        }
        outDu = (int32_t)llround(scaled);
        return true;
    }

    bool axisTargetDu(double value, int32_t currentDu, bool absolute, int32_t unitScaleDu, int32_t &outDu, int32_t offsetDu = 0)
    {
        int32_t rawDu;
        if (!scaledValueToDu(value, unitScaleDu, rawDu)) {
            return false;
        }
        int64_t target = (absolute ? (int64_t)rawDu : (int64_t)currentDu + (int64_t)rawDu) - offsetDu;
        if (target < INT32_MIN || target > INT32_MAX) {
            return false;
        }
        outDu = (int32_t)target;
        return true;
    }

    bool fitsInt32(int64_t value, int32_t &out)
    {
        if (value < INT32_MIN || value > INT32_MAX) {
            return false;
        }
        out = (int32_t)value;
        return true;
    }

    // G/M numbers in tenths (G38.2 = 382); anything finer is refused.
    bool exactTenths(double value, int &outTenths)
    {
        if (!(value >= 0 && value <= 1000)) {
            return false;
        }
        double tenths = value * 10;
        int rounded = (int)llround(tenths);
        if (fabs(tenths - rounded) > 1e-6) {
            return false;
        }
        outTenths = rounded;
        return true;
    }

    constexpr int NONE = -1;
    constexpr int G0 = 0, G1 = 10, G7 = 70, G8 = 80, G10 = 100, G17 = 170, G18 = 180, G20 = 200, G21 = 210, G33 = 330;
    constexpr int G38_2 = 382, G38_5 = 385, G40 = 400, G49 = 490, G53 = 530, G54 = 540, G59 = 590, G64 = 640;
    constexpr int G80 = 800, G90 = 900, G91 = 910, G94 = 940, G97 = 970;

    constexpr int GROUP_NONMODAL = 0, GROUP_MOTION = 1, GROUP_PLANE = 2, GROUP_DISTANCE = 3, GROUP_FEED_MODE = 5;
    constexpr int GROUP_UNITS = 6, GROUP_CUTTER = 7, GROUP_TOOL_LENGTH = 8, GROUP_WCS = 12, GROUP_CONTROL = 13;
    constexpr int GROUP_SPINDLE_MODE = 14, GROUP_DIAMETER_MODE = 15;
    constexpr size_t G_GROUPS = 16;

    constexpr int M_GROUP_STOP = 4, M_GROUP_SPINDLE = 7, M_GROUP_COOLANT = 8;
    constexpr int M_MIST_ON = 7, M_MIST_OFF = 9;
    constexpr size_t M_GROUPS = 9;

    constexpr int MOTION_CODE_NONE = 800;

    // The modal group of a G code, as in the LinuxCNC table; NONE if the firmware has no such code.
    int gGroup(int code)
    {
        switch (code) {
        case G0:
        case G1:
        case G33:
        case G38_2:
        case G38_2 + 1:
        case G38_2 + 2:
        case G38_5:
        case G80:
            return GROUP_MOTION;
        case G10:
        case G53:
            return GROUP_NONMODAL;
        case G17:
        case G18:
            return GROUP_PLANE;
        case G90:
        case G91:
            return GROUP_DISTANCE;
        case G94:
            return GROUP_FEED_MODE;
        case G20:
        case G21:
            return GROUP_UNITS;
        case G40:
            return GROUP_CUTTER;
        case G49:
            return GROUP_TOOL_LENGTH;
        case G64:
            return GROUP_CONTROL;
        case G97:
            return GROUP_SPINDLE_MODE;
        case G7:
        case G8:
            return GROUP_DIAMETER_MODE;
        default:
            return code >= G54 && code <= G59 && code % 10 == 0 ? GROUP_WCS : NONE;
        }
    }

    int mGroup(int code)
    {
        switch (code) {
        case 0:
        case 1:
        case 2:
        case 30:
            return M_GROUP_STOP;
        case 3:
        case 4:
        case 5:
            return M_GROUP_SPINDLE;
        case 7:
        case 8:
        case 9:
            return M_GROUP_COOLANT;
        default:
            return NONE;
        }
    }

    struct IgnoredG
    {
        int code;
        const char *text;
    };
    constexpr IgnoredG IGNORED_G[] = {{G17, "G17 ignored"}, {G40, "G40 ignored"}, {G49, "G49 ignored"}, {G64, "G64 ignored"}, {G97, "G97 ignored"}};
    constexpr size_t IGNORED_G_COUNT = sizeof(IGNORED_G) / sizeof(IGNORED_G[0]);

    struct IgnoredM
    {
        int code;
        const char *text;
    };
    constexpr IgnoredM IGNORED_M[] = {{3, "M3 ignored"}, {4, "M4 ignored"}, {5, "M5 ignored"}, {M_MIST_ON, "M7 ignored"}, {8, "M8 ignored"}};
    constexpr size_t IGNORED_M_COUNT = sizeof(IGNORED_M) / sizeof(IGNORED_M[0]);
    constexpr uint8_t WARN_S = IGNORED_G_COUNT + IGNORED_M_COUNT;
    constexpr uint8_t WARN_T = WARN_S + 1;
    static_assert(WARN_T < WARN_CODES, "warning codes");

    // How LinuxCNC reads an integer: 0.0001 tolerance.
    bool integerValue(double value, int &out)
    {
        if (!(fabs(value) <= 1e9)) {
            return false;
        }
        double whole = floor(value);
        if (value - whole > 0.9999) {
            whole = ceil(value);
        } else if (value - whole > 0.0001) {
            return false;
        }
        out = (int)whole;
        return true;
    }

    uint8_t probeFlagsOf(int code)
    {
        return (uint8_t)((code >= G38_2 + 2 ? PROBE_AWAY : 0) | (code % 2 ? PROBE_NO_ERROR : 0));
    }

    bool isProbe(int code)
    {
        return code >= G38_2 && code <= G38_5;
    }

    struct Args
    {
        bool has[26] = {};
        double value[26] = {};
        bool at(char letter) const
        {
            return has[letter - 'A'];
        }
        double of(char letter) const
        {
            return value[letter - 'A'];
        }
    };
}

namespace Gcode
{
    double Interpreter::storedOffset(size_t system, uint8_t axis) const
    {
        return (double)wcs_.offsetDu[system][axis == AXIS_Z ? 0 : 1] / DU_PER_MM;
    }

    const char *Interpreter::setStoredOffset(size_t system, uint8_t axis, double value)
    {
        const char *refusal = Wcs::refusal(system);
        int32_t du;
        if (refusal) {
            return refusal;
        }
        if (!scaledValueToDu(value, DU_PER_MM, du)) {
            return "value out of range";
        }
        wcs_.offsetDu[system][axis == AXIS_Z ? 0 : 1] = du;
        return nullptr;
    }

    void Interpreter::begin(int32_t startZDu, int32_t startXDu, Motion motion, int32_t unitScaleDu, bool diameter)
    {
        motion_ = motion;
        absolute_ = true;
        unitScaleDu_ = unitScaleDu;
        diameter_ = diameter;
        feedDuPerMin_ = 0;
        feedSet_ = false;
        plane_ = 170;
        probeFlags_ = 0;
        zDu_ = startZDu;
        xDu_ = startXDu;
    }

    int32_t Interpreter::motionCode() const
    {
        switch (motion_) {
        case Motion::Rapid:
            return G0;
        case Motion::Feed:
            return G1;
        case Motion::Thread:
            return G33;
        case Motion::Probe:
            return G38_2 + (probeFlags_ & PROBE_AWAY ? 2 : 0) + (probeFlags_ & PROBE_NO_ERROR ? 1 : 0);
        default:
            return MOTION_CODE_NONE;
        }
    }

    const char *Interpreter::programEnd(uint32_t lineNo, StepSink &sink)
    {
        if (wcs_.active != 0 || wcs_.appliedDu[0] != wcs_.offsetDu[0][0] || wcs_.appliedDu[1] != wcs_.offsetDu[0][1]) {
            const int32_t *from = wcs_.appliedDu;
            const int32_t *to = wcs_.offsetDu[0];
            int32_t newZDu, newXDu;
            if (!fitsInt32((int64_t)zDu_ + from[0] - to[0], newZDu) || !fitsInt32((int64_t)xDu_ + from[1] - to[1], newXDu)) {
                return "value out of range";
            }
            wcs_.active = 0;
            wcs_.appliedDu[0] = to[0];
            wcs_.appliedDu[1] = to[1];
            zDu_ = newZDu;
            xDu_ = newXDu;
            Step reset{};
            reset.line = lineNo;
            reset.kind = StepKind::ResetWcs;
            reset.zDu = zDu_;
            reset.xDu = xDu_;
            sink.emit(reset);
        }
        if (mistOutput_) {
            Step off{};
            off.line = lineNo;
            off.kind = StepKind::MistOff;
            off.zDu = zDu_;
            off.xDu = xDu_;
            sink.emit(off);
        }
        motion_ = Motion::Feed;
        absolute_ = true;
        plane_ = 170;
        feedDuPerMin_ = 0;
        feedSet_ = false;
        Step end{};
        end.line = lineNo;
        end.kind = StepKind::End;
        end.zDu = zDu_;
        end.xDu = xDu_;
        sink.emit(end);
        return nullptr;
    }

    const char *Interpreter::line(const Words &words, uint32_t lineNo, StepSink &sink, WarnSink *warnings)
    {
        int g[G_GROUPS];
        int m[M_GROUPS];
        for (int &code : g) {
            code = NONE;
        }
        for (int &code : m) {
            code = NONE;
        }
        Args arg;

        for (size_t i = 0; i < words.count; i++) {
            const Word &w = words.words[i];
            int code;
            switch (w.letter) {
            case 'G':
            {
                if (!exactTenths(w.value, code)) {
                    return "unsupported command";
                }
                int group = gGroup(code);
                if (group == NONE) {
                    return "unsupported command";
                }
                if (code == G80 && g[group] != NONE) {
                    break;
                }
                if (g[group] != NONE && g[group] != G80) {
                    return "two G codes of one group";
                }
                g[group] = code;
                break;
            }
            case 'M':
            {
                if (!exactTenths(w.value, code) || code % 10) {
                    return "unsupported command";
                }
                int group = mGroup(code / 10);
                if (group == NONE) {
                    return "unsupported command";
                }
                if (m[group] != NONE) {
                    return "two M codes of one group";
                }
                m[group] = code / 10;
                break;
            }
            case 'T':
            {
                int tool;
                if (arg.at('T')) {
                    return "duplicate word";
                }
                arg.has['T' - 'A'] = true;
                if (!integerValue(w.value, tool) || tool < 0) {
                    return "bad tool number";
                }
                break;
            }
            case 'F':
            case 'K':
            case 'Z':
            case 'X':
            case 'L':
            case 'P':
            case 'Q':
            case 'S':
                if (arg.at(w.letter)) {
                    return "duplicate word";
                }
                arg.has[w.letter - 'A'] = true;
                arg.value[w.letter - 'A'] = w.value;
                break;
            default:
                return "unsupported axis";
            }
        }

        const bool hasF = arg.at('F'), hasK = arg.at('K'), hasL = arg.at('L'), hasP = arg.at('P');
        const bool hasZ = arg.at('Z'), hasX = arg.at('X');
        const bool diameter = g[GROUP_DIAMETER_MODE] == NONE ? diameter_ : g[GROUP_DIAMETER_MODE] == G7;
        const double fVal = arg.of('F'), kVal = arg.of('K'), zVal = arg.of('Z'), lVal = arg.of('L'), pVal = arg.of('P');
        const double xVal = diameter ? arg.of('X') / 2 : arg.of('X');
        const int motionG = g[GROUP_MOTION];
        const bool hasG10 = g[GROUP_NONMODAL] == G10;
        const bool hasG53 = g[GROUP_NONMODAL] == G53;
        const bool hasAxis = hasZ || hasX;

        int motionToBe = NONE;
        if (motionG != NONE) {
            if (motionG == G80) {
                if (hasAxis && !hasG10) {
                    return "axis words with G80";
                }
            } else {
                if (hasG10) {
                    return "axis words conflict";
                }
                if (!hasAxis && motionG != G0 && motionG != G1) {
                    return motionG == G33 ? "G33 requires axis move" : "G38 requires one axis";
                }
            }
            motionToBe = motionG;
        } else if (hasAxis && !hasG10) {
            if (motion_ == Motion::None) {
                return "no motion mode";
            }
            motionToBe = motionCode();
        }

        if (hasG53) {
            if (motionToBe != G0 && motionToBe != G1) {
                return "G53 requires G0 or G1";
            }
            if (g[GROUP_DISTANCE] == G91 || (g[GROUP_DISTANCE] != G90 && !absolute_)) {
                return "G53 requires G90";
            }
            if (!hasAxis) {
                return "G53 requires axis move";
            }
        }
        if (hasG10 && (!hasL || lVal != 20 || !hasP || pVal < 0 || pVal > WCS_COUNT || pVal != floor(pVal))) {
            return "only G10 L20 P0-P6";
        }

        const bool probe = isProbe(motionToBe);
        if (hasK && motionToBe != G33) {
            return "K requires G33";
        }
        if (hasL && !hasG10) {
            return "L requires G10";
        }
        if (hasP && !hasG10 && g[GROUP_CONTROL] != G64) {
            return "P requires G10 or G64";
        }
        if (arg.at('Q') && !hasG10 && g[GROUP_CONTROL] != G64) {
            return "Q requires G10 or G64";
        }
        if (motionToBe == G33) {
            if (!hasK) {
                return "G33 requires K";
            }
            if (hasF) {
                return "F with G33";
            }
        }
        if (probe && hasZ == hasX) {
            return "G38 requires one axis";
        }
        if (arg.at('S') && arg.of('S') < 0) {
            return "value out of range";
        }

        if (warnings) {
            for (size_t i = 0; i < IGNORED_G_COUNT; i++) {
                if (g[gGroup(IGNORED_G[i].code)] == IGNORED_G[i].code) {
                    warnings->warn((uint8_t)i, IGNORED_G[i].text);
                }
            }
            for (size_t i = 0; i < IGNORED_M_COUNT; i++) {
                int code = IGNORED_M[i].code;
                if (m[mGroup(code)] == code && !(code == M_MIST_ON && mistOutput_)) {
                    warnings->warn((uint8_t)(IGNORED_G_COUNT + i), IGNORED_M[i].text);
                }
            }
            if (arg.at('S')) {
                warnings->warn(WARN_S, "S ignored");
            }
            if (arg.at('T')) {
                warnings->warn(WARN_T, "T ignored");
            }
        }

        if (hasF) {
            int32_t fDu;
            if (!(fVal > 0) || !scaledValueToDu(fVal, unitScaleDu_, fDu) || fDu <= 0) {
                return "value out of range";
            }
            feedDuPerMin_ = fDu;
            feedSet_ = true;
        }

        if (mistOutput_ && (m[M_GROUP_COOLANT] == M_MIST_ON || m[M_GROUP_COOLANT] == M_MIST_OFF)) {
            Step mist{};
            mist.line = lineNo;
            mist.kind = m[M_GROUP_COOLANT] == M_MIST_ON ? StepKind::MistOn : StepKind::MistOff;
            mist.zDu = zDu_;
            mist.xDu = xDu_;
            sink.emit(mist);
        }

        if (g[GROUP_UNITS] != NONE) {
            unitScaleDu_ = g[GROUP_UNITS] == G20 ? DU_PER_INCH : DU_PER_MM;
        }
        diameter_ = diameter;
        if (g[GROUP_DISTANCE] != NONE) {
            absolute_ = g[GROUP_DISTANCE] == G90;
        }
        if (g[GROUP_PLANE] != NONE) {
            plane_ = g[GROUP_PLANE];
        }
        if (motionG != NONE) {
            motion_ = motionG == G0 ? Motion::Rapid : motionG == G1 ? Motion::Feed
                                                  : motionG == G33  ? Motion::Thread
                                                  : motionG == G80  ? Motion::None
                                                                    : Motion::Probe;
            if (motion_ == Motion::Probe) {
                probeFlags_ = probeFlagsOf(motionG);
            }
        }

        int32_t leadDu = 0;
        if (hasK && (!(kVal > 0) || !scaledValueToDu(kVal, unitScaleDu_, leadDu) || leadDu <= 0)) {
            return "value out of range";
        }

        Step step{};
        step.line = lineNo;
        uint8_t axes = (hasZ ? AXIS_Z : 0) | (hasX ? AXIS_X : 0);
        int selectWcs = g[GROUP_WCS] == NONE ? -1 : (g[GROUP_WCS] - G54) / 10;

        if (selectWcs >= 0) {
            const char *refusal = Wcs::refusal((size_t)selectWcs);
            if (refusal) {
                return refusal;
            }
            if ((size_t)selectWcs != wcs_.active) {
                const int32_t *from = wcs_.appliedDu;
                const int32_t *to = wcs_.offsetDu[selectWcs];
                int32_t newZDu, newXDu;
                if (!fitsInt32((int64_t)zDu_ + from[0] - to[0], newZDu) || !fitsInt32((int64_t)xDu_ + from[1] - to[1], newXDu)) {
                    return "value out of range";
                }
                wcs_.active = (uint8_t)selectWcs;
                wcs_.appliedDu[0] = to[0];
                wcs_.appliedDu[1] = to[1];
                zDu_ = newZDu;
                xDu_ = newXDu;
            }
            Step select{};
            select.line = lineNo;
            select.kind = StepKind::SelectWcs;
            select.zDu = zDu_;
            select.xDu = xDu_;
            select.wcs = wcs_.active;
            sink.emit(select);
        }

        if (hasG10) {
            size_t system = pVal == 0 ? wcs_.active : (size_t)pVal - 1;
            const char *refusal = Wcs::refusal(system);
            if (refusal) {
                return refusal;
            }
            if (!axes) {
                return "G10 requires axis";
            }
            int32_t newZDu = zDu_, newXDu = xDu_;
            if (hasZ && !scaledValueToDu(zVal, unitScaleDu_, newZDu)) {
                return "value out of range";
            }
            if (hasX && !scaledValueToDu(xVal, unitScaleDu_, newXDu)) {
                return "value out of range";
            }
            int32_t zOffsetDu = wcs_.offsetDu[system][0], xOffsetDu = wcs_.offsetDu[system][1];
            const int32_t *active = wcs_.appliedDu;
            if (hasZ && !fitsInt32((int64_t)zDu_ + active[0] - newZDu, zOffsetDu)) {
                return "value out of range";
            }
            if (hasX && !fitsInt32((int64_t)xDu_ + active[1] - newXDu, xOffsetDu)) {
                return "value out of range";
            }
            wcs_.offsetDu[system][0] = zOffsetDu;
            wcs_.offsetDu[system][1] = xOffsetDu;
            if (system == wcs_.active) {
                wcs_.appliedDu[0] = hasZ ? zOffsetDu : wcs_.appliedDu[0];
                wcs_.appliedDu[1] = hasX ? xOffsetDu : wcs_.appliedDu[1];
                zDu_ = newZDu;
                xDu_ = newXDu;
            }
            step.kind = StepKind::SetPosition;
            step.zDu = newZDu;
            step.xDu = newXDu;
            step.axes = axes;
            step.wcs = (uint8_t)system;
            sink.emit(step);
        } else if (probe) {
            if (!feedSet_) {
                return "no feed rate";
            }
            int32_t newZDu = zDu_, newXDu = xDu_;
            if (hasZ && !axisTargetDu(zVal, zDu_, absolute_, unitScaleDu_, newZDu)) {
                return "value out of range";
            }
            if (hasX && !axisTargetDu(xVal, xDu_, absolute_, unitScaleDu_, newXDu)) {
                return "value out of range";
            }
            if (newZDu == zDu_ && newXDu == xDu_) {
                return "G38 requires axis move";
            }
            zDu_ = newZDu;
            xDu_ = newXDu;
            step.kind = StepKind::Probe;
            step.zDu = zDu_;
            step.xDu = xDu_;
            step.feed = feedDuPerMin_;
            step.probe = probeFlagsOf(motionToBe);
            sink.emit(step);
        } else if (axes) {
            int32_t newZDu = zDu_, newXDu = xDu_;
            int32_t zShiftDu = hasG53 ? wcs_.appliedDu[0] : 0;
            int32_t xShiftDu = hasG53 ? wcs_.appliedDu[1] : 0;
            if (hasZ && !axisTargetDu(zVal, zDu_, absolute_, unitScaleDu_, newZDu, zShiftDu)) {
                return "value out of range";
            }
            if (hasX && !axisTargetDu(xVal, xDu_, absolute_, unitScaleDu_, newXDu, xShiftDu)) {
                return "value out of range";
            }

            if (newZDu != zDu_ || newXDu != xDu_) {
                step.zDu = newZDu;
                step.xDu = newXDu;
                if (motion_ == Motion::Rapid) {
                    step.kind = StepKind::Rapid;
                    step.feed = 0;
                } else if (motion_ == Motion::Feed) {
                    if (!feedSet_) {
                        return "no feed rate";
                    }
                    step.kind = StepKind::Feed;
                    step.feed = feedDuPerMin_;
                } else {
                    step.kind = StepKind::Thread;
                    step.feed = leadDu;
                }
                zDu_ = newZDu;
                xDu_ = newXDu;
                sink.emit(step);
            } else if (motion_ == Motion::Thread) {
                return "G33 requires axis move";
            }
        }

        int stop = m[M_GROUP_STOP];
        if (stop == 2 || stop == 30) {
            return programEnd(lineNo, sink);
        }
        if (stop != NONE) {
            Step pause{};
            pause.line = lineNo;
            pause.zDu = zDu_;
            pause.xDu = xDu_;
            pause.kind = stop == 0 ? StepKind::Pause : StepKind::OptionalPause;
            sink.emit(pause);
        }

        return nullptr;
    }
}
