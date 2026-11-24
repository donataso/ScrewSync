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
}

namespace Gcode
{
    double Interpreter::storedOffset(size_t system, uint8_t axis) const
    {
        return (double)wcs_.offsetDu[system][axis == AXIS_Z ? 0 : 1] / DU_PER_MM;
    }

    const char *Interpreter::setStoredOffset(size_t system, uint8_t axis, double value)
    {
        const char *refusal = Wcs::refusal(system, wcs_.sensors);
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

    void Interpreter::begin(int32_t startZDu, int32_t startXDu, Motion motion)
    {
        motion_ = motion;
        absolute_ = true;
        unitScaleDu_ = DU_PER_MM;
        feedDuPerMin_ = 0;
        feedSet_ = false;
        plane_ = 170;
        zDu_ = startZDu;
        xDu_ = startXDu;
    }

    const char *Interpreter::line(const Words &words, uint32_t lineNo, StepSink &sink)
    {
        bool hasF = false, hasK = false, hasZ = false, hasX = false, hasM = false, hasG33 = false;
        bool hasMotionG = false, hasG10 = false, hasL = false, hasP = false;
        bool hasProbe = false, hasG53 = false;
        int selectWcs = -1;
        uint8_t probeFlags = 0;
        double fVal = 0, kVal = 0, zVal = 0, xVal = 0, lVal = 0, pVal = 0;
        StepKind mKind = StepKind::Pause;

        for (size_t i = 0; i < words.count; i++) {
            const Word &w = words.words[i];
            int code;
            switch (w.letter) {
            case 'G':
                if (!exactTenths(w.value, code)) {
                    return "unsupported command";
                }
                switch (code) {
                case 0:
                    if (hasMotionG) {
                        return "two motion commands";
                    }
                    motion_ = Motion::Rapid;
                    hasMotionG = true;
                    break;
                case 10:
                    if (hasMotionG) {
                        return "two motion commands";
                    }
                    motion_ = Motion::Feed;
                    hasMotionG = true;
                    break;
                case 330:
                    if (hasMotionG) {
                        return "two motion commands";
                    }
                    motion_ = Motion::Thread;
                    hasMotionG = true;
                    hasG33 = true;
                    break;
                case 382:
                case 383:
                case 384:
                case 385:
                    if (hasMotionG) {
                        return "two motion commands";
                    }
                    hasMotionG = true;
                    hasProbe = true;
                    probeFlags = (code >= 384 ? PROBE_AWAY : 0) | (code % 2 ? PROBE_NO_ERROR : 0);
                    break;
                case 100:
                    hasG10 = true;
                    break;
                case 70:
                    return "G7 not supported, X is radius";
                case 200:
                    unitScaleDu_ = DU_PER_INCH;
                    break;
                case 210:
                    unitScaleDu_ = DU_PER_MM;
                    break;
                case 900:
                    absolute_ = true;
                    break;
                case 910:
                    absolute_ = false;
                    break;
                case 180:
                    plane_ = 180;
                    break;
                case 940:
                case 80:
                    break;
                case 530:
                    hasG53 = true;
                    break;
                case 540:
                case 550:
                case 560:
                case 570:
                case 580:
                case 590:
                    if (selectWcs >= 0) {
                        return "two coordinate systems";
                    }
                    selectWcs = (code - 540) / 10;
                    break;
                default:
                    return "unsupported command";
                }
                break;
            case 'M':
                if (!exactTenths(w.value, code)) {
                    return "unsupported command";
                }
                switch (code) {
                case 0:
                    mKind = StepKind::Pause;
                    hasM = true;
                    break;
                case 10:
                    mKind = StepKind::OptionalPause;
                    hasM = true;
                    break;
                case 20:
                case 300:
                    mKind = StepKind::End;
                    hasM = true;
                    break;
                default:
                    return "unsupported command";
                }
                break;
            case 'T':
                break;
            case 'F':
            case 'K':
            case 'Z':
            case 'X':
            case 'L':
            case 'P':
            {
                bool &has = w.letter == 'F'   ? hasF
                            : w.letter == 'K' ? hasK
                            : w.letter == 'Z' ? hasZ
                            : w.letter == 'X' ? hasX
                            : w.letter == 'L' ? hasL
                                              : hasP;
                double &val = w.letter == 'F'   ? fVal
                              : w.letter == 'K' ? kVal
                              : w.letter == 'Z' ? zVal
                              : w.letter == 'X' ? xVal
                              : w.letter == 'L' ? lVal
                                                : pVal;
                if (has) {
                    return "duplicate word";
                }
                has = true;
                val = w.value;
                break;
            }
            default:
                return "unsupported axis";
            }
        }

        if ((hasL || hasP) && !hasG10) {
            return "L/P requires G10";
        }
        if (hasG10 && hasMotionG) {
            return "axis words conflict";
        }
        if (hasG33 && !hasZ && !hasX) {
            return "G33 requires axis move";
        }
        if (hasProbe && hasZ == hasX) {
            return "G38 requires one axis";
        }
        if (hasK && (motion_ != Motion::Thread || hasG10 || hasProbe)) {
            return "K requires G33";
        }

        if (hasG53 && (hasG10 || hasProbe || hasG33 || motion_ == Motion::None)) {
            return "G53 requires G0 or G1";
        }
        if (hasG53 && !absolute_) {
            return "G53 requires G90";
        }
        if (hasG53 && !hasZ && !hasX) {
            return "G53 requires axis move";
        }

        if (hasF) {
            int32_t fDu;
            if (!(fVal > 0) || !scaledValueToDu(fVal, unitScaleDu_, fDu) || fDu <= 0) {
                return "value out of range";
            }
            feedDuPerMin_ = fDu;
            feedSet_ = true;
        }

        int32_t leadDu = 0;
        if (hasK && (!(kVal > 0) || !scaledValueToDu(kVal, unitScaleDu_, leadDu) || leadDu <= 0)) {
            return "value out of range";
        }

        Step step{};
        step.line = lineNo;
        uint8_t axes = (hasZ ? AXIS_Z : 0) | (hasX ? AXIS_X : 0);

        if (selectWcs >= 0) {
            const char *refusal = Wcs::refusal((size_t)selectWcs, wcs_.sensors);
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
            if (!hasL || lVal != 20 || !hasP || pVal < 0 || pVal > WCS_COUNT || pVal != floor(pVal)) {
                return "only G10 L20 P0-P6";
            }
            size_t system = pVal == 0 ? wcs_.active : (size_t)pVal - 1;
            const char *refusal = Wcs::refusal(system, wcs_.sensors);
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
        } else if (hasProbe) {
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
            step.probe = probeFlags;
            sink.emit(step);
        } else if (axes) {
            if (motion_ == Motion::None) {
                return "no motion mode";
            }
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
                    if (!hasK) {
                        return "G33 requires K";
                    }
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

        if (hasM) {
            Step m{};
            m.line = lineNo;
            m.zDu = zDu_;
            m.xDu = xDu_;
            m.kind = mKind;
            sink.emit(m);
        }

        return nullptr;
    }
}
