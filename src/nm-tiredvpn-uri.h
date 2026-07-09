/* SPDX-License-Identifier: GPL-2.0-or-later
 *
 * tired:// connection-string parse/build, shared by import/export.
 * Format (see tiredvpn buildConnectionString):
 *   tired://host:port?secret=..&strategy=..&quic=..&quicPort=..&cover=..&fallback=..
 */

#ifndef NM_TIREDVPN_URI_H
#define NM_TIREDVPN_URI_H

#include <glib.h>

typedef struct {
	char *server;   /* host:port          */
	char *secret;   /* shared secret      */
	char *strategy; /* may be "" / "auto" */
} TiredvpnUri;

/* Parse a tired:// URI. Returns NULL and sets @error on failure. Free with
 * tiredvpn_uri_free(). */
TiredvpnUri *tiredvpn_uri_parse (const char *uri, GError **error);

/* Build a tired:// URI from fields (secret/strategy may be NULL). */
char *tiredvpn_uri_build (const char *server, const char *secret, const char *strategy);

void tiredvpn_uri_free (TiredvpnUri *u);

#endif /* NM_TIREDVPN_URI_H */
