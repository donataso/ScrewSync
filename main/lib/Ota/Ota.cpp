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
#include "Ota.hpp"
#include <string.h>
#include <zephyr/dfu/flash_img.h>
#include <zephyr/dfu/mcuboot.h>
#include <zephyr/logging/log.h>
#include <zephyr/storage/flash_map.h>

LOG_MODULE_REGISTER(ota, LOG_LEVEL_INF);

#ifndef FW_VERSION
#define FW_VERSION "dev"
#endif

#define OTA_SELFTEST_MS 10000

namespace
{
    struct flash_img_context g_ctx;
    bool g_active = false;
    bool g_confirmed = true; // becomes false in begin() if this boot is still in test mode
    uint32_t g_bootMs = 0;
    bool (*g_flashingHook)(bool) = nullptr;
    uint16_t g_requiredTlvType = 0;
    const char *g_requiredTlvValue = nullptr;

    constexpr uint32_t IMAGE_MAGIC = 0x96f3b83d;
    constexpr uint16_t PROTECTED_TLV_MAGIC = 0x6908;

    bool readAt(const struct flash_area *fa, off_t off, void *buf, size_t len)
    {
        return flash_area_read(fa, off, buf, len) == 0;
    }

    bool hasProtectedTlv(const struct flash_area *fa, uint16_t type, const char *value)
    {
        off_t start = (off_t)boot_get_image_start_offset(fa->fa_id);
        uint8_t hdr[16];
        if (!readAt(fa, start, hdr, sizeof(hdr))) {
            return false;
        }
        uint32_t magic;
        uint16_t hdrSize;
        uint32_t imgSize;
        memcpy(&magic, &hdr[0], 4);
        memcpy(&hdrSize, &hdr[8], 2);
        memcpy(&imgSize, &hdr[12], 4);
        if (magic != IMAGE_MAGIC) {
            return false;
        }
        off_t info = start + hdrSize + (off_t)imgSize;
        uint16_t tlvInfo[2];
        if (!readAt(fa, info, tlvInfo, sizeof(tlvInfo)) || tlvInfo[0] != PROTECTED_TLV_MAGIC) {
            return false;
        }
        size_t valueLen = strlen(value);
        off_t end = info + tlvInfo[1];
        for (off_t pos = info + (off_t)sizeof(tlvInfo); pos + 4 <= end;) {
            uint16_t entry[2];
            if (!readAt(fa, pos, entry, sizeof(entry))) {
                return false;
            }
            if (entry[0] == type && entry[1] == valueLen) {
                char found[64];
                return valueLen <= sizeof(found) && readAt(fa, pos + 4, found, valueLen) &&
                       memcmp(found, value, valueLen) == 0;
            }
            pos += 4 + entry[1];
        }
        return false;
    }

    bool productMatches()
    {
        if (!g_requiredTlvValue) {
            return true;
        }
        const struct flash_area *fa;
        if (flash_area_open(flash_img_get_upload_slot(), &fa) != 0) {
            return false;
        }
        bool ok = hasProtectedTlv(fa, g_requiredTlvType, g_requiredTlvValue);
        flash_area_close(fa);
        if (!ok) {
            LOG_ERR("ota: image is not a %s image", g_requiredTlvValue);
        }
        return ok;
    }

    bool setFlashing(bool flashing)
    {
        return !g_flashingHook || g_flashingHook(flashing);
    }
}

namespace Ota
{
    void setFlashingHook(bool (*hook)(bool flashing))
    {
        g_flashingHook = hook;
    }

    void requireTlv(uint16_t type, const char *value)
    {
        g_requiredTlvType = type;
        g_requiredTlvValue = value;
    }

    void begin()
    {
        g_confirmed = boot_is_img_confirmed();
        if (!g_confirmed) {
            LOG_INF("ota: booted into new image %s, confirming after %u ms uptime", FW_VERSION, OTA_SELFTEST_MS);
        } else {
            LOG_INF("ota: booted into already-confirmed image %s (no swap pending)", FW_VERSION);
        }
    }

    bool writeChunk(const uint8_t *data, size_t len)
    {
        if (!g_active) {
            // The hook is the per-chunk recheck's backstop in case the
            // machine starts in the same tick the caller's own check passed.
            if (!setFlashing(true)) {
                return false;
            }
            // Erases the whole secondary slot up front, in one shot, instead of
            // CONFIG_STREAM_FLASH_ERASE's per-4KB-sector erase as data streams in --
            // same end result (a clean slot to write into), much less time spent
            // erasing overall on this chip.
            if (boot_erase_img_bank(flash_img_get_upload_slot()) != 0) {
                setFlashing(false);
                return false;
            }
            if (flash_img_init(&g_ctx) != 0) {
                setFlashing(false);
                return false;
            }
            g_active = true;
        }
        return flash_img_buffered_write(&g_ctx, data, len, false) == 0;
    }

    bool finish()
    {
        if (!g_active) {
            return false;
        }
        bool ok = flash_img_buffered_write(&g_ctx, nullptr, 0, true) == 0;
        g_active = false;
        setFlashing(false);
        if (!ok) {
            return false;
        }

        const struct flash_area *fa;
        if (flash_area_open(flash_img_get_upload_slot(), &fa) == 0) {
            uint8_t hdr[32];
            int rc = flash_area_read(fa, 4096, hdr, sizeof(hdr));
            flash_area_close(fa);
            if (rc == 0) {
                uint32_t magic, loadAddr, imgSize, flags;
                uint16_t hdrSize, tlvSize;
                memcpy(&magic, &hdr[0], 4);
                memcpy(&loadAddr, &hdr[4], 4);
                memcpy(&hdrSize, &hdr[8], 2);
                memcpy(&tlvSize, &hdr[10], 2);
                memcpy(&imgSize, &hdr[12], 4);
                memcpy(&flags, &hdr[16], 4);
                LOG_INF("ota: header magic=0x%08x load_addr=0x%08x hdr_size=%u tlv_size=%u img_size=%u flags=0x%08x",
                        magic, loadAddr, hdrSize, tlvSize, imgSize, flags);
            } else {
                LOG_WRN("ota: readback failed: %d", rc);
            }
        }

        if (!productMatches()) {
            return false;
        }
        return boot_request_upgrade(0) == 0; // test mode -- confirmed only after selfTestTick()
    }

    void abort()
    {
        g_active = false;
        setFlashing(false);
    }

    bool isConfirmed()
    {
        return g_confirmed;
    }

    bool isActive()
    {
        return g_active;
    }

    void selfTestTick(uint32_t nowMs)
    {
        if (g_confirmed) {
            return;
        }
        if (g_bootMs == 0) {
            g_bootMs = nowMs ? nowMs : 1;
        }
        if (nowMs - g_bootMs < OTA_SELFTEST_MS) {
            return;
        }
        if (boot_write_img_confirmed() == 0) {
            g_confirmed = true;
            LOG_INF("ota: new image confirmed");
        }
    }
}
