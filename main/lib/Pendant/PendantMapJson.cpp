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
#include "PendantMapJson.hpp"
#include <stdio.h>
#include <string.h>
#include <zephyr/data/json.h>
#include <zephyr/sys/util.h>

using PendantLink::MAX_BUTTONS;
using PendantLink::MAX_ENCODERS;
using PendantLink::MAX_LEDS;
using PendantMap::EncoderTarget;
using PinMap::Fn;

namespace
{
    struct JEncoder
    {
        const char *target;
        const char *target2;
        bool invert;
    };

    struct JType
    {
        int32_t typeId;
        JEncoder encoders[MAX_ENCODERS];
        size_t encoderCount;
        const char *buttons[MAX_BUTTONS];
        size_t buttonCount;
        const char *buttons2[MAX_BUTTONS];
        size_t button2Count;
        const char *leds[MAX_LEDS];
        size_t ledCount;
    };

    struct JPendant
    {
        bool connected;
        int32_t typeId;
        int32_t encoders;
        int32_t buttons;
        int32_t leds;
        bool ota;
    };

    struct JTarget
    {
        const char *id;
        const char *features[PinMap::FEATURE_COUNT];
        size_t featureCount;
    };

    struct JDoc
    {
        JPendant pendant;
        JType types[PendantMap::MAX_TYPES];
        size_t typeCount;
        JTarget encoderTargets[PendantMap::ENCODER_TARGET_COUNT];
        size_t encoderTargetCount;
        JTarget buttonTargets[PinMap::FN_COUNT];
        size_t buttonTargetCount;
        JTarget ledTargets[PinMap::FN_COUNT];
        size_t ledTargetCount;
    };

    const struct json_obj_descr ENCODER_DESCR[] = {
        JSON_OBJ_DESCR_PRIM(JEncoder, target, JSON_TOK_STRING),
        JSON_OBJ_DESCR_PRIM(JEncoder, target2, JSON_TOK_STRING),
        JSON_OBJ_DESCR_PRIM(JEncoder, invert, JSON_TOK_TRUE),
    };

    const struct json_obj_descr TYPE_DESCR[] = {
        JSON_OBJ_DESCR_PRIM(JType, typeId, JSON_TOK_NUMBER),
        JSON_OBJ_DESCR_OBJ_ARRAY(JType, encoders, MAX_ENCODERS, encoderCount, ENCODER_DESCR,
                                 ARRAY_SIZE(ENCODER_DESCR)),
        JSON_OBJ_DESCR_ARRAY(JType, buttons, MAX_BUTTONS, buttonCount, JSON_TOK_STRING),
        JSON_OBJ_DESCR_ARRAY(JType, buttons2, MAX_BUTTONS, button2Count, JSON_TOK_STRING),
        JSON_OBJ_DESCR_ARRAY(JType, leds, MAX_LEDS, ledCount, JSON_TOK_STRING),
    };

    const struct json_obj_descr PENDANT_DESCR[] = {
        JSON_OBJ_DESCR_PRIM(JPendant, connected, JSON_TOK_TRUE),
        JSON_OBJ_DESCR_PRIM(JPendant, typeId, JSON_TOK_NUMBER),
        JSON_OBJ_DESCR_PRIM(JPendant, encoders, JSON_TOK_NUMBER),
        JSON_OBJ_DESCR_PRIM(JPendant, buttons, JSON_TOK_NUMBER),
        JSON_OBJ_DESCR_PRIM(JPendant, leds, JSON_TOK_NUMBER),
        JSON_OBJ_DESCR_PRIM(JPendant, ota, JSON_TOK_TRUE),
    };

    const struct json_obj_descr TARGET_DESCR[] = {
        JSON_OBJ_DESCR_PRIM(JTarget, id, JSON_TOK_STRING),
        JSON_OBJ_DESCR_ARRAY(JTarget, features, PinMap::FEATURE_COUNT, featureCount, JSON_TOK_STRING),
    };

    const struct json_obj_descr DOC_DESCR[] = {
        JSON_OBJ_DESCR_OBJECT(JDoc, pendant, PENDANT_DESCR),
        JSON_OBJ_DESCR_OBJ_ARRAY(JDoc, types, PendantMap::MAX_TYPES, typeCount, TYPE_DESCR, ARRAY_SIZE(TYPE_DESCR)),
        JSON_OBJ_DESCR_OBJ_ARRAY(JDoc, encoderTargets, PendantMap::ENCODER_TARGET_COUNT, encoderTargetCount,
                                 TARGET_DESCR, ARRAY_SIZE(TARGET_DESCR)),
        JSON_OBJ_DESCR_OBJ_ARRAY(JDoc, buttonTargets, PinMap::FN_COUNT, buttonTargetCount, TARGET_DESCR,
                                 ARRAY_SIZE(TARGET_DESCR)),
        JSON_OBJ_DESCR_OBJ_ARRAY(JDoc, ledTargets, PinMap::FN_COUNT, ledTargetCount, TARGET_DESCR,
                                 ARRAY_SIZE(TARGET_DESCR)),
    };

    struct JBackup
    {
        JType types[PendantMap::MAX_TYPES];
        size_t typeCount;
    };

    const struct json_obj_descr BACKUP_DESCR[] = {
        JSON_OBJ_DESCR_OBJ_ARRAY(JBackup, types, PendantMap::MAX_TYPES, typeCount, TYPE_DESCR,
                                 ARRAY_SIZE(TYPE_DESCR)),
    };

    JDoc g_doc;
    JType g_update;
    JBackup g_backup;

    // Up to the last mapped channel.
    template <typename T, typename IsMapped>
    size_t usedCount(const T *list, size_t count, IsMapped isMapped)
    {
        size_t used = 0;
        for (size_t i = 0; i < count; i++) {
            if (isMapped(list[i])) {
                used = i + 1;
            }
        }
        return used;
    }

    void encodeType(const PendantMap::TypeMap &map, JType &out)
    {
        out.typeId = map.typeId;
        out.encoderCount = usedCount(map.encoders, MAX_ENCODERS,
                                     [](const PendantMap::EncoderMap &e) {
                                         return e.target != EncoderTarget::None || e.target2 != EncoderTarget::None;
                                     });
        for (size_t i = 0; i < out.encoderCount; i++) {
            const PendantMap::EncoderMap &e = map.encoders[i];
            out.encoders[i] = {PendantMap::encoderTargetId(e.target), PendantMap::encoderTargetId(e.target2), e.invert};
        }
        auto isMapped = [](Fn fn) {
            return fn != PendantMap::NONE;
        };
        out.buttonCount = usedCount(map.buttons, MAX_BUTTONS, isMapped);
        for (size_t i = 0; i < out.buttonCount; i++) {
            out.buttons[i] = PendantMap::fnId(map.buttons[i]);
        }
        out.button2Count = usedCount(map.buttons2, MAX_BUTTONS, isMapped);
        for (size_t i = 0; i < out.button2Count; i++) {
            out.buttons2[i] = PendantMap::fnId(map.buttons2[i]);
        }
        out.ledCount = usedCount(map.leds, MAX_LEDS, isMapped);
        for (size_t i = 0; i < out.ledCount; i++) {
            out.leds[i] = PendantMap::fnId(map.leds[i]);
        }
    }

    const char *fail(char *err, size_t errMax, const char *msg, const char *what)
    {
        snprintf(err, errMax, "%s%s%s", msg, what ? ": " : "", what ? what : "");
        return err;
    }

    void encodeTarget(const char *id, uint8_t features, JTarget &out)
    {
        out.id = id;
        for (size_t f = 0; f < PinMap::FEATURE_COUNT; f++) {
            if (features & PinMap::featureBit((PinMap::Feature)f)) {
                out.features[out.featureCount++] = PinMap::featureId((PinMap::Feature)f);
            }
        }
    }

    // False if id is neither "" nor an allowed function.
    bool decodeFn(const char *id, bool (*allowed)(Fn), Fn &out)
    {
        out = PendantMap::NONE;
        if (!id || !id[0]) {
            return true;
        }
        int fn = PendantMap::findButtonFn(id);
        if (fn < 0 || !allowed((Fn)fn)) {
            return false;
        }
        out = (Fn)fn;
        return true;
    }

    const char *decodeType(const JType &in, PendantMap::TypeMap &out, char *err, size_t errMax)
    {
        if (in.typeId < 0 || in.typeId > UINT16_MAX) {
            return fail(err, errMax, "bad json", nullptr);
        }
        out = {};
        out.typeId = (uint16_t)in.typeId;
        for (size_t i = 0; i < in.encoderCount; i++) {
            const JEncoder &e = in.encoders[i];
            int target = PendantMap::findEncoderTarget(e.target ? e.target : "");
            if (target < 0 || target == (int)EncoderTarget::Unused) {
                return fail(err, errMax, "bad encoder target", e.target);
            }
            int target2 = PendantMap::findEncoderTarget(e.target2 ? e.target2 : "");
            if (target2 < 0) {
                return fail(err, errMax, "bad encoder target", e.target2);
            }
            out.encoders[i] = {(EncoderTarget)target, e.invert, (EncoderTarget)target2};
        }
        for (size_t i = 0; i < in.buttonCount; i++) {
            if (!decodeFn(in.buttons[i], PendantMap::baseButtonAllowed, out.buttons[i])) {
                return fail(err, errMax, "bad button target", in.buttons[i]);
            }
        }
        for (size_t i = 0; i < in.button2Count; i++) {
            if (!decodeFn(in.buttons2[i], PendantMap::layer2ButtonAllowed, out.buttons2[i]) ||
                (out.buttons2[i] != PendantMap::NONE && out.buttons[i] == PendantMap::LAYER2)) {
                return fail(err, errMax, "bad layer 2 button target", in.buttons2[i]);
            }
        }
        for (size_t i = 0; i < in.ledCount; i++) {
            if (!decodeFn(in.leds[i], PendantMap::ledAllowed, out.leds[i])) {
                return fail(err, errMax, "bad LED target", in.leds[i]);
            }
        }
        return nullptr;
    }
}

namespace PendantMapJson
{
    int encode(const PendantMap::Store &store, const Connected &pendant, char *out, size_t outMax)
    {
        memset(&g_doc, 0, sizeof(g_doc));
        g_doc.pendant = {pendant.connected, pendant.typeId, pendant.encoders, pendant.buttons, pendant.leds, pendant.ota};
        for (const PendantMap::Entry &e : store.entries) {
            if (e.used) {
                encodeType(e.map, g_doc.types[g_doc.typeCount++]);
            }
        }
        for (size_t i = 1; i < (size_t)EncoderTarget::Unused; i++) {
            auto target = (EncoderTarget)i;
            encodeTarget(PendantMap::encoderTargetId(target), PendantMap::featuresOf(target),
                         g_doc.encoderTargets[g_doc.encoderTargetCount++]);
        }
        for (size_t i = 0; i < PinMap::FN_COUNT; i++) {
            auto fn = (Fn)i;
            if (PendantMap::buttonAllowed(fn)) {
                encodeTarget(PinMap::def(fn).id, PendantMap::featuresOf(fn), g_doc.buttonTargets[g_doc.buttonTargetCount++]);
            }
            if (PendantMap::ledAllowed(fn)) {
                encodeTarget(PinMap::def(fn).id, PendantMap::featuresOf(fn), g_doc.ledTargets[g_doc.ledTargetCount++]);
            }
        }
        encodeTarget(PendantMap::OTA_ID, 0, g_doc.buttonTargets[g_doc.buttonTargetCount++]);
        int rc = json_obj_encode_buf(DOC_DESCR, ARRAY_SIZE(DOC_DESCR), &g_doc, out, outMax);
        return rc == 0 ? (int)strlen(out) : -1;
    }

    const char *decode(char *json, size_t len, PendantMap::TypeMap &out, char *err, size_t errMax)
    {
        memset(&g_update, 0, sizeof(g_update));
        g_update.typeId = -1;
        int64_t mask = json_obj_parse(json, len, TYPE_DESCR, ARRAY_SIZE(TYPE_DESCR), &g_update);
        if (mask < 0) {
            return fail(err, errMax, "bad json", nullptr);
        }
        return decodeType(g_update, out, err, errMax);
    }

    int encodeBackup(const PendantMap::Store &store, char *out, size_t outMax)
    {
        memset(&g_backup, 0, sizeof(g_backup));
        const PendantMap::Entry *order[PendantMap::MAX_TYPES];
        size_t count = 0;
        for (const PendantMap::Entry &e : store.entries) {
            if (!e.used) {
                continue;
            }
            size_t at = count++;
            for (; at > 0 && order[at - 1]->age > e.age; at--) {
                order[at] = order[at - 1];
            }
            order[at] = &e;
        }
        for (size_t i = 0; i < count; i++) {
            encodeType(order[i]->map, g_backup.types[g_backup.typeCount++]);
        }
        int rc = json_obj_encode_buf(BACKUP_DESCR, ARRAY_SIZE(BACKUP_DESCR), &g_backup, out, outMax);
        return rc == 0 ? (int)strlen(out) : -1;
    }

    const char *decodeBackup(char *json, size_t len, PendantMap::Store &out, char *err, size_t errMax)
    {
        memset(&g_backup, 0, sizeof(g_backup));
        for (JType &t : g_backup.types) {
            t.typeId = -1;
        }
        int64_t mask = json_obj_parse(json, len, BACKUP_DESCR, ARRAY_SIZE(BACKUP_DESCR), &g_backup);
        if (mask < 0) {
            return fail(err, errMax, "bad json", nullptr);
        }
        out = {};
        for (size_t i = 0; i < g_backup.typeCount; i++) {
            PendantMap::TypeMap map;
            const char *refusal = decodeType(g_backup.types[i], map, err, errMax);
            if (refusal) {
                return refusal;
            }
            PendantMap::put(out, map);
        }
        return nullptr;
    }
}
