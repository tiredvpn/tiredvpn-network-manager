/* SPDX-License-Identifier: GPL-2.0-or-later
 *
 * TiredVPN NetworkManager plugin - shared service/plugin constants.
 * Keeps the D-Bus service name, VPN type and keyfile [vpn] keys in one place so
 * the service daemon, the core editor plugin and the GUI editor never disagree.
 */

#ifndef NM_TIREDVPN_SERVICE_DEFINES_H
#define NM_TIREDVPN_SERVICE_DEFINES_H

/* D-Bus service + NM VPN service type. Must match the installed .name file and
 * the D-Bus policy file. NM addresses the plugin by this well-known name. */
#define NM_DBUS_SERVICE_TIREDVPN "org.freedesktop.NetworkManager.tiredvpn"
#define NM_DBUS_INTERFACE_TIREDVPN "org.freedesktop.NetworkManager.tiredvpn"
#define NM_DBUS_PATH_TIREDVPN "/org/freedesktop/NetworkManager/tiredvpn"

/* VPN connection [vpn] data keys (keyfile / NMSettingVpn data). */
#define NM_TIREDVPN_KEY_SERVER    "server"     /* host:port (required)          */
#define NM_TIREDVPN_KEY_SERVER_V6 "server-v6"  /* [addr]:port (optional)        */
#define NM_TIREDVPN_KEY_STRATEGY  "strategy"   /* force strategy, empty = auto  */
#define NM_TIREDVPN_KEY_ROUTES    "routes"     /* CIDRs, comma-sep; def 0.0.0.0/0 */
#define NM_TIREDVPN_KEY_MTU       "mtu"        /* tun MTU, default 1400         */
#define NM_TIREDVPN_KEY_DNS       "dns"        /* comma-sep DNS servers (opt)   */
#define NM_TIREDVPN_KEY_PORT_HOP  "port-hop"   /* "yes"/"no" (opt)              */

/* VPN [vpn-secrets] keys. */
#define NM_TIREDVPN_KEY_SECRET    "secret"     /* shared secret                 */

/* Defaults. */
#define NM_TIREDVPN_DEFAULT_MTU     1400
#define NM_TIREDVPN_DEFAULT_ROUTES  "0.0.0.0/0"
/* "%d" lets the kernel pick the first free index (tiredvpn0, tiredvpn1, ...) so
 * the plugin never collides with a manually-run client or a second tunnel. */
#define NM_TIREDVPN_DEFAULT_TUN     "tiredvpn%d"
#define NM_TIREDVPN_LOCAL_IP        "10.8.0.2"
#define NM_TIREDVPN_PEER_IP         "10.8.0.1"
#define NM_TIREDVPN_LOCAL_PREFIX    24

/* Path to the tiredvpn client binary (packaged dependency). Overridable at
 * build time via -Dtiredvpn_bin=. */
#ifndef NM_TIREDVPN_BINARY
#define NM_TIREDVPN_BINARY "/usr/bin/tiredvpn"
#endif

#endif /* NM_TIREDVPN_SERVICE_DEFINES_H */
