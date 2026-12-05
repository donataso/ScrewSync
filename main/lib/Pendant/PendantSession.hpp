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
#ifndef PendantSession_h
#define PendantSession_h

#include "PendantLink.hpp"
#include <stddef.h>
#include <stdint.h>

// Machine side of the link: detection, baseline and heartbeat. Pure logic, no Zephyr calls.
namespace PendantSession
{
    constexpr int64_t WHO_ARE_YOU_PERIOD_MS = 1000;
    // A few pendant heartbeats.
    constexpr int64_t INPUTS_TIMEOUT_MS = 200;
    constexpr int64_t OUTPUTS_PERIOD_MS = 50;

    enum class HelloResult : uint8_t
    {
        Accepted,
        OtherVersion,
        Bad,
    };

    struct Deltas
    {
        int16_t encoders[PendantLink::MAX_ENCODERS] = {};
        size_t encoderCount = 0;
        uint8_t buttonEdges[PendantLink::MAX_BUTTONS] = {};
        size_t buttonCount = 0;
    };

    class Session
    {
    public:
        HelloResult hello(const uint8_t *payload, size_t len, int64_t nowMs);
        // False if no pendant is known or the frame does not fit its layout.
        bool inputs(const uint8_t *payload, size_t len, int64_t nowMs, Deltas &out);
        // True once when the inputs stop; the pendant is then forgotten.
        bool lost(int64_t nowMs);
        bool whoAreYouDue(int64_t nowMs);
        bool outputsDue(const PendantLink::Outputs &outputs, int64_t nowMs);

        bool known() const
        {
            return isKnown;
        }

        const PendantLink::Layout &layout() const
        {
            return knownLayout;
        }

        uint16_t typeId() const
        {
            return knownTypeId;
        }

        uint8_t capabilities() const
        {
            return knownCapabilities;
        }

        // As of the last hello or inputs frame.
        const PendantLink::Inputs &lastInputs() const
        {
            return last;
        }

        bool buttonHeld(size_t i) const
        {
            return PendantLink::buttonHeld(last.buttons[i]);
        }

    private:
        bool isKnown = false;
        PendantLink::Layout knownLayout;
        uint16_t knownTypeId = 0;
        uint8_t knownCapabilities = 0;
        PendantLink::Inputs last;
        int64_t lastInputsMs = 0;
        bool whoAreYouSent = false;
        int64_t lastWhoAreYouMs = 0;
        bool outputsSent = false;
        PendantLink::Outputs sentOutputs;
        int64_t lastOutputsMs = 0;
    };
}

#endif
