/* SPDX-License-Identifier: GPL-2.0-or-later */

#include "nm-tiredvpn-uri.h"

#include <string.h>

void
tiredvpn_uri_free (TiredvpnUri *u)
{
	if (!u)
		return;
	g_free (u->server);
	g_free (u->secret);
	g_free (u->strategy);
	g_free (u);
}

TiredvpnUri *
tiredvpn_uri_parse (const char *uri, GError **error)
{
	const char *rest, *qmark;
	g_autofree char *authority = NULL;
	g_autofree char *query = NULL;
	TiredvpnUri *out;
	g_auto (GStrv) pairs = NULL;
	guint i;

	if (!uri || !g_str_has_prefix (uri, "tired://")) {
		g_set_error_literal (error, G_URI_ERROR, G_URI_ERROR_BAD_SCHEME,
		                     "not a tired:// URI");
		return NULL;
	}
	rest = uri + strlen ("tired://");
	qmark = strchr (rest, '?');
	if (qmark) {
		authority = g_strndup (rest, qmark - rest);
		query = g_strdup (qmark + 1);
	} else {
		authority = g_strdup (rest);
		query = g_strdup ("");
	}
	if (!*authority) {
		g_set_error_literal (error, G_URI_ERROR, G_URI_ERROR_BAD_HOST,
		                     "missing server in tired:// URI");
		return NULL;
	}

	out = g_new0 (TiredvpnUri, 1);
	out->server = g_strdup (authority);

	pairs = g_strsplit (query, "&", -1);
	for (i = 0; pairs && pairs[i]; i++) {
		char *eq = strchr (pairs[i], '=');
		g_autofree char *key = NULL;
		g_autofree char *val = NULL;

		if (!eq)
			continue;
		key = g_strndup (pairs[i], eq - pairs[i]);
		val = g_uri_unescape_string (eq + 1, NULL);
		if (!val)
			continue;
		if (g_strcmp0 (key, "secret") == 0) {
			g_free (out->secret);
			out->secret = g_strdup (val);
		} else if (g_strcmp0 (key, "strategy") == 0) {
			g_free (out->strategy);
			/* treat "auto" as unset */
			out->strategy = (g_strcmp0 (val, "auto") == 0) ? g_strdup ("") : g_strdup (val);
		}
	}
	return out;
}

char *
tiredvpn_uri_build (const char *server, const char *secret, const char *strategy)
{
	g_autofree char *esecret = NULL;
	const char *strat;

	esecret = g_uri_escape_string (secret ? secret : "", NULL, FALSE);
	strat = (strategy && *strategy) ? strategy : "auto";
	return g_strdup_printf ("tired://%s?secret=%s&strategy=%s&fallback=true",
	                        server ? server : "", esecret, strat);
}
