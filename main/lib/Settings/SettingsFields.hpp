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
#ifndef SettingsFields_h
#define SettingsFields_h

#include "Settings.hpp"

// The fields of a Conf by name, with their ranges. In the order of
// CONF_JSON_DESCR.
namespace Settings
{
    enum class FieldType : uint8_t
    {
        I32,
        Bool,
        Float,
    };

    struct Field
    {
        const char *name;
        FieldType type;
        size_t offset;
        double min, max; // unused for Bool
    };

    extern const Field FIELDS[CONF_JSON_FIELDS];

    const Field *findField(const char *name);
    const char *oldName(const Field &field, size_t index);
    void convertLegacy(const Field &field, Conf &conf);
    void deriveSteps(Conf &conf);
    // Parses a JSON object into conf. Old names are accepted and converted
    // with the axis values of the same JSON, else of conf; the current name
    // wins if both are present, else the newer old name. Mask bits are FIELDS indices.
    int64_t parseJson(char *json, size_t len, Conf &conf);
    void *fieldPtr(const Field &field, Conf &conf);
    const void *fieldPtr(const Field &field, const Conf &conf);
    size_t fieldSize(const Field &field);
    // Parses value into the field of conf; false with the reason in out.
    bool parseField(const Field &field, const char *value, Conf &conf, char *out, size_t outMax);
    using Write = void (*)(const char *text, void *ctx);
    // A JSON object of every field, in pieces.
    void writeAll(const Conf &conf, Write write, void *ctx);
    // writeAll into out, cut at outMax.
    void formatAll(const Conf &conf, char *out, size_t outMax);
    // The field as a G-code parameter: "_" + snake case, with "Du",
    // "DuPerMin" and "DuPerSec2" dropped (length: the value is in du).
    bool paramName(const Field &field, char *out, size_t outMax, bool &length);
    bool paramValue(const char *name, const Conf &conf, double &value, bool &length);
}

#endif
