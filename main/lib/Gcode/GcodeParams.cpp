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
#include "GcodeParams.hpp"
#include <string.h>

namespace
{
    constexpr uint8_t GLOBAL = 0xFF;
}

namespace Gcode
{
    void Params::clear()
    {
        memset(locals_, 0, sizeof(locals_));
        memset(probe_, 0, sizeof(probe_));
        probeMotor_ = 0;
        returnValue_ = 0;
        valueReturned_ = false;
        namedCount_ = 0;
        depth_ = 0;
    }

    void Params::resetCalls()
    {
        while (depth_) {
            leave();
        }
    }

    bool Params::enter(const double *args, size_t count)
    {
        if (depth_ >= CALL_DEPTH) {
            return false;
        }
        depth_++;
        for (size_t i = 0; i < LOCAL_COUNT; i++) {
            locals_[depth_][i] = i < count ? args[i] : 0;
        }
        return true;
    }

    void Params::leave()
    {
        if (!depth_) {
            return;
        }
        size_t kept = 0;
        for (size_t i = 0; i < namedCount_; i++) {
            if (named_[i].level != depth_) {
                named_[kept++] = named_[i];
            }
        }
        namedCount_ = kept;
        depth_--;
    }

    uint8_t Params::levelOf(const char *name) const
    {
        return name[0] == '_' ? GLOBAL : depth_;
    }

    Params::Named *Params::find(const char *name, uint8_t level)
    {
        for (size_t i = 0; i < namedCount_; i++) {
            if (named_[i].level == level && !strcmp(named_[i].name, name)) {
                return &named_[i];
            }
        }
        return nullptr;
    }

    const Params::Named *Params::find(const char *name, uint8_t level) const
    {
        return const_cast<Params *>(this)->find(name, level);
    }

    const char *Params::numbered(int32_t n, double &value) const
    {
        if (n >= 1 && n <= (int32_t)LOCAL_COUNT) {
            value = locals_[depth_][n - 1];
            return nullptr;
        }
        if (n >= PROBE_FIRST && n <= PROBE_LAST) {
            value = probe_[n - PROBE_FIRST];
            return nullptr;
        }
        return "unsupported parameter";
    }

    const char *Params::setNumbered(int32_t n, double value)
    {
        if (n >= 1 && n <= (int32_t)LOCAL_COUNT) {
            locals_[depth_][n - 1] = value;
            return nullptr;
        }
        if (n >= PROBE_FIRST && n <= PROBE_LAST) {
            return "read-only parameter";
        }
        return "unsupported parameter";
    }

    bool Params::named(const char *name, double &value) const
    {
        if (!strcmp(name, PROBE_MOTOR)) {
            value = probeMotor_;
            return true;
        }
        if (!strcmp(name, RETURN_VALUE)) {
            value = returnValue_;
            return true;
        }
        if (!strcmp(name, RETURN_RETURNED)) {
            value = valueReturned_;
            return true;
        }
        const Named *e = find(name, levelOf(name));
        if (e) {
            value = e->value;
        }
        return e != nullptr;
    }

    const char *Params::setNamed(const char *name, double value)
    {
        if (!strcmp(name, PROBE_MOTOR) || !strcmp(name, RETURN_VALUE) || !strcmp(name, RETURN_RETURNED)) {
            return "read-only parameter";
        }
        uint8_t level = levelOf(name);
        Named *e = find(name, level);
        if (!e) {
            if (namedCount_ >= NAMED_MAX) {
                return "too many parameters";
            }
            e = &named_[namedCount_++];
            strncpy(e->name, name, LABEL_MAX);
            e->name[LABEL_MAX] = '\0';
            e->level = level;
        }
        e->value = value;
        return nullptr;
    }

    void Params::setReturn(double value, bool returned)
    {
        returnValue_ = value;
        valueReturned_ = returned;
    }

    void Params::setProbe(double zValue, double xValue, bool found, double motor)
    {
        probeMotor_ = motor;
        memset(probe_, 0, sizeof(probe_));
        probe_[5061 - PROBE_FIRST] = xValue;
        probe_[5063 - PROBE_FIRST] = zValue;
        probe_[5070 - PROBE_FIRST] = found ? 1 : 0;
    }
}
