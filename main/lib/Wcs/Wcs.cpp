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
#include "Wcs.hpp"
#include "HomeInput.hpp"
#include "Machine.hpp"
#include "PersistBlob.hpp"
#include <string.h>
#include <zephyr/kernel.h>

namespace
{
    constexpr size_t AXES = 2;
    constexpr const char *NVS_NS = "wcs";
    constexpr const char *NVS_KEY = "offsets";

    struct k_spinlock g_lock;
    int64_t g_offsets[Wcs::COUNT][AXES];
    int64_t g_applied[AXES];
    size_t g_active = 0;
    bool g_dirty = false;
}

namespace Wcs
{
    void begin()
    {
        if (!HomeInput::sensors()) {
            return;
        }
        int64_t loaded[COUNT][AXES];
        if (PersistBlob::load(NVS_NS, NVS_KEY, loaded, sizeof(loaded)) == sizeof(loaded)) {
            memcpy(g_offsets, loaded, sizeof(loaded));
        }
        memcpy(g_applied, g_offsets[0], sizeof(g_applied));
    }

    size_t active()
    {
        return g_active;
    }

    int64_t offset(size_t index, Stepper::Axis axis)
    {
        k_spinlock_key_t key = k_spin_lock(&g_lock);
        int64_t du = index == g_active ? g_applied[(size_t)axis] : g_offsets[index][(size_t)axis];
        k_spin_unlock(&g_lock, key);
        return du;
    }

    int64_t stored(size_t index, Stepper::Axis axis)
    {
        k_spinlock_key_t key = k_spin_lock(&g_lock);
        int64_t du = g_offsets[index][(size_t)axis];
        k_spin_unlock(&g_lock, key);
        return du;
    }

    const char *setStored(size_t index, Stepper::Axis axis, int64_t du)
    {
        const char *reason = refusal(index, HomeInput::sensors());
        if (!reason) {
            k_spinlock_key_t key = k_spin_lock(&g_lock);
            g_offsets[index][(size_t)axis] = du;
            g_dirty = true;
            k_spin_unlock(&g_lock, key);
        }
        return reason;
    }

    void flush()
    {
        int64_t copy[COUNT][AXES];
        k_spinlock_key_t key = k_spin_lock(&g_lock);
        bool dirty = g_dirty;
        g_dirty = false;
        memcpy(copy, g_offsets, sizeof(copy));
        k_spin_unlock(&g_lock, key);
        if (dirty && HomeInput::sensors()) {
            PersistBlob::save(NVS_NS, NVS_KEY, copy, sizeof(copy));
        }
    }

    const char *select(size_t index)
    {
        const char *reason = refusal(index, HomeInput::sensors());
        if (!reason && index != g_active) {
            k_spinlock_key_t key = k_spin_lock(&g_lock);
            g_active = index;
            memcpy(g_applied, g_offsets[index], sizeof(g_applied));
            k_spin_unlock(&g_lock, key);
        }
        return reason;
    }

    void reset()
    {
        k_spinlock_key_t key = k_spin_lock(&g_lock);
        g_active = 0;
        memcpy(g_applied, g_offsets[0], sizeof(g_applied));
        k_spin_unlock(&g_lock, key);
    }

    int64_t position(Stepper::Axis axis)
    {
        return Machine::position(axis) - offset(active(), axis);
    }

    int64_t toMachine(Stepper::Axis axis, int64_t workDu)
    {
        return workDu + offset(active(), axis);
    }

    const char *setPosition(size_t index, Stepper::Axis axis, int64_t workDu)
    {
        const char *reason = refusal(index, HomeInput::sensors());
        if (reason) {
            return reason;
        }
        k_spinlock_key_t key = k_spin_lock(&g_lock);
        int64_t offset = Machine::position(axis) - workDu;
        g_offsets[index][(size_t)axis] = offset;
        if (index == g_active) {
            g_applied[(size_t)axis] = offset;
        }
        g_dirty = true;
        k_spin_unlock(&g_lock, key);
        return nullptr;
    }
}
