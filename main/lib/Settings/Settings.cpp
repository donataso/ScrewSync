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
#include "Settings.hpp"
#include "SettingsFields.hpp"
#include "PersistBlob.hpp"
#include "Events.hpp"
#include "Pendant.hpp"
#include "Pins.hpp"

#include <stdio.h>
#include <string.h>
#include <zephyr/data/json.h>
#include <zephyr/sys/util.h>

namespace
{
    constexpr const char *NVS_NS = "settings";

    using Settings::Field;
    using Settings::FieldType;
    using Settings::g_active;

    int64_t g_loadedMask = 0;

    constexpr const char *VERSION_KEY = "configVersion";
    constexpr const char *PPR_FIELDS[] = {"handwheelPprZ", "handwheelPprX"};

    struct Switch
    {
        const char *name;
        bool Settings::Conf::*value;
    };

    constexpr Switch SWITCHES[] = {
        {"xMotorEnabled", &Settings::Conf::xMotorEnabled},
        {"homingEnabled", &Settings::Conf::homingEnabled},
        {"probeEnabled", &Settings::Conf::probeEnabled},
        {"pendantEnabled", &Settings::Conf::pendantEnabled},
    };

    size_t switchIndex(size_t n)
    {
        return (size_t)(Settings::findField(SWITCHES[n].name) - Settings::FIELDS);
    }

    bool switchDefault(size_t n, const Settings::Wired &wired)
    {
        const bool defaults[] = {true, wired.homing, wired.probe, wired.pendant};
        static_assert(ARRAY_SIZE(defaults) == ARRAY_SIZE(SWITCHES), "one default per switch");
        return defaults[n];
    }

    bool loadKey(const char *key, const Field &f)
    {
        void *ptr = Settings::fieldPtr(f, g_active);
        switch (f.type) {
        case FieldType::I32:
        {
            int32_t v;
            if (PersistBlob::load(NVS_NS, key, &v, sizeof(v)) == sizeof(v)) {
                *(int32_t *)ptr = v;
                return true;
            }
            break;
        }
        case FieldType::Bool:
        {
            uint8_t v;
            if (PersistBlob::load(NVS_NS, key, &v, sizeof(v)) == sizeof(v)) {
                *(bool *)ptr = v != 0;
                return true;
            }
            break;
        }
        case FieldType::Float:
        {
            float v;
            if (PersistBlob::load(NVS_NS, key, &v, sizeof(v)) == sizeof(v)) {
                *(float *)ptr = v;
                return true;
            }
            break;
        }
        }
        return false;
    }

    bool saveField(const Field &f)
    {
        void *ptr = Settings::fieldPtr(f, g_active);
        switch (f.type) {
        case FieldType::I32:
            return PersistBlob::save(NVS_NS, f.name, ptr, sizeof(int32_t));
        case FieldType::Bool:
        {
            uint8_t v = *(bool *)ptr ? 1 : 0;
            return PersistBlob::save(NVS_NS, f.name, &v, sizeof(v));
        }
        case FieldType::Float:
            return PersistBlob::save(NVS_NS, f.name, ptr, sizeof(float));
        }
        return false;
    }

    bool loadField(const Field &f)
    {
        if (loadKey(f.name, f)) {
            return true;
        }
        const char *old;
        for (size_t i = 0; (old = Settings::oldName(f, i)); i++) {
            if (loadKey(old, f)) {
                Settings::convertLegacy(f, g_active);
                saveField(f);
                return true;
            }
        }
        return false;
    }

    void applyChanged()
    {
        Settings::deriveSteps(g_active);
        Pins::clearDisabledFeatures();
        Pendant::clearDisabledFeatures();
        Events::SettingsChanged msg = {};
        Events::publish(&SETTINGS_CHAN, &msg);
    }

    void migrateStored()
    {
        int32_t version = 0;
        PersistBlob::load(NVS_NS, VERSION_KEY, &version, sizeof(version));
        if (version >= Settings::CONFIG_VERSION) {
            return;
        }
        Settings::Conf before = g_active;
        Settings::migrate(g_active, g_loadedMask, version);
        for (const Field &f : Settings::FIELDS) {
            if (memcmp(Settings::fieldPtr(f, before), Settings::fieldPtr(f, g_active), Settings::fieldSize(f)) != 0) {
                saveField(f);
            }
        }
        PersistBlob::save(NVS_NS, VERSION_KEY, &Settings::CONFIG_VERSION, sizeof(Settings::CONFIG_VERSION));
    }
}

namespace Settings
{
    Conf g_active;

    void load()
    {
        g_loadedMask = 0;
        for (size_t i = 0; i < CONF_JSON_FIELDS; i++) {
            if (loadField(FIELDS[i])) {
                g_loadedMask |= (int64_t)BIT64(i);
            }
        }
        migrateStored();
        deriveSteps(g_active);
    }

    void applyFeatureDefaults(Conf &conf, int64_t mask, const Wired &wired)
    {
        for (size_t n = 0; n < ARRAY_SIZE(SWITCHES); n++) {
            if (!(mask & (int64_t)BIT64(switchIndex(n)))) {
                conf.*SWITCHES[n].value = switchDefault(n, wired);
            }
        }
    }

    void resetFeatures(Conf &conf, const Wired &wired)
    {
        applyFeatureDefaults(conf, 0, wired);
    }

    void applyLoadedFeatureDefaults(const Wired &wired)
    {
        applyFeatureDefaults(g_active, g_loadedMask, wired);
        for (size_t n = 0; n < ARRAY_SIZE(SWITCHES); n++) {
            if (!(g_loadedMask & (int64_t)BIT64(switchIndex(n)))) {
                saveField(FIELDS[switchIndex(n)]);
            }
        }
    }

    bool save()
    {
        bool ok = true;
        for (const Field &f : FIELDS) {
            ok = saveField(f) && ok;
        }
        applyChanged();
        return ok;
    }

    bool setByName(const char *name, const char *value, char *out, size_t outMax)
    {
        const Field *f = findField(name);
        if (!f) {
            snprintf(out, outMax, "unknown field '%s'", name);
            return false;
        }
        if (!parseField(*f, value, g_active, out, outMax)) {
            return false;
        }
        bool ok = saveField(*f);
        applyChanged();
        return ok;
    }

    void migrate(Conf &conf, int64_t mask, int32_t fromVersion)
    {
        if (fromVersion < 1) {
            // Handwheel PPR was counts per turn, twice the pulses.
            for (const char *name : PPR_FIELDS) {
                const Field *f = findField(name);
                if (mask & (int64_t)BIT64(f - FIELDS)) {
                    auto *ppr = (float *)fieldPtr(*f, conf);
                    *ppr = MAX(*ppr / 2, (float)f->min);
                }
            }
        }
    }

    void formatAll(char *out, size_t outMax)
    {
        formatAll(g_active, out, outMax);
    }

    void writeAll(void (*write)(const char *text, void *ctx), void *ctx)
    {
        writeAll(g_active, write, ctx);
    }

    bool replace(const Conf &conf)
    {
        g_active = conf;
        return save();
    }

    bool setAllFromJson(const char *json, size_t len, char *out, size_t outMax)
    {
        constexpr size_t BUF = 256;
        if (len >= BUF) {
            snprintf(out, outMax, "json too long");
            return false;
        }
        char buf[BUF];
        memcpy(buf, json, len);
        buf[len] = '\0';

        Conf temp = g_active;
        int64_t mask = parseJson(buf, len, temp);
        if (mask < 0) {
            snprintf(out, outMax, "invalid json");
            return false;
        }
        if (!validate(temp, out, outMax)) {
            return false;
        }
        for (size_t i = 0; i < CONF_JSON_FIELDS; i++) {
            if (mask & BIT64(i)) {
                const Field &f = FIELDS[i];
                memcpy(fieldPtr(f, g_active), fieldPtr(f, temp), fieldSize(f));
                saveField(f);
            }
        }
        applyChanged();
        return true;
    }
}
