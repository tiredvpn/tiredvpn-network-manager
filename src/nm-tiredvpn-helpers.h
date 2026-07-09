/* SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Validation helpers shared by the service daemon and the editor plugins.
 */

#ifndef NM_TIREDVPN_HELPERS_H
#define NM_TIREDVPN_HELPERS_H

#include <glib.h>

/* Returns TRUE when @value is a valid "host:port" (IPv4/hostname) endpoint. */
gboolean tiredvpn_validate_server (const char *value);

/* Returns TRUE when @value is "[addr]:port" IPv6 endpoint. */
gboolean tiredvpn_validate_server_v6 (const char *value);

/* Returns TRUE when @value is a comma-separated list of CIDRs (or empty). */
gboolean tiredvpn_validate_routes (const char *value);

/* Returns TRUE when @value parses as an int in [1280, 9000] (or empty). */
gboolean tiredvpn_validate_mtu (const char *value);

#endif /* NM_TIREDVPN_HELPERS_H */
