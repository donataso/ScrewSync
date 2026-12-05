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
#ifndef PendantMapJson_h
#define PendantMapJson_h

#include "PendantMap.hpp"

// GET /pendant: {"pendant":{connected,typeId,encoders,buttons,leds},
//   "types":[{typeId,encoders:[{target,target2,invert}],buttons:[id],buttons2:[id],leds:[id]}],
//   "encoderTargets":[{id,features}],"buttonTargets":[{id,features}],"ledTargets":[{id,features}]}
// POST /pendant: one type {typeId,encoders,buttons,buttons2,leds}; it replaces that type's map, else the oldest.
// Arrays are by channel index; "" and missing entries map nothing. Button and LED ids are pin map function ids.
// target2 and buttons2 are the layer 2 targets, "" for the base target. A base button may be "layer2"
// (not in buttonTargets): it holds layer 2 and has no layer 2 target.
// All targets are listed with the PinMap feature ids they belong to.
// Backup: {"types":[...]}, oldest first.
namespace PendantMapJson
{
    struct Connected
    {
        bool connected;
        uint16_t typeId;
        uint8_t encoders;
        uint8_t buttons;
        uint8_t leds;
        bool ota;
    };

    int encode(const PendantMap::Store &store, const Connected &pendant, char *out, size_t outMax);

    // nullptr on success, else the reason (in err).
    const char *decode(char *json, size_t len, PendantMap::TypeMap &out, char *err, size_t errMax);

    int encodeBackup(const PendantMap::Store &store, char *out, size_t outMax);
    // A new store, ages in list order. nullptr on success, else the reason (in err).
    const char *decodeBackup(char *json, size_t len, PendantMap::Store &out, char *err, size_t errMax);
}

#endif
