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
#include "PendantMap.hpp"
#include <stdio.h>
#include <string.h>

using PinMap::Fn;

static_assert(PinMap::FN_COUNT + 3 <= UINT8_MAX, "LAYER2, OTA and UNUSED fit Fn");

namespace
{
    const char *const ENCODER_TARGET_IDS[PendantMap::ENCODER_TARGET_COUNT] = {
        "",
        "zHandwheel",
        "xHandwheel",
        "jogStepEncoder",
        "feedEncoder",
        "rapidEncoder",
        "unused",
    };

    void copyId(char *out, const char *id)
    {
        strncpy(out, id, PinMap::ID_MAX);
    }

    void readId(char *out, const char *stored)
    {
        memcpy(out, stored, PinMap::ID_MAX);
        out[PinMap::ID_MAX] = '\0';
    }

    Fn storedFn(const char *stored, bool (*allowed)(Fn), PinMap::Warn warn)
    {
        char id[PinMap::ID_MAX + 1];
        readId(id, stored);
        if (!id[0]) {
            return PendantMap::NONE;
        }
        int fn = PendantMap::findButtonFn(id);
        if (fn < 0 || !allowed((Fn)fn)) {
            char msg[PinMap::ERROR_MAX];
            snprintf(msg, sizeof(msg), "pendant target %s does not fit this firmware", id);
            warn(msg);
            return PendantMap::NONE;
        }
        return (Fn)fn;
    }

    PendantMap::EncoderTarget storedTarget(const char *stored, PinMap::Warn warn)
    {
        char id[PinMap::ID_MAX + 1];
        readId(id, stored);
        int target = PendantMap::findEncoderTarget(id);
        if (target < 0) {
            char msg[PinMap::ERROR_MAX];
            snprintf(msg, sizeof(msg), "pendant target %s does not fit this firmware", id);
            warn(msg);
            return PendantMap::EncoderTarget::None;
        }
        return (PendantMap::EncoderTarget)target;
    }

    template <size_t N>
    bool removeFns(Fn (&list)[N], uint8_t mask)
    {
        bool removed = false;
        for (Fn &fn : list) {
            if (PendantMap::featuresOf(fn) & mask) {
                fn = PendantMap::NONE;
                removed = true;
            }
        }
        return removed;
    }

    uint32_t newestAge(const PendantMap::Store &store)
    {
        uint32_t newest = 0;
        for (const PendantMap::Entry &e : store.entries) {
            newest = e.used && e.age > newest ? e.age : newest;
        }
        return newest;
    }

    PendantMap::Entry *findEntry(PendantMap::Store &store, uint16_t typeId)
    {
        for (PendantMap::Entry &e : store.entries) {
            if (e.used && e.map.typeId == typeId) {
                return &e;
            }
        }
        return nullptr;
    }

    bool uniquelyNewest(const PendantMap::Store &store, const PendantMap::Entry &entry)
    {
        for (const PendantMap::Entry &e : store.entries) {
            if (&e != &entry && e.used && e.age >= entry.age) {
                return false;
            }
        }
        return true;
    }
}

namespace PendantMap
{
    TypeMap::TypeMap()
    {
        for (Fn &fn : buttons) {
            fn = NONE;
        }
        for (Fn &fn : buttons2) {
            fn = NONE;
        }
        for (Fn &fn : leds) {
            fn = NONE;
        }
    }

    bool TypeMap::feeds(EncoderTarget target) const
    {
        for (const EncoderMap &e : encoders) {
            if (e.target == target || e.target2 == target) {
                return true;
            }
        }
        return false;
    }

    EncoderTarget TypeMap::encoderTarget(size_t i, bool layer2) const
    {
        const EncoderMap &e = encoders[i];
        if (layer2 && e.target2 == EncoderTarget::Unused) {
            return EncoderTarget::None;
        }
        return layer2 && e.target2 != EncoderTarget::None ? e.target2 : e.target;
    }

    Fn TypeMap::buttonFn(size_t i, bool layer2) const
    {
        if (buttons[i] == LAYER2 || (layer2 && buttons2[i] == UNUSED)) {
            return NONE;
        }
        return layer2 && buttons2[i] != NONE ? buttons2[i] : buttons[i];
    }

    bool TypeMap::layer2Held(const PendantLink::Inputs &inputs, size_t buttonCount) const
    {
        for (size_t i = 0; i < buttonCount && i < PendantLink::MAX_BUTTONS; i++) {
            if (buttons[i] == LAYER2 && PendantLink::buttonHeld(inputs.buttons[i])) {
                return true;
            }
        }
        return false;
    }

    const char *encoderTargetId(EncoderTarget target)
    {
        return (size_t)target < ENCODER_TARGET_COUNT ? ENCODER_TARGET_IDS[(size_t)target] : "";
    }

    int findEncoderTarget(const char *id)
    {
        for (size_t i = 0; i < ENCODER_TARGET_COUNT; i++) {
            if (id && !strcmp(ENCODER_TARGET_IDS[i], id)) {
                return (int)i;
            }
        }
        return -1;
    }

    Fn handwheelFn(EncoderTarget target)
    {
        switch (target) {
        case EncoderTarget::ZHandwheel:
            return Fn::ZHandwheel;
        case EncoderTarget::XHandwheel:
            return Fn::XHandwheel;
        case EncoderTarget::JogStep:
            return Fn::JogStepEncoder;
        case EncoderTarget::FeedOverride:
            return Fn::FeedEncoder;
        default:
            return NONE;
        }
    }

    bool buttonAllowed(Fn fn)
    {
        if (fn == OTA) {
            return true;
        }
        if ((size_t)fn >= PinMap::FN_COUNT) {
            return false;
        }
        bool jog = fn >= Fn::JogZPlus && fn <= Fn::JogXMinus;
        return PinMap::def(fn).action || jog || fn == Fn::Mist || fn == Fn::PrepareStart;
    }

    bool baseButtonAllowed(Fn fn)
    {
        return fn == LAYER2 || buttonAllowed(fn);
    }

    bool layer2ButtonAllowed(Fn fn)
    {
        return fn == UNUSED || buttonAllowed(fn);
    }

    bool ledAllowed(Fn fn)
    {
        return fn == Fn::RunningOut || fn == Fn::EstopOut || fn == Fn::MistOut || fn == Fn::HandwheelFine;
    }

    uint8_t featuresOf(Fn fn)
    {
        return (size_t)fn < PinMap::FN_COUNT ? PinMap::featuresOf(fn) : 0;
    }

    uint8_t featuresOf(EncoderTarget target)
    {
        return PendantMap::featuresOf(handwheelFn(target));
    }

    bool removeFeatures(TypeMap &map, uint8_t mask)
    {
        bool removed = false;
        for (EncoderMap &e : map.encoders) {
            if (featuresOf(e.target) & mask) {
                e.target = EncoderTarget::None;
                removed = true;
            }
            if (featuresOf(e.target2) & mask) {
                e.target2 = EncoderTarget::None;
                removed = true;
            }
            if (e.target == EncoderTarget::None && e.target2 == EncoderTarget::None) {
                e.invert = false;
            }
        }
        bool buttons = removeFns(map.buttons, mask);
        bool buttons2 = removeFns(map.buttons2, mask);
        bool leds = removeFns(map.leds, mask);
        return removed || buttons || buttons2 || leds;
    }

    bool removeFeatures(Store &store, uint8_t mask)
    {
        bool removed = false;
        for (Entry &e : store.entries) {
            if (e.used && removeFeatures(e.map, mask)) {
                removed = true;
            }
        }
        return removed;
    }

    const char *fnId(Fn fn)
    {
        if (fn == LAYER2) {
            return LAYER2_ID;
        }
        if (fn == OTA) {
            return OTA_ID;
        }
        if (fn == UNUSED) {
            return UNUSED_ID;
        }
        return (size_t)fn < PinMap::FN_COUNT ? PinMap::def(fn).id : "";
    }

    int findButtonFn(const char *id)
    {
        if (id && !strcmp(id, LAYER2_ID)) {
            return (int)LAYER2;
        }
        if (id && !strcmp(id, UNUSED_ID)) {
            return (int)UNUSED;
        }
        return id && !strcmp(id, OTA_ID) ? (int)OTA : PinMap::findFn(id);
    }

    const TypeMap *find(const Store &store, uint16_t typeId)
    {
        for (const Entry &e : store.entries) {
            if (e.used && e.map.typeId == typeId) {
                return &e.map;
            }
        }
        return nullptr;
    }

    void put(Store &store, const TypeMap &map)
    {
        uint32_t newest = newestAge(store);
        Entry *slot = findEntry(store, map.typeId);
        for (Entry &e : store.entries) {
            if (!slot && !e.used) {
                slot = &e;
            }
        }
        if (!slot) {
            slot = &store.entries[0];
            for (Entry &e : store.entries) {
                slot = e.age < slot->age ? &e : slot;
            }
        }
        slot->used = true;
        slot->age = newest + 1;
        slot->map = map;
    }

    bool touch(Store &store, uint16_t typeId)
    {
        Entry *entry = findEntry(store, typeId);
        if (!entry || uniquelyNewest(store, *entry)) {
            return false;
        }
        entry->age = newestAge(store) + 1;
        return true;
    }

    void toStored(const Store &store, Stored &out)
    {
        memset(&out, 0, sizeof(out));
        out.magic = STORED_MAGIC;
        for (size_t t = 0; t < MAX_TYPES; t++) {
            const Entry &e = store.entries[t];
            StoredType &s = out.types[t];
            if (!e.used) {
                continue;
            }
            s.used = 1;
            s.typeId = e.map.typeId;
            s.age = e.age;
            for (size_t i = 0; i < PendantLink::MAX_ENCODERS; i++) {
                copyId(s.encoders[i].target, encoderTargetId(e.map.encoders[i].target));
                copyId(s.encoders[i].target2, encoderTargetId(e.map.encoders[i].target2));
                s.encoders[i].invert = e.map.encoders[i].invert;
            }
            for (size_t i = 0; i < PendantLink::MAX_BUTTONS; i++) {
                copyId(s.buttons[i], fnId(e.map.buttons[i]));
                copyId(s.buttons2[i], fnId(e.map.buttons2[i]));
            }
            for (size_t i = 0; i < PendantLink::MAX_LEDS; i++) {
                copyId(s.leds[i], fnId(e.map.leds[i]));
            }
        }
    }

    bool fromStored(const Stored &in, Store &out, PinMap::Warn warn)
    {
        out = {};
        if (in.magic != STORED_MAGIC) {
            return false;
        }
        for (size_t t = 0; t < MAX_TYPES; t++) {
            const StoredType &s = in.types[t];
            Entry &e = out.entries[t];
            if (!s.used) {
                continue;
            }
            e.used = true;
            e.age = s.age;
            e.map.typeId = s.typeId;
            for (size_t i = 0; i < PendantLink::MAX_ENCODERS; i++) {
                EncoderTarget target = storedTarget(s.encoders[i].target, warn);
                e.map.encoders[i] = {target == EncoderTarget::Unused ? EncoderTarget::None : target,
                                     s.encoders[i].invert != 0, storedTarget(s.encoders[i].target2, warn)};
            }
            for (size_t i = 0; i < PendantLink::MAX_BUTTONS; i++) {
                e.map.buttons[i] = storedFn(s.buttons[i], baseButtonAllowed, warn);
                Fn fn2 = storedFn(s.buttons2[i], layer2ButtonAllowed, warn);
                e.map.buttons2[i] = e.map.buttons[i] == LAYER2 ? NONE : fn2;
            }
            for (size_t i = 0; i < PendantLink::MAX_LEDS; i++) {
                e.map.leds[i] = storedFn(s.leds[i], ledAllowed, warn);
            }
        }
        return true;
    }
}
