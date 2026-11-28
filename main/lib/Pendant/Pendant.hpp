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
#ifndef Pendant_h
#define Pendant_h

#include "PendantLink.hpp"
#include "PendantMap.hpp"
#include <stddef.h>
#include <stdint.h>

// The pendant link on a UART routed to the pin map's pendant pins.
namespace Pendant
{
    // After Pins and Handwheel.
    void begin();
    bool wired();

    // Pendant maps, see PendantMapJson.hpp.
    int toJson(char *out, size_t outMax);
    // Validates and saves one type's map; nullptr on success, else the reason.
    const char *fromJson(char *json, size_t len);
    // Unmaps the saved targets of the features the settings turn off.
    void clearDisabledFeatures();

    struct Live
    {
        bool connected = false;
        bool layer2 = false;
        size_t encoderCount = 0;
        uint16_t encoders[PendantLink::MAX_ENCODERS] = {};
        size_t buttonCount = 0;
        bool held[PendantLink::MAX_BUTTONS] = {};
    };
    Live live();
    // Blinks one LED (0-based) for a short time; nullptr, or the refusal.
    const char *blink(size_t led);
    // Sends the connected pendant into its firmware update mode; nullptr, or the refusal.
    const char *enterOta();
    // Called from the link thread when live() changes.
    void onLiveChange(void (*callback)());

    // All types' maps for the backup, see PendantMapJson.hpp.
    int backupJson(char *out, size_t outMax);
    // Decodes and validates, no save; nullptr on success, else the reason.
    const char *parseBackup(char *json, size_t len, PendantMap::Store &out);
    // Replaces all types' maps and saves; nullptr on success, else the reason.
    const char *restore(const PendantMap::Store &store);
}

#endif
