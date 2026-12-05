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
#include "Backup.hpp"
#include "GcodeStore.hpp"
#include "Homing.hpp"
#include "JsonSpan.hpp"
#include "Motion.hpp"
#include "Mode.hpp"
#include "Pendant.hpp"
#include "Pins.hpp"
#include "RunSettings.hpp"
#include "Settings.hpp"
#include "SettingsFields.hpp"
#include "ThreadStore.hpp"
#include <stdio.h>
#include <string.h>
#include <zephyr/data/json.h>
#include <zephyr/sys/util.h>

#ifdef CONFIG_ESP_SPIRAM
#define EXT_RAM_BSS __attribute__((section(".ext_ram.bss")))
#else
#define EXT_RAM_BSS
#endif

namespace
{
    constexpr size_t PARAMS_MAX = 256;

    struct ModeJson
    {
        const char *mode;
        const char *params;
    };

    struct RunJson
    {
        const char *units;
        int32_t jogStepDu;
        const char *mode;
        ModeJson modes[Mode::COUNT];
        size_t modeCount;
    };

    struct Doc
    {
        Settings::Conf settings;
        RunJson run;
        ThreadStore::JsonTable threads;
        int32_t configVersion;
    };

    // Raw storage: Conf's member initializers would make Doc a static constructor in PSRAM.
    alignas(Doc) uint8_t g_docStorage[sizeof(Doc)] EXT_RAM_BSS;
    Doc &g_doc = *reinterpret_cast<Doc *>(g_docStorage);
    ThreadTable::Table g_table EXT_RAM_BSS;
    char g_params[Mode::COUNT][PARAMS_MAX] EXT_RAM_BSS;
    PinMap::Map g_pins EXT_RAM_BSS;
    PendantMap::Store g_pendant;

    const struct json_obj_descr MODE_DESCR[] = {
        JSON_OBJ_DESCR_PRIM(ModeJson, mode, JSON_TOK_STRING),
        JSON_OBJ_DESCR_PRIM(ModeJson, params, JSON_TOK_STRING),
    };

    const struct json_obj_descr RUN_DESCR[] = {
        JSON_OBJ_DESCR_PRIM(RunJson, units, JSON_TOK_STRING),
        JSON_OBJ_DESCR_PRIM(RunJson, jogStepDu, JSON_TOK_NUMBER),
        JSON_OBJ_DESCR_PRIM(RunJson, mode, JSON_TOK_STRING),
        JSON_OBJ_DESCR_OBJ_ARRAY(RunJson, modes, Mode::COUNT, modeCount, MODE_DESCR, ARRAY_SIZE(MODE_DESCR)),
    };

    const struct json_obj_descr DOC_DESCR[] = {
        JSON_OBJ_DESCR_OBJECT(Doc, settings, Settings::CONF_JSON_DESCR),
        JSON_OBJ_DESCR_OBJECT(Doc, run, RUN_DESCR),
        JSON_OBJ_DESCR_OBJECT(Doc, threads, ThreadStore::JSON_TABLE_DESCR),
        JSON_OBJ_DESCR_PRIM(Doc, configVersion, JSON_TOK_NUMBER),
    };

    // Zephyr's obj_parse truncates a nested object's field mask to int, so
    // settings (over 31 fields) fails nested and is parsed on its own.
    const struct json_obj_descr PARSE_DESCR[] = {
        JSON_OBJ_DESCR_OBJECT(Doc, run, RUN_DESCR),
        JSON_OBJ_DESCR_OBJECT(Doc, threads, ThreadStore::JSON_TABLE_DESCR),
        JSON_OBJ_DESCR_PRIM(Doc, configVersion, JSON_TOK_NUMBER),
    };

    // Replaces the closing brace of out with ,"key":<doc>}. -1 if it does not fit.
    int appendDoc(char *out, size_t outMax, size_t len, const char *key, int (*toJson)(char *, size_t))
    {
        int keyLen = snprintf(out + len - 1, outMax - len + 1, ",\"%s\":", key);
        if (keyLen < 0 || len - 1 + (size_t)keyLen + 2 >= outMax) {
            return -1;
        }
        len += (size_t)keyLen - 1;
        int docLen = toJson(out + len, outMax - len - 1);
        if (docLen < 0) {
            return -1;
        }
        len += (size_t)docLen;
        out[len++] = '}';
        out[len] = '\0';
        return (int)len;
    }

    void currentRun(RunJson &run)
    {
        run.units = RunSettings::unitsName();
        run.jogStepDu = RunSettings::jogStepDu();
        run.mode = Mode::name(Mode::current());
        run.modeCount = 0;
    }

    const char *checkRun(const RunJson &run, RunSettings::Units &units, Mode::Id &mode)
    {
        static char reason[64];
        if (!run.units || !RunSettings::parseUnits(run.units, units)) {
            return "run: bad units";
        }
        if (!RunSettings::jogStepValid(run.jogStepDu)) {
            return "run: bad jogStepDu";
        }
        if (!run.mode || !Mode::parse(run.mode, mode)) {
            return "run: bad mode";
        }
        for (size_t i = 0; i < run.modeCount; i++) {
            const ModeJson &m = run.modes[i];
            Mode::Id id;
            if (!m.mode || !m.params || !Mode::parse(m.mode, id)) {
                return "run: bad modes entry";
            }
            const char *refusal = Mode::loadParams(id, m.params, false);
            if (refusal) {
                snprintf(reason, sizeof(reason), "%s: %s", m.mode, refusal);
                return reason;
            }
        }
        return nullptr;
    }

    void applyRun(const RunJson &run, RunSettings::Units units, Mode::Id mode)
    {
        RunSettings::setUnits(units);
        RunSettings::setJogStepDu(run.jogStepDu);
        for (size_t i = 0; i < run.modeCount; i++) {
            Mode::Id id;
            Mode::parse(run.modes[i].mode, id);
            Mode::loadParams(id, run.modes[i].params, true);
        }
        Mode::select(mode);
    }
}

namespace Backup
{
    int toJson(char *out, size_t outMax)
    {
        g_doc.settings = Settings::g_active;
        g_doc.configVersion = Settings::CONFIG_VERSION;
        currentRun(g_doc.run);
        for (size_t i = 0; i < Mode::COUNT; i++) {
            if (Mode::describe((Mode::Id)i, g_params[i], PARAMS_MAX)) {
                g_doc.run.modes[g_doc.run.modeCount++] = {Mode::name((Mode::Id)i), g_params[i]};
            }
        }
        ThreadStore::snapshot(g_table);
        ThreadStore::toJson(g_table, g_doc.threads);
        int rc = json_obj_encode_buf(DOC_DESCR, ARRAY_SIZE(DOC_DESCR), &g_doc, out, outMax);
        if (rc != 0) {
            return -1;
        }
        // Spliced in: these documents have their own encoders.
        int len = appendDoc(out, outMax, strlen(out), "pins", Pins::toJson);
        return len < 0 ? -1 : appendDoc(out, outMax, (size_t)len, "pendant", Pendant::backupJson);
    }

    const char *fromJson(char *json, size_t len)
    {
        if (!Motion::configurable()) {
            return "machine not idle";
        }
        g_doc.settings = Settings::g_active;
        currentRun(g_doc.run);
        memset(&g_doc.threads, 0, sizeof(g_doc.threads));
        g_doc.configVersion = 0;
        char *pinsJson;
        size_t pinsLen;
        bool hasPins = JsonSpan::findObject(json, len, "pins", pinsJson, pinsLen);
        char *pendantJson;
        size_t pendantLen;
        bool hasPendant = JsonSpan::findObject(json, len, "pendant", pendantJson, pendantLen);
        char *settingsJson;
        size_t settingsLen;
        bool hasSettings = JsonSpan::findObject(json, len, "settings", settingsJson, settingsLen);
        int64_t settingsMask = 0;
        if (hasSettings) {
            settingsMask = Settings::parseJson(settingsJson, settingsLen, g_doc.settings);
            if (settingsMask < 0) {
                return "bad json";
            }
        }
        int64_t mask = json_obj_parse(json, len, PARSE_DESCR, ARRAY_SIZE(PARSE_DESCR), &g_doc);
        if (mask < 0 || (mask == 0 && !hasSettings && !hasPins && !hasPendant)) {
            return "bad json";
        }
        bool hasRun = mask & BIT(0);
        bool hasThreads = mask & BIT(1);
        if (hasSettings) {
            Settings::migrate(g_doc.settings, settingsMask, g_doc.configVersion);
        }

        static char reason[64];
        if (hasSettings && !Settings::validate(g_doc.settings, reason, sizeof(reason))) {
            return reason;
        }
        RunSettings::Units units;
        Mode::Id mode;
        const char *refusal = hasRun ? checkRun(g_doc.run, units, mode) : nullptr;
        if (refusal) {
            return refusal;
        }
        if (hasThreads) {
            refusal = ThreadStore::fromJson(g_doc.threads, g_table);
            if (refusal) {
                snprintf(reason, sizeof(reason), "threads: %s", refusal);
                return reason;
            }
        }
        if (hasPins) {
            refusal = Pins::parse(pinsJson, pinsLen, g_pins);
            if (refusal) {
                snprintf(reason, sizeof(reason), "pins: %s", refusal);
                return reason;
            }
        }
        if (hasPendant) {
            refusal = Pendant::parseBackup(pendantJson, pendantLen, g_pendant);
            if (refusal) {
                snprintf(reason, sizeof(reason), "pendant: %s", refusal);
                return reason;
            }
        }

        if (hasSettings) {
            Settings::Wired wired = hasPins ? Settings::Wired{PinMap::wired(g_pins, PinMap::Feature::Homing),
                                                              PinMap::wired(g_pins, PinMap::Feature::Probe),
                                                              PinMap::wired(g_pins, PinMap::Feature::Pendant)}
                                            : Pins::savedWired();
            Settings::applyFeatureDefaults(g_doc.settings, settingsMask, wired);
        }

        // First, so that a failed save leaves everything unchanged.
        if (hasPins) {
            refusal = Pins::saveIfChanged(g_pins);
            if (refusal) {
                snprintf(reason, sizeof(reason), "pins: %s", refusal);
                return reason;
            }
        }
        if (hasPendant) {
            refusal = Pendant::restore(g_pendant);
            if (refusal) {
                snprintf(reason, sizeof(reason), "pendant: %s", refusal);
                return reason;
            }
        }
        if (hasSettings) {
            Homing::settingsChanged(Settings::g_active, g_doc.settings);
            Settings::replace(g_doc.settings);
            GcodeStore::settingsChanged();
        }
        if (hasRun) {
            applyRun(g_doc.run, units, mode);
        }
        if (hasThreads) {
            ThreadStore::replace(g_table);
        }
        return nullptr;
    }
}
