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
#include "OtaMode.hpp"
#include "Io.hpp"
#include "Ota.hpp"
#include "PendantLink.hpp"
#include "SoftAp.hpp"
#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/net/http/server.h>
#include <zephyr/net/http/service.h>
#include <zephyr/sys/reboot.h>

LOG_MODULE_REGISTER(ota_mode, LOG_LEVEL_INF);

namespace
{
    constexpr const char *SSID = "ScrewSync-Pendant";
    constexpr int32_t TICK_MS = 5;
    constexpr int64_t BLINK_HALF_PERIOD_MS = 1000;
    constexpr int32_t REBOOT_DELAY_MS = 300;

    constexpr char PAGE[] =
        "<!doctype html><html><head><meta charset=utf-8>"
        "<meta name=viewport content='width=device-width,initial-scale=1'>"
        "<title>ScrewSync pendant</title></head><body style='font-family:sans-serif;margin:16px'>"
        "<h3>Pendant firmware update</h3>"
        "<p>Select the signed pendant image (zephyr.signed.bin). Push any pendant button to cancel.</p>"
        "<input type=file id=f> <button id=b>Upload</button><p id=s></p>"
        "<script>"
        "b.onclick=()=>{const x=f.files[0];if(!x)return;b.disabled=true;s.textContent='Uploading...';"
        "fetch('/update',{method:'POST',body:x}).then(r=>r.text()).then(t=>s.textContent=t)"
        ".catch(e=>s.textContent='Failed: '+e).finally(()=>b.disabled=false)}"
        "</script></body></html>";

    uint16_t g_port = 80;

    void rebootWork(struct k_work *)
    {
        sys_reboot(SYS_REBOOT_WARM);
    }
    K_WORK_DELAYABLE_DEFINE(g_rebootWork, rebootWork);

    struct Upload
    {
        bool receiving = false;
        // The server may call again after the final chunk was answered; ignored until the transaction ends.
        bool done = false;
        const struct http_client_ctx *owner = nullptr;

        void abort()
        {
            Ota::abort();
            receiving = false;
            owner = nullptr;
        }
    };
    Upload g_upload;

    int reply(struct http_response_ctx *response, enum http_status status, const char *body)
    {
        response->status = status;
        response->body = (const uint8_t *)body;
        response->body_len = strlen(body);
        response->final_chunk = true;
        return 0;
    }

    int handleUpdate(struct http_client_ctx *client, enum http_transaction_status status,
                     const struct http_request_ctx *request, struct http_response_ctx *response, void *)
    {
        if (g_upload.done) {
            if (status == HTTP_SERVER_TRANSACTION_ABORTED) {
                g_upload.done = false;
            }
            return 0;
        }
        if (status == HTTP_SERVER_TRANSACTION_ABORTED) {
            if (client == g_upload.owner) {
                g_upload.abort();
            }
            return 0;
        }
        if (g_upload.receiving && client != g_upload.owner) {
            return reply(response, HTTP_409_CONFLICT, "update already in progress\n");
        }
        if (!g_upload.receiving) {
            g_upload.receiving = true;
            g_upload.owner = client;
            LOG_INF("receiving firmware");
        }
        if (request->data_len && !Ota::writeChunk(request->data, request->data_len)) {
            g_upload.abort();
            if (status != HTTP_SERVER_REQUEST_DATA_FINAL) {
                return 0;
            }
            g_upload.done = true;
            return reply(response, HTTP_500_INTERNAL_SERVER_ERROR, "flash write failed\n");
        }
        if (status != HTTP_SERVER_REQUEST_DATA_FINAL) {
            return 0;
        }
        g_upload.receiving = false;
        g_upload.owner = nullptr;
        g_upload.done = true;
        bool ok = Ota::finish();
        LOG_INF("%s", ok ? "flashed, rebooting" : "flash failed");
        if (!ok) {
            return reply(response, HTTP_500_INTERNAL_SERVER_ERROR, "update failed\n");
        }
        k_work_schedule(&g_rebootWork, K_MSEC(REBOOT_DELAY_MS));
        return reply(response, HTTP_200_OK, "ok, rebooting\n");
    }

    struct http_resource_detail_static g_pageDetail = {
        .common = {.bitmask_of_supported_http_methods = BIT(HTTP_GET),
                   .type = HTTP_RESOURCE_TYPE_STATIC,
                   .content_type = "text/html"},
        .static_data = PAGE,
        .static_data_len = sizeof(PAGE) - 1,
    };

    struct http_resource_detail_dynamic g_updateDetail = {
        .common = {.bitmask_of_supported_http_methods = BIT(HTTP_POST), .type = HTTP_RESOURCE_TYPE_DYNAMIC},
        .cb = handleUpdate,
        .user_data = nullptr,
    };

    bool pressed(const PendantLink::Inputs &now, const PendantLink::Inputs &start)
    {
        size_t buttons = Io::layout().total(PendantLink::Channel::Button);
        for (size_t i = 0; i < buttons; i++) {
            if (now.buttons[i] != start.buttons[i] && PendantLink::buttonHeld(now.buttons[i])) {
                return true;
            }
        }
        return false;
    }

    void setLeds(bool on)
    {
        PendantLink::Outputs outputs;
        size_t leds = Io::layout().total(PendantLink::Channel::Led);
        for (size_t i = 0; i < leds; i++) {
            outputs.leds[i] = on;
        }
        Io::setOutputs(outputs);
    }
}

HTTP_SERVICE_DEFINE(PENDANT_HTTP_SERVICE, NULL, &g_port, CONFIG_HTTP_SERVER_MAX_CLIENTS, 4, NULL, NULL, NULL);
HTTP_RESOURCE_DEFINE(PAGE_RESOURCE, PENDANT_HTTP_SERVICE, "/", &g_pageDetail);
HTTP_RESOURCE_DEFINE(UPDATE_RESOURCE, PENDANT_HTTP_SERVICE, "/update", &g_updateDetail);

namespace OtaMode
{
    void run()
    {
        LOG_INF("entering firmware update mode");
        if (SoftAp::begin(SSID)) {
            http_server_start();
        }
        PendantLink::Inputs start;
        Io::sample(start);
        PendantLink::Inputs now = start;
        while (true) {
            int64_t nowMs = k_uptime_get();
            setLeds(nowMs / BLINK_HALF_PERIOD_MS % 2 == 0);
            Io::sample(now);
            if (pressed(now, start)) {
                LOG_INF("button pressed, leaving firmware update mode");
                sys_reboot(SYS_REBOOT_WARM);
            }
            k_sleep(K_MSEC(TICK_MS));
        }
    }
}
