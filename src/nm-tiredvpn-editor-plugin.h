/* SPDX-License-Identifier: GPL-2.0-or-later */

#ifndef NM_TIREDVPN_EDITOR_PLUGIN_H
#define NM_TIREDVPN_EDITOR_PLUGIN_H

#include <glib-object.h>

#define TIREDVPN_TYPE_EDITOR_PLUGIN (tiredvpn_editor_plugin_get_type ())

GType tiredvpn_editor_plugin_get_type (void);

/* Symbol dlopen()ed by nm-connection-editor / GNOME / nmcli. */
typedef struct _NMVpnEditorPlugin NMVpnEditorPlugin;
NMVpnEditorPlugin *nm_vpn_editor_plugin_factory (GError **error);

#endif /* NM_TIREDVPN_EDITOR_PLUGIN_H */
