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
#ifndef PendantMap_h
#define PendantMap_h

#include "PendantLink.hpp"
#include "PinMap.hpp"
#include <stddef.h>
#include <stdint.h>

// What the channels of each pendant type drive. Pure logic, no Zephyr calls.
namespace PendantMap
{
    constexpr size_t MAX_TYPES = 2;
    constexpr PinMap::Fn NONE = PinMap::Fn::Count;
    // A base button target: the button holds layer 2 and runs nothing.
    constexpr PinMap::Fn LAYER2 = (PinMap::Fn)(PinMap::FN_COUNT + 1);
    constexpr const char *LAYER2_ID = "layer2";
    // A pendant-only button target: the pendant enters OTA mode.
    constexpr PinMap::Fn OTA = (PinMap::Fn)(PinMap::FN_COUNT + 2);
    constexpr const char *OTA_ID = "pendantOta";
    // A layer 2 target: nothing, instead of the base target.
    constexpr PinMap::Fn UNUSED = (PinMap::Fn)(PinMap::FN_COUNT + 3);
    constexpr const char *UNUSED_ID = "unused";

    enum class EncoderTarget : uint8_t
    {
        None,
        ZHandwheel,
        XHandwheel,
        JogStep,
        FeedOverride,
        RapidSpeed,
        // Layer 2 only: nothing, instead of the base target.
        Unused,
        Count,
    };
    constexpr size_t ENCODER_TARGET_COUNT = (size_t)EncoderTarget::Count;

    struct EncoderMap
    {
        EncoderTarget target = EncoderTarget::None;
        bool invert = false;
        // None: the base target.
        EncoderTarget target2 = EncoderTarget::None;
    };

    struct TypeMap
    {
        TypeMap();

        uint16_t typeId = 0;
        EncoderMap encoders[PendantLink::MAX_ENCODERS];
        PinMap::Fn buttons[PendantLink::MAX_BUTTONS];
        // NONE: the base target.
        PinMap::Fn buttons2[PendantLink::MAX_BUTTONS];
        PinMap::Fn leds[PendantLink::MAX_LEDS];

        // In either layer.
        bool feeds(EncoderTarget target) const;
        EncoderTarget encoderTarget(size_t i, bool layer2) const;
        // NONE for a layer button.
        PinMap::Fn buttonFn(size_t i, bool layer2) const;
        // True while a layer button is held.
        bool layer2Held(const PendantLink::Inputs &inputs, size_t buttonCount) const;
    };

    struct Entry
    {
        bool used = false;
        uint32_t age = 0;
        TypeMap map;
    };

    struct Store
    {
        Entry entries[MAX_TYPES];
    };

    // "" for None.
    const char *encoderTargetId(EncoderTarget target);
    int findEncoderTarget(const char *id);
    // The Handwheel counter of the target, or NONE.
    PinMap::Fn handwheelFn(EncoderTarget target);
    // The switch functions, without the sensors. LAYER2 is not one.
    bool buttonAllowed(PinMap::Fn fn);
    bool baseButtonAllowed(PinMap::Fn fn);
    bool layer2ButtonAllowed(PinMap::Fn fn);
    bool ledAllowed(PinMap::Fn fn);
    // PinMap::featureBit mask of the features the target belongs to.
    uint8_t featuresOf(PinMap::Fn fn);
    uint8_t featuresOf(EncoderTarget target);
    // Unmaps the targets of the features in the mask. True if any was mapped.
    bool removeFeatures(TypeMap &map, uint8_t mask);
    bool removeFeatures(Store &store, uint8_t mask);
    // "" for NONE.
    const char *fnId(PinMap::Fn fn);
    // As PinMap::findFn, and LAYER2_ID and OTA_ID.
    int findButtonFn(const char *id);

    // nullptr if the type has no entry.
    const TypeMap *find(const Store &store, uint16_t typeId);
    // Replaces the type's entry, else fills a free one, else the oldest.
    void put(Store &store, const TypeMap &map);
    // Makes the type's entry the newest. False if it has none or is the newest already.
    bool touch(Store &store, uint16_t typeId);

    // Saved form, keyed by id, so new functions do not break a saved map.
    constexpr uint32_t STORED_MAGIC = 0x504e4432; // "PND2"

    struct StoredEncoder
    {
        char target[PinMap::ID_MAX + 1];
        char target2[PinMap::ID_MAX + 1];
        uint8_t invert;
    };

    struct StoredType
    {
        uint8_t used;
        uint16_t typeId;
        uint32_t age;
        StoredEncoder encoders[PendantLink::MAX_ENCODERS];
        char buttons[PendantLink::MAX_BUTTONS][PinMap::ID_MAX + 1];
        char buttons2[PendantLink::MAX_BUTTONS][PinMap::ID_MAX + 1];
        char leds[PendantLink::MAX_LEDS][PinMap::ID_MAX + 1];
    };

    struct Stored
    {
        uint32_t magic;
        StoredType types[MAX_TYPES];
    };

    void toStored(const Store &store, Stored &out);
    // False if in is not a stored map. Drops (with warn) what this firmware does not know.
    bool fromStored(const Stored &in, Store &out, PinMap::Warn warn);
}

#endif
