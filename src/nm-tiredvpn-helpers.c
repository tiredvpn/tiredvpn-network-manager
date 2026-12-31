/* SPDX-License-Identifier: GPL-2.0-or-later */

#include "nm-tiredvpn-helpers.h"

#include <stdlib.h>
#include <string.h>

/* Split "host:port" on the LAST colon so IPv6-in-brackets and hostnames both
 * work. Fills host and port (caller frees). Returns FALSE on malformed input. */
static gboolean
split_host_port (const char *value, char **host, char **port)
{
	const char *colon;

	if (!value || !*value)
		return FALSE;

	colon = strrchr (value, ':');
	if (!colon || colon == value || !colon[1])
		return FALSE;

	if (host)
		*host = g_strndup (value, colon - value);
	if (port)
		*port = g_strdup (colon + 1);
	return TRUE;
}

static gboolean
port_ok (const char *port)
{
	char *end = NULL;
	long p;

	if (!port || !*port)
		return FALSE;
	p = strtol (port, &end, 10);
	return end && *end == '\0' && p > 0 && p <= 65535;
}

gboolean
tiredvpn_validate_server (const char *value)
{
	g_autofree char *host = NULL;
	g_autofree char *port = NULL;

	if (!split_host_port (value, &host, &port))
		return FALSE;
	if (!port_ok (port) || strspn (port, "0123456789") != strlen (port))
		return FALSE;
	if (*host == '[' && g_str_has_suffix (host, "]")) {
		host[strlen (host) - 1] = '\0';
		return strchr (host, ':') && g_hostname_is_ip_address (host + 1);
	}
	return strspn (host, G_CSET_A_2_Z G_CSET_a_2_z G_CSET_DIGITS "-._") == strlen (host);
}

gboolean
tiredvpn_validate_server_v6 (const char *value)
{
	const char *close;

	if (!value || !*value)
		return TRUE; /* optional */
	if (value[0] != '[')
		return FALSE;
	close = strchr (value, ']');
	if (!close || close[1] != ':')
		return FALSE;
	return port_ok (close + 2);
}

gboolean
tiredvpn_validate_routes (const char *value)
{
	g_auto (GStrv) parts = NULL;
	guint i;

	if (!value || !*value)
		return TRUE; /* empty -> default full tunnel applied later */

	parts = g_strsplit (value, ",", -1);
	for (i = 0; parts[i]; i++) {
		g_autofree char *tok = g_strdup (g_strstrip (parts[i]));
		char *slash;
		char *end = NULL;
		long prefix;

		if (!*tok)
			return FALSE;
		slash = strchr (tok, '/');
		if (!slash)
			return FALSE; /* require explicit CIDR */
		*slash = '\0';
		prefix = strtol (slash + 1, &end, 10);
		if (!g_ascii_isdigit (slash[1]) || *end || prefix < 0 || prefix > 32)
			return FALSE;
		if (strchr (tok, ':') || !g_hostname_is_ip_address (tok) ||
		    (prefix == 0 && strcmp (tok, "0.0.0.0") != 0))
			return FALSE;
	}
	return TRUE;
}

gboolean
tiredvpn_validate_mtu (const char *value)
{
	char *end = NULL;
	long mtu;

	if (!value || !*value)
		return TRUE; /* default applied later */
	mtu = strtol (value, &end, 10);
	return end && *end == '\0' && mtu >= 1280 && mtu <= 9000;
}
