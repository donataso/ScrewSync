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
#include <zephyr/ztest.h>
#include <string.h>
#include "PendantMap.hpp"
#include "PendantMapJson.hpp"

using namespace PendantMap;
using PinMap::Fn;

namespace
{
    int g_warnings = 0;

    void countWarning(const char *)
    {
        g_warnings++;
    }

    TypeMap typeMap(uint16_t typeId)
    {
        TypeMap m;
        m.typeId = typeId;
        return m;
    }

    PendantMap::Stored g_stored;
    char g_json[8192];
    char g_err[PinMap::ERROR_MAX];

    const char *decodeText(const char *text, TypeMap &out)
    {
        strcpy(g_json, text);
        return PendantMapJson::decode(g_json, strlen(g_json), out, g_err, sizeof(g_err));
    }
}

ZTEST_SUITE(pendant_map, nullptr, nullptr, nullptr, nullptr, nullptr);

ZTEST(pendant_map, test_new_type_maps_nothing)
{
    TypeMap m;
    for (const EncoderMap &e : m.encoders) {
        zassert_equal(e.target, EncoderTarget::None);
    }
    for (Fn fn : m.buttons) {
        zassert_equal(fn, NONE);
    }
    for (Fn fn : m.leds) {
        zassert_equal(fn, NONE);
    }
    Store store;
    zassert_is_null(find(store, 0));
}

ZTEST(pendant_map, test_put_replaces_then_evicts_oldest)
{
    Store store;
    TypeMap a = typeMap(1);
    a.buttons[0] = Fn::Stop;
    put(store, a);
    put(store, typeMap(2));
    a.buttons[0] = Fn::StartHere;
    put(store, a);
    zassert_equal(find(store, 1)->buttons[0], Fn::StartHere);
    zassert_not_null(find(store, 2));

    put(store, typeMap(3));
    zassert_not_null(find(store, 1));
    zassert_is_null(find(store, 2));
    zassert_not_null(find(store, 3));

    put(store, typeMap(4));
    zassert_is_null(find(store, 1));
    zassert_not_null(find(store, 3));
    zassert_not_null(find(store, 4));
}

ZTEST(pendant_map, test_touch_makes_newest)
{
    Store store;
    put(store, typeMap(1));
    put(store, typeMap(2));
    zassert_false(touch(store, 2));
    zassert_false(touch(store, 3));
    zassert_true(touch(store, 1));
    put(store, typeMap(3));
    zassert_not_null(find(store, 1));
    zassert_is_null(find(store, 2));

    toStored(store, g_stored);
    Store back;
    zassert_true(fromStored(g_stored, back, countWarning));
    put(back, typeMap(4));
    zassert_is_null(find(back, 1));
    zassert_not_null(find(back, 3));
}

ZTEST(pendant_map, test_touch_breaks_age_tie)
{
    Store store;
    put(store, typeMap(1));
    put(store, typeMap(2));
    store.entries[0].age = store.entries[1].age;
    zassert_true(touch(store, 1));
    zassert_false(touch(store, 1));
}

ZTEST(pendant_map, test_remove_features)
{
    TypeMap m = typeMap(1);
    m.encoders[0] = {EncoderTarget::XHandwheel, true};
    m.encoders[1] = {EncoderTarget::RapidSpeed, false};
    m.buttons[0] = Fn::Home;
    m.buttons[1] = Fn::JogXPlus;
    m.buttons[2] = Fn::Stop;
    m.leds[0] = Fn::RunningOut;
    zassert_true(removeFeatures(m, PinMap::featureBit(PinMap::Feature::Homing)));
    zassert_equal(m.buttons[0], NONE);
    zassert_equal(m.buttons[1], Fn::JogXPlus);
    zassert_equal(m.buttons[2], Fn::Stop);
    zassert_equal(m.leds[0], Fn::RunningOut);
    zassert_equal(m.encoders[0].target, EncoderTarget::XHandwheel);
    zassert_false(removeFeatures(m, PinMap::featureBit(PinMap::Feature::Homing)));

    Store store;
    put(store, m);
    zassert_true(removeFeatures(store, PinMap::featureBit(PinMap::Feature::XMotor)));
    const TypeMap *saved = find(store, 1);
    zassert_not_null(saved);
    zassert_equal(saved->encoders[0].target, EncoderTarget::None);
    zassert_false(saved->encoders[0].invert);
    zassert_equal(saved->encoders[1].target, EncoderTarget::RapidSpeed);
    zassert_equal(saved->buttons[1], NONE);
    zassert_equal(saved->buttons[2], Fn::Stop);
    zassert_false(removeFeatures(store, PinMap::featureBit(PinMap::Feature::XMotor)));
}

ZTEST(pendant_map, test_json_features)
{
    TypeMap m;
    zassert_is_null(decodeText("{\"typeId\":1,\"buttons\":[\"home\"],\"encoders\":[{\"target\":\"xHandwheel\"}]}", m));
    zassert_equal(m.buttons[0], Fn::Home);
    zassert_equal(m.encoders[0].target, EncoderTarget::XHandwheel);

    Store store;
    PendantMapJson::Connected pendant = {};
    zassert_true(PendantMapJson::encode(store, pendant, g_json, sizeof(g_json)) > 0);
    zassert_not_null(strstr(g_json, "{\"id\":\"home\",\"features\":[\"homing\"]}"));
    zassert_not_null(strstr(g_json, "{\"id\":\"xHandwheel\",\"features\":[\"xMotor\"]}"));
    zassert_not_null(strstr(g_json, "{\"id\":\"rapidEncoder\",\"features\":[]}"));
    zassert_not_null(strstr(g_json, "{\"id\":\"stop\",\"features\":[]}"));
}

ZTEST(pendant_map, test_json_backup_round_trip)
{
    Store store;
    TypeMap a = typeMap(1);
    a.encoders[0] = {EncoderTarget::RapidSpeed, true};
    a.buttons[1] = Fn::Home;
    TypeMap b = typeMap(2);
    b.leds[0] = Fn::MistOut;
    put(store, a);
    put(store, b);
    touch(store, 1);
    int len = PendantMapJson::encodeBackup(store, g_json, sizeof(g_json));
    zassert_true(len > 0);
    zassert_not_null(strstr(g_json, "{\"types\":[{\"typeId\":2,"));

    Store back;
    zassert_is_null(PendantMapJson::decodeBackup(g_json, (size_t)len, back, g_err, sizeof(g_err)), "%s", g_err);
    zassert_equal(find(back, 1)->encoders[0].target, EncoderTarget::RapidSpeed);
    zassert_true(find(back, 1)->encoders[0].invert);
    zassert_equal(find(back, 1)->buttons[1], Fn::Home);
    zassert_equal(find(back, 2)->leds[0], Fn::MistOut);
    put(back, typeMap(3));
    zassert_not_null(find(back, 1));
    zassert_is_null(find(back, 2));

    strcpy(g_json, "{\"types\":[]}");
    zassert_is_null(PendantMapJson::decodeBackup(g_json, strlen(g_json), back, g_err, sizeof(g_err)));
    zassert_is_null(find(back, 1));
    strcpy(g_json, "{\"types\":[{\"buttons\":[]}]}");
    zassert_not_null(PendantMapJson::decodeBackup(g_json, strlen(g_json), back, g_err, sizeof(g_err)));
    strcpy(g_json, "{\"types\":[{\"typeId\":1,\"buttons\":[\"estop\"]}]}");
    zassert_not_null(PendantMapJson::decodeBackup(g_json, strlen(g_json), back, g_err, sizeof(g_err)));
}

ZTEST(pendant_map, test_ota_target_id)
{
    zassert_str_equal(fnId(OTA), OTA_ID);
    zassert_equal(findButtonFn(OTA_ID), (int)OTA);
    zassert_equal(findButtonFn(LAYER2_ID), (int)LAYER2);
}

ZTEST(pendant_map, test_allowed_targets)
{
    zassert_true(buttonAllowed(Fn::Stop));
    zassert_true(buttonAllowed(Fn::Mist));
    zassert_true(buttonAllowed(Fn::JogXMinus));
    zassert_true(buttonAllowed(Fn::JogStepNext));
    zassert_false(buttonAllowed(Fn::Estop));
    zassert_false(buttonAllowed(Fn::Probe));
    zassert_false(buttonAllowed(Fn::ZHome));
    zassert_false(buttonAllowed(Fn::JogStepEncoder));
    zassert_false(buttonAllowed(NONE));
    zassert_true(buttonAllowed(OTA));
    zassert_true(baseButtonAllowed(OTA));
    zassert_false(buttonAllowed(LAYER2));
    zassert_false(ledAllowed(OTA));
    zassert_true(ledAllowed(Fn::EstopOut));
    zassert_false(ledAllowed(Fn::Mist));
    zassert_equal(handwheelFn(EncoderTarget::JogStep), Fn::JogStepEncoder);
    zassert_equal(handwheelFn(EncoderTarget::RapidSpeed), NONE);
}

ZTEST(pendant_map, test_stored_round_trip)
{
    Store store;
    TypeMap a = typeMap(0x1234);
    a.encoders[1] = {EncoderTarget::RapidSpeed, true};
    a.buttons[3] = Fn::JogZPlus;
    a.leds[2] = Fn::RunningOut;
    put(store, typeMap(5));
    put(store, a);
    toStored(store, g_stored);

    Store back;
    g_warnings = 0;
    zassert_true(fromStored(g_stored, back, countWarning));
    zassert_equal(g_warnings, 0);
    const TypeMap *m = find(back, 0x1234);
    zassert_not_null(m);
    zassert_equal(m->encoders[1].target, EncoderTarget::RapidSpeed);
    zassert_true(m->encoders[1].invert);
    zassert_equal(m->buttons[3], Fn::JogZPlus);
    zassert_equal(m->buttons[0], NONE);
    zassert_equal(m->leds[2], Fn::RunningOut);
    zassert_not_null(find(back, 5));

    put(back, typeMap(6));
    zassert_is_null(find(back, 5));
}

ZTEST(pendant_map, test_stored_unknown_ids_dropped)
{
    Store store;
    TypeMap a = typeMap(1);
    a.buttons[0] = Fn::Stop;
    put(store, a);
    toStored(store, g_stored);
    strcpy(g_stored.types[0].buttons[0], "estop");
    strcpy(g_stored.types[0].encoders[0].target, "nope");
    Store back;
    g_warnings = 0;
    zassert_true(fromStored(g_stored, back, countWarning));
    zassert_equal(g_warnings, 2);
    zassert_equal(find(back, 1)->buttons[0], NONE);
    zassert_equal(find(back, 1)->encoders[0].target, EncoderTarget::None);

    g_stored.magic = 0;
    zassert_false(fromStored(g_stored, back, countWarning));
}

ZTEST(pendant_map, test_json_decode)
{
    TypeMap m;
    zassert_is_null(decodeText("{\"typeId\":7,\"encoders\":[{\"target\":\"zHandwheel\",\"invert\":true},"
                               "{\"target\":\"\"},{\"target\":\"rapidEncoder\"}],"
                               "\"buttons\":[\"\",\"jogXPlus\"],\"leds\":[\"mistOut\"]}",
                               m));
    zassert_equal(m.typeId, 7);
    zassert_equal(m.encoders[0].target, EncoderTarget::ZHandwheel);
    zassert_true(m.encoders[0].invert);
    zassert_equal(m.encoders[1].target, EncoderTarget::None);
    zassert_equal(m.encoders[2].target, EncoderTarget::RapidSpeed);
    zassert_false(m.encoders[2].invert);
    zassert_equal(m.buttons[0], NONE);
    zassert_equal(m.buttons[1], Fn::JogXPlus);
    zassert_equal(m.buttons[2], NONE);
    zassert_equal(m.leds[0], Fn::MistOut);
}

ZTEST(pendant_map, test_json_decode_refuses)
{
    TypeMap m;
    zassert_not_null(decodeText("{\"buttons\":[]}", m));
    zassert_not_null(decodeText("{\"typeId\":70000}", m));
    zassert_not_null(decodeText("{\"typeId\":1,\"buttons\":[\"estop\"]}", m));
    zassert_not_null(decodeText("{\"typeId\":1,\"buttons\":[\"zHome\"]}", m));
    zassert_not_null(decodeText("{\"typeId\":1,\"leds\":[\"stop\"]}", m));
    zassert_not_null(decodeText("{\"typeId\":1,\"encoders\":[{\"target\":\"spindle\"}]}", m));
}

ZTEST(pendant_map, test_json_encode_round_trip)
{
    Store store;
    TypeMap a = typeMap(9);
    a.encoders[0] = {EncoderTarget::FeedOverride, true};
    a.buttons[2] = Fn::Mist;
    a.leds[1] = Fn::EstopOut;
    put(store, a);
    PendantMapJson::Connected pendant = {true, 9, 3, 2, 2, true};
    int len = PendantMapJson::encode(store, pendant, g_json, sizeof(g_json));
    zassert_true(len > 0);
    zassert_not_null(strstr(g_json, "\"pendant\":{\"connected\":true,\"typeId\":9,\"encoders\":3,\"buttons\":2,\"leds\":2,\"ota\":true}"));
    zassert_not_null(strstr(g_json, "{\"id\":\"pendantOta\",\"features\":[]}"));
    zassert_not_null(strstr(g_json, "\"buttons\":[\"\",\"\",\"mist\"]"));
    zassert_not_null(strstr(g_json, "\"rapidEncoder\""));
    zassert_not_null(strstr(g_json, "\"ledTargets\":[{\"id\":\"handwheelFine\",\"features\":[]},"
                                    "{\"id\":\"runningOut\",\"features\":[]},{\"id\":\"estopOut\",\"features\":[]},"
                                    "{\"id\":\"mistOut\",\"features\":[]}]"));
    zassert_is_null(strstr(g_json, "{\"id\":\"zMotor\""));

    const char *types = strstr(g_json, "\"types\":[");
    zassert_not_null(types);
    char *typeStart = strchr(g_json + (types - g_json), '{');
    char *typeEnd = strstr(typeStart, "]}");
    zassert_not_null(typeEnd);
    typeEnd[2] = '\0';
    TypeMap back;
    zassert_is_null(PendantMapJson::decode(typeStart, strlen(typeStart), back, g_err, sizeof(g_err)), "%s", g_err);
    zassert_equal(back.typeId, 9);
    zassert_equal(back.encoders[0].target, EncoderTarget::FeedOverride);
    zassert_true(back.encoders[0].invert);
    zassert_equal(back.buttons[2], Fn::Mist);
    zassert_equal(back.leds[1], Fn::EstopOut);
}

ZTEST(pendant_map, test_layer2_targets)
{
    TypeMap m = typeMap(1);
    m.encoders[0] = {EncoderTarget::ZHandwheel, true, EncoderTarget::RapidSpeed};
    m.encoders[1] = {EncoderTarget::XHandwheel, false, EncoderTarget::None};
    m.buttons[0] = LAYER2;
    m.buttons[1] = Fn::Stop;
    m.buttons2[1] = Fn::Home;
    m.buttons[2] = Fn::JogZPlus;
    zassert_equal(m.encoderTarget(0, false), EncoderTarget::ZHandwheel);
    zassert_equal(m.encoderTarget(0, true), EncoderTarget::RapidSpeed);
    zassert_equal(m.encoderTarget(1, true), EncoderTarget::XHandwheel);
    zassert_equal(m.buttonFn(0, false), NONE);
    zassert_equal(m.buttonFn(0, true), NONE);
    zassert_equal(m.buttonFn(1, true), Fn::Home);
    zassert_equal(m.buttonFn(2, true), Fn::JogZPlus);
    zassert_true(m.feeds(EncoderTarget::RapidSpeed));
    zassert_false(m.feeds(EncoderTarget::JogStep));

    PendantLink::Inputs inputs;
    zassert_false(m.layer2Held(inputs, 3));
    inputs.buttons[1] = 1;
    zassert_false(m.layer2Held(inputs, 3));
    inputs.buttons[0] = 3;
    zassert_true(m.layer2Held(inputs, 3));
    zassert_false(m.layer2Held(inputs, 0));
}

ZTEST(pendant_map, test_remove_features_layer2)
{
    TypeMap m = typeMap(1);
    m.encoders[0] = {EncoderTarget::RapidSpeed, true, EncoderTarget::XHandwheel};
    m.encoders[1] = {EncoderTarget::XHandwheel, true, EncoderTarget::None};
    m.buttons[0] = LAYER2;
    m.buttons2[1] = Fn::JogXPlus;
    zassert_true(removeFeatures(m, PinMap::featureBit(PinMap::Feature::XMotor)));
    zassert_equal(m.encoders[0].target, EncoderTarget::RapidSpeed);
    zassert_equal(m.encoders[0].target2, EncoderTarget::None);
    zassert_true(m.encoders[0].invert);
    zassert_equal(m.encoders[1].target, EncoderTarget::None);
    zassert_false(m.encoders[1].invert);
    zassert_equal(m.buttons[0], LAYER2);
    zassert_equal(m.buttons2[1], NONE);
}

ZTEST(pendant_map, test_stored_layer2)
{
    Store store;
    TypeMap a = typeMap(3);
    a.encoders[0] = {EncoderTarget::ZHandwheel, false, EncoderTarget::FeedOverride};
    a.buttons[0] = LAYER2;
    a.buttons2[1] = Fn::Mist;
    put(store, a);
    toStored(store, g_stored);
    Store back;
    g_warnings = 0;
    zassert_true(fromStored(g_stored, back, countWarning));
    zassert_equal(g_warnings, 0);
    const TypeMap *m = find(back, 3);
    zassert_equal(m->encoders[0].target2, EncoderTarget::FeedOverride);
    zassert_equal(m->buttons[0], LAYER2);
    zassert_equal(m->buttons2[1], Fn::Mist);

    strcpy(g_stored.types[0].buttons2[2], LAYER2_ID);
    zassert_true(fromStored(g_stored, back, countWarning));
    zassert_equal(g_warnings, 1);
    zassert_equal(find(back, 3)->buttons2[2], NONE);
}

ZTEST(pendant_map, test_json_layer2)
{
    TypeMap m;
    zassert_is_null(decodeText("{\"typeId\":2,\"encoders\":[{\"target\":\"zHandwheel\",\"target2\":\"rapidEncoder\"}],"
                               "\"buttons\":[\"layer2\",\"stop\"],\"buttons2\":[\"\",\"home\"]}",
                               m),
                    "%s", g_err);
    zassert_equal(m.encoders[0].target2, EncoderTarget::RapidSpeed);
    zassert_equal(m.buttons[0], LAYER2);
    zassert_equal(m.buttons2[0], NONE);
    zassert_equal(m.buttons2[1], Fn::Home);

    TypeMap refused;
    zassert_not_null(decodeText("{\"typeId\":1,\"buttons2\":[\"layer2\"]}", refused));
    zassert_not_null(decodeText("{\"typeId\":1,\"buttons\":[\"layer2\"],\"buttons2\":[\"stop\"]}", refused));
    zassert_not_null(decodeText("{\"typeId\":1,\"encoders\":[{\"target2\":\"spindle\"}]}", refused));

    Store store;
    m.leds[0] = Fn::MistOut;
    put(store, m);
    PendantMapJson::Connected pendant = {};
    zassert_true(PendantMapJson::encode(store, pendant, g_json, sizeof(g_json)) > 0);
    zassert_not_null(strstr(g_json, "\"encoders\":[{\"target\":\"zHandwheel\",\"target2\":\"rapidEncoder\",\"invert\":false}]"));
    zassert_not_null(strstr(g_json, "\"buttons\":[\"layer2\",\"stop\"],\"buttons2\":[\"\",\"home\"]"));
    zassert_is_null(strstr(g_json, "{\"id\":\"layer2\""));

    int len = PendantMapJson::encodeBackup(store, g_json, sizeof(g_json));
    zassert_true(len > 0);
    Store back;
    zassert_is_null(PendantMapJson::decodeBackup(g_json, (size_t)len, back, g_err, sizeof(g_err)), "%s", g_err);
    zassert_equal(find(back, 2)->encoders[0].target2, EncoderTarget::RapidSpeed);
    zassert_equal(find(back, 2)->buttons[0], LAYER2);
    zassert_equal(find(back, 2)->buttons2[1], Fn::Home);
}

ZTEST(pendant_map, test_unused_ids)
{
    zassert_str_equal(fnId(UNUSED), UNUSED_ID);
    zassert_equal(findButtonFn(UNUSED_ID), (int)UNUSED);
    zassert_str_equal(encoderTargetId(EncoderTarget::Unused), UNUSED_ID);
    zassert_equal(findEncoderTarget(UNUSED_ID), (int)EncoderTarget::Unused);
    zassert_true(layer2ButtonAllowed(UNUSED));
    zassert_false(baseButtonAllowed(UNUSED));
    zassert_false(buttonAllowed(UNUSED));
    zassert_false(ledAllowed(UNUSED));
}

ZTEST(pendant_map, test_unused_layer2_does_nothing)
{
    TypeMap m = typeMap(1);
    m.encoders[0] = {EncoderTarget::ZHandwheel, false, EncoderTarget::Unused};
    m.buttons[1] = Fn::Stop;
    m.buttons2[1] = UNUSED;
    zassert_equal(m.encoderTarget(0, false), EncoderTarget::ZHandwheel);
    zassert_equal(m.encoderTarget(0, true), EncoderTarget::None);
    zassert_equal(m.buttonFn(1, false), Fn::Stop);
    zassert_equal(m.buttonFn(1, true), NONE);
    zassert_true(m.feeds(EncoderTarget::ZHandwheel));
}

ZTEST(pendant_map, test_stored_unused)
{
    Store store;
    TypeMap a = typeMap(4);
    a.encoders[0] = {EncoderTarget::XHandwheel, false, EncoderTarget::Unused};
    a.buttons[1] = Fn::Stop;
    a.buttons2[1] = UNUSED;
    put(store, a);
    toStored(store, g_stored);
    Store back;
    g_warnings = 0;
    zassert_true(fromStored(g_stored, back, countWarning));
    zassert_equal(g_warnings, 0);
    const TypeMap *m = find(back, 4);
    zassert_equal(m->encoders[0].target2, EncoderTarget::Unused);
    zassert_equal(m->buttons2[1], UNUSED);

    strcpy(g_stored.types[0].encoders[1].target, UNUSED_ID);
    strcpy(g_stored.types[0].buttons[2], UNUSED_ID);
    zassert_true(fromStored(g_stored, back, countWarning));
    zassert_equal(find(back, 4)->encoders[1].target, EncoderTarget::None);
    zassert_equal(find(back, 4)->buttons[2], NONE);
    zassert_equal(g_warnings, 1);
}

ZTEST(pendant_map, test_json_unused)
{
    TypeMap m;
    zassert_is_null(decodeText("{\"typeId\":2,\"encoders\":[{\"target\":\"zHandwheel\",\"target2\":\"unused\"}],"
                               "\"buttons\":[\"stop\"],\"buttons2\":[\"unused\"]}",
                               m),
                    "%s", g_err);
    zassert_equal(m.encoders[0].target2, EncoderTarget::Unused);
    zassert_equal(m.buttons2[0], UNUSED);
    zassert_not_null(decodeText("{\"typeId\":2,\"encoders\":[{\"target\":\"unused\"}]}", m));
    zassert_not_null(decodeText("{\"typeId\":2,\"buttons\":[\"unused\"]}", m));

    Store store;
    TypeMap a = typeMap(2);
    a.encoders[0] = {EncoderTarget::ZHandwheel, false, EncoderTarget::Unused};
    a.buttons[0] = Fn::Stop;
    a.buttons2[0] = UNUSED;
    put(store, a);
    PendantMapJson::Connected pendant = {false, 0, 0, 0, 0, false};
    zassert_true(PendantMapJson::encode(store, pendant, g_json, sizeof(g_json)) > 0);
    zassert_not_null(strstr(g_json, "\"target2\":\"unused\""));
    zassert_not_null(strstr(g_json, "\"buttons2\":[\"unused\"]"));
    zassert_is_null(strstr(g_json, "{\"id\":\"unused\""));
}

ZTEST(pendant_map, test_new_switch_targets)
{
    zassert_true(buttonAllowed(Fn::PrepareStart));
    zassert_true(buttonAllowed(Fn::OverridesReset));
    zassert_true(buttonAllowed(Fn::HandwheelFine));
    zassert_true(layer2ButtonAllowed(Fn::PrepareStart));
    zassert_true(ledAllowed(Fn::HandwheelFine));
    zassert_false(ledAllowed(Fn::PrepareStart));
    zassert_false(ledAllowed(Fn::OverridesReset));
}
