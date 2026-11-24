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
#include <math.h>
#include <string.h>

namespace
{
    constexpr uint8_t GLOBAL = 0xFF;
    constexpr int32_t WCS_FIRST = 5221;
    constexpr int32_t WCS_STRIDE = 20;
    constexpr int32_t WCS_Z_OFFSET = 2;
    constexpr const char *RANGE = "parameter number out of range";

    bool inRange(int32_t n, int32_t first, int32_t last)
    {
        return n >= first && n <= last;
    }
}

namespace Gcode
{
    bool isReadOnlyNumber(int32_t n)
    {
        return inRange(n, 5021, 5029) || inRange(n, 5400, 5413) || inRange(n, 5420, 5428);
    }

    bool wcsNumber(int32_t n, size_t &system, uint8_t &axis)
    {
        int32_t offset = n - WCS_FIRST;
        if (offset < 0 || offset >= (int32_t)WCS_COUNT * WCS_STRIDE) {
            return false;
        }
        int32_t inSystem = offset % WCS_STRIDE;
        if (inSystem != 0 && inSystem != WCS_Z_OFFSET) {
            return false;
        }
        system = (size_t)(offset / WCS_STRIDE);
        axis = inSystem == 0 ? AXIS_X : AXIS_Z;
        return true;
    }

    int32_t persistentNumber(size_t index)
    {
        if (index < 9) {
            return 5161 + (int32_t)index;
        }
        if (index < 18) {
            return 5181 + (int32_t)index - 9;
        }
        if (index < 29) {
            return 5210 + (int32_t)index - 18;
        }
        size_t k = index - 29;
        return WCS_FIRST + WCS_STRIDE * (int32_t)(k / 10) + (int32_t)(k % 10);
    }

    bool isPersistentNumber(int32_t n)
    {
        if (inRange(n, 5161, 5169) || inRange(n, 5181, 5189) || inRange(n, 5210, 5220)) {
            return true;
        }
        int32_t offset = n - WCS_FIRST;
        return offset >= 0 && offset < 9 * WCS_STRIDE && offset % WCS_STRIDE < 10;
    }

    void Params::savePersistent(double *out) const
    {
        for (size_t i = 0; i < PERSIST_COUNT; i++) {
            int32_t n = persistentNumber(i);
            size_t system;
            uint8_t axis;
            out[i] = cells_ && !wcsNumber(n, system, axis) ? cells_[n - CELL_FIRST] : 0;
        }
    }

    void Params::loadPersistent(const double *in)
    {
        for (size_t i = 0; cells_ && i < PERSIST_COUNT; i++) {
            int32_t n = persistentNumber(i);
            size_t system;
            uint8_t axis;
            if (!wcsNumber(n, system, axis)) {
                cells_[n - CELL_FIRST] = in[i];
            }
        }
    }

    void Params::resetCells()
    {
        overlayCount_ = 0;
        persistentDirty_ = false;
        if (cells_) {
            memset(cells_, 0, CELL_COUNT * sizeof(double));
            cells_[DEBUG_NUMBER - CELL_FIRST] = 1;
        }
    }

    void Params::attach(double *cells)
    {
        cells_ = cells;
        resetCells();
    }

    bool Params::takePersistentDirty()
    {
        bool dirty = persistentDirty_;
        persistentDirty_ = false;
        return dirty;
    }

    Params::Overlay *Params::findOverlay(int32_t n)
    {
        for (size_t i = 0; i < overlayCount_; i++) {
            if (overlay_[i].number == n) {
                return &overlay_[i];
            }
        }
        return nullptr;
    }

    const Params::Overlay *Params::findOverlay(int32_t n) const
    {
        return const_cast<Params *>(this)->findOverlay(n);
    }

    void Params::clear()
    {
        memset(locals_, 0, sizeof(locals_));
        resetCells();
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

    const char *Params::numbered(int32_t n, double &value, bool &known) const
    {
        known = true;
        value = 0;
        if (n < 1 || n > NUMBER_MAX) {
            return RANGE;
        }
        if (n <= (int32_t)LOCAL_COUNT) {
            value = locals_[depth_][n - 1];
            return nullptr;
        }
        if (isReadOnlyNumber(n)) {
            return nullptr;
        }
        if (cells_) {
            value = cells_[n - CELL_FIRST];
            return nullptr;
        }
        const Overlay *o = findOverlay(n);
        known = o != nullptr;
        value = o ? o->value : 0;
        return nullptr;
    }

    const char *Params::setNumbered(int32_t n, double value, bool &known)
    {
        known = true;
        if (n < 1 || n > NUMBER_MAX) {
            return RANGE;
        }
        if (isReadOnlyNumber(n)) {
            return "read-only parameter";
        }
        if (n <= (int32_t)LOCAL_COUNT) {
            locals_[depth_][n - 1] = value;
            return nullptr;
        }
        if (cells_) {
            cells_[n - CELL_FIRST] = value;
            persistentDirty_ = persistentDirty_ || isPersistentNumber(n);
            return nullptr;
        }
        Overlay *o = findOverlay(n);
        if (!o && overlayCount_ < OVERLAY_MAX) {
            o = &overlay_[overlayCount_++];
            o->number = n;
        }
        known = o != nullptr;
        if (o) {
            o->value = value;
        }
        return nullptr;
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
        if (isPredefinedName(name)) {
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
        if (!cells_) {
            return;
        }
        double *probe = cells_ + (PROBE_FIRST - CELL_FIRST);
        memset(probe, 0, (PROBE_LAST - PROBE_FIRST + 1) * sizeof(double));
        probe[5061 - PROBE_FIRST] = xValue;
        probe[5063 - PROBE_FIRST] = zValue;
        probe[5070 - PROBE_FIRST] = found ? 1 : 0;
    }
}
