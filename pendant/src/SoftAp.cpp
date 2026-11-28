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
#include "SoftAp.hpp"
#include <string.h>
#include <zephyr/logging/log.h>
#include <zephyr/net/dhcpv4_server.h>
#include <zephyr/net/net_if.h>
#include <zephyr/net/wifi_mgmt.h>

LOG_MODULE_REGISTER(soft_ap, LOG_LEVEL_INF);

namespace
{
    constexpr const char *ADDRESS = "192.168.4.1";
    constexpr const char *NETMASK = "255.255.255.0";
    constexpr uint8_t DHCP_POOL_OFFSET = 10;
}

namespace SoftAp
{
    bool begin(const char *ssid)
    {
        struct net_if *iface = net_if_get_wifi_sap();
        if (!iface) {
            LOG_ERR("no AP interface");
            return false;
        }
        net_in_addr addr;
        net_in_addr netmask;
        net_addr_pton(NET_AF_INET, ADDRESS, &addr);
        net_addr_pton(NET_AF_INET, NETMASK, &netmask);
        net_if_ipv4_set_gw(iface, &addr);
        net_if_ipv4_addr_add(iface, &addr, NET_ADDR_MANUAL, 0);
        net_if_ipv4_set_netmask_by_addr(iface, &addr, &netmask);

        net_in_addr poolStart = addr;
        poolStart.s4_addr[3] += DHCP_POOL_OFFSET;
        if (net_dhcpv4_server_start(iface, &poolStart) != 0) {
            LOG_WRN("DHCP server failed to start");
        }

        wifi_connect_req_params params = {};
        params.ssid = (const uint8_t *)ssid;
        params.ssid_length = (uint8_t)strlen(ssid);
        params.security = WIFI_SECURITY_TYPE_NONE;
        params.channel = WIFI_CHANNEL_ANY;
        params.band = WIFI_FREQ_BAND_2_4_GHZ;
        if (net_mgmt(NET_REQUEST_WIFI_AP_ENABLE, iface, &params, sizeof(params)) != 0) {
            LOG_ERR("AP enable failed");
            return false;
        }
        LOG_INF("AP '%s' up at %s", ssid, ADDRESS);
        return true;
    }
}
