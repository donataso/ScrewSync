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
#include "PendantSession.hpp"
#include <string.h>

namespace PendantSession
{
    HelloResult Session::hello(const uint8_t *payload, size_t len, int64_t nowMs)
    {
        if (len >= 1 && payload[0] != PendantLink::VERSION) {
            return HelloResult::OtherVersion;
        }
        PendantLink::Hello h;
        if (!PendantLink::decodeHello(payload, len, h)) {
            return HelloResult::Bad;
        }
        isKnown = true;
        knownLayout = h.layout;
        knownTypeId = h.typeId;
        knownCapabilities = h.capabilities;
        last = h.inputs;
        lastInputsMs = nowMs;
        outputsSent = false;
        return HelloResult::Accepted;
    }

    bool Session::inputs(const uint8_t *payload, size_t len, int64_t nowMs, Deltas &out)
    {
        PendantLink::Inputs now;
        if (!isKnown || !PendantLink::decodeInputs(knownLayout, payload, len, now)) {
            return false;
        }
        out = {};
        out.encoderCount = knownLayout.total(PendantLink::Channel::Encoder);
        for (size_t i = 0; i < out.encoderCount; i++) {
            out.encoders[i] = PendantLink::encoderDelta(now.encoders[i], last.encoders[i]);
        }
        out.buttonCount = knownLayout.total(PendantLink::Channel::Button);
        for (size_t i = 0; i < out.buttonCount; i++) {
            out.buttonEdges[i] = PendantLink::buttonEdges(now.buttons[i], last.buttons[i]);
        }
        last = now;
        lastInputsMs = nowMs;
        return true;
    }

    bool Session::lost(int64_t nowMs)
    {
        if (!isKnown || nowMs - lastInputsMs <= INPUTS_TIMEOUT_MS) {
            return false;
        }
        isKnown = false;
        whoAreYouSent = false;
        return true;
    }

    bool Session::whoAreYouDue(int64_t nowMs)
    {
        if (isKnown || (whoAreYouSent && nowMs - lastWhoAreYouMs < WHO_ARE_YOU_PERIOD_MS)) {
            return false;
        }
        whoAreYouSent = true;
        lastWhoAreYouMs = nowMs;
        return true;
    }

    bool Session::outputsDue(const PendantLink::Outputs &outputs, int64_t nowMs)
    {
        if (!isKnown) {
            return false;
        }
        bool changed = memcmp(&outputs, &sentOutputs, sizeof(outputs)) != 0;
        if (outputsSent && !changed && nowMs - lastOutputsMs < OUTPUTS_PERIOD_MS) {
            return false;
        }
        outputsSent = true;
        sentOutputs = outputs;
        lastOutputsMs = nowMs;
        return true;
    }
}
