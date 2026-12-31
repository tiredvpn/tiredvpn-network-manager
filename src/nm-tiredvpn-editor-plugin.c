/* SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Core NMVpnEditorPlugin for TiredVPN. No GTK dependency: safe to load in
 * headless tools (nmcli). The GUI editor lives in a separate .so that this
 * plugin dlopen()s from get_editor().
 */

#include <gmodule.h>
#include <string.h>

#include <NetworkManager.h>

#include "nm-tiredvpn-editor-plugin.h"
#include "nm-tiredvpn-service-defines.h"
#include "nm-tiredvpn-uri.h"

/* Name of the GTK editor .so, resolved in $libdir/NetworkManager. */
#define TIREDVPN_EDITOR_SO "libnm-vpn-plugin-tiredvpn-editor.so"

static void tiredvpn_editor_plugin_interface_init (NMVpnEditorPluginInterface *iface);

enum {
	PROP_0,
	PROP_NAME,
	PROP_DESC,
	PROP_SERVICE,
};

typedef struct {
	GObject parent;
} TiredvpnEditorPlugin;

typedef struct {
	GObjectClass parent;
} TiredvpnEditorPluginClass;

G_DEFINE_TYPE_EXTENDED (TiredvpnEditorPlugin, tiredvpn_editor_plugin, G_TYPE_OBJECT, 0,
	G_IMPLEMENT_INTERFACE (NM_TYPE_VPN_EDITOR_PLUGIN,
	                       tiredvpn_editor_plugin_interface_init))

/*****************************************************************************/

static NMVpnEditorPluginCapability
get_capabilities (NMVpnEditorPlugin *plugin)
{
	return NM_VPN_EDITOR_PLUGIN_CAPABILITY_IMPORT
	     | NM_VPN_EDITOR_PLUGIN_CAPABILITY_EXPORT;
}

static NMVpnEditor *
get_editor (NMVpnEditorPlugin *plugin, NMConnection *connection, GError **error)
{
	GModule *module;
	NMVpnEditor *(*factory) (NMVpnEditorPlugin *, NMConnection *, GError **);
	g_autofree char *path = NULL;

	/* GTK3 and GTK4 cannot coexist. Probe the host without linking either. */
	GModule *host = g_module_open (NULL, 0);
	gpointer symbol = NULL;
	gboolean gtk4 = host && g_module_symbol (host, "gtk_window_set_child", &symbol);
	if (host)
		g_module_close (host);
	path = g_build_filename (PLUGINDIR, gtk4 ? "libnm-gtk4-vpn-plugin-tiredvpn-editor.so"
	                                        : TIREDVPN_EDITOR_SO, NULL);
	module = g_module_open (path, G_MODULE_BIND_LAZY | G_MODULE_BIND_LOCAL);
	if (!module) {
		g_set_error (error, NM_VPN_PLUGIN_ERROR, NM_VPN_PLUGIN_ERROR_FAILED,
		             "could not load VPN GUI editor: %s", g_module_error ());
		return NULL;
	}

	if (!g_module_symbol (module, "nm_vpn_editor_factory_tiredvpn",
	                      (gpointer *) &factory)) {
		g_set_error (error, NM_VPN_PLUGIN_ERROR, NM_VPN_PLUGIN_ERROR_FAILED,
		             "GUI editor missing factory: %s", g_module_error ());
		g_module_close (module);
		return NULL;
	}
	g_module_make_resident (module);
	return factory (plugin, connection, error);
}

static void
get_property (GObject *object, guint prop_id, GValue *value, GParamSpec *pspec)
{
	switch (prop_id) {
	case PROP_NAME:
		g_value_set_string (value, "TiredVPN");
		break;
	case PROP_DESC:
		g_value_set_string (value, "DPI-resistant VPN for censored networks.");
		break;
	case PROP_SERVICE:
		g_value_set_string (value, NM_DBUS_SERVICE_TIREDVPN);
		break;
	default:
		G_OBJECT_WARN_INVALID_PROPERTY_ID (object, prop_id, pspec);
		break;
	}
}

/*****************************************************************************/
/* Import / export tired:// files. */

static NMConnection *
import_from_file (NMVpnEditorPlugin *plugin, const char *path, GError **error)
{
	g_autofree char *contents = NULL;
	g_autofree char *uri = NULL;
	TiredvpnUri *parsed;
	NMConnection *connection;
	NMSettingConnection *s_con;
	NMSettingVpn *s_vpn;

	if (!g_file_get_contents (path, &contents, NULL, error))
		return NULL;
	uri = g_strdup (g_strstrip (contents));

	parsed = tiredvpn_uri_parse (uri, error);
	if (!parsed)
		return NULL;

	connection = nm_simple_connection_new ();

	s_con = NM_SETTING_CONNECTION (nm_setting_connection_new ());
	g_object_set (s_con,
	              NM_SETTING_CONNECTION_ID, parsed->server,
	              NM_SETTING_CONNECTION_TYPE, NM_SETTING_VPN_SETTING_NAME,
	              NULL);
	nm_connection_add_setting (connection, NM_SETTING (s_con));

	s_vpn = NM_SETTING_VPN (nm_setting_vpn_new ());
	g_object_set (s_vpn, NM_SETTING_VPN_SERVICE_TYPE, NM_DBUS_SERVICE_TIREDVPN, NULL);
	nm_setting_vpn_add_data_item (s_vpn, NM_TIREDVPN_KEY_SERVER, parsed->server);
	if (parsed->strategy && *parsed->strategy)
		nm_setting_vpn_add_data_item (s_vpn, NM_TIREDVPN_KEY_STRATEGY, parsed->strategy);
	if (parsed->secret && *parsed->secret)
		nm_setting_vpn_add_secret (s_vpn, NM_TIREDVPN_KEY_SECRET, parsed->secret);
	nm_connection_add_setting (connection, NM_SETTING (s_vpn));

	tiredvpn_uri_free (parsed);
	return connection;
}

static gboolean
export_to_file (NMVpnEditorPlugin *plugin, const char *path,
                NMConnection *connection, GError **error)
{
	NMSettingVpn *s_vpn;
	const char *server, *strategy, *secret;
	g_autofree char *uri = NULL;

	s_vpn = nm_connection_get_setting_vpn (connection);
	if (!s_vpn) {
		g_set_error_literal (error, NM_VPN_PLUGIN_ERROR, NM_VPN_PLUGIN_ERROR_FAILED,
		                     "connection is not a VPN connection");
		return FALSE;
	}
	server   = nm_setting_vpn_get_data_item (s_vpn, NM_TIREDVPN_KEY_SERVER);
	strategy = nm_setting_vpn_get_data_item (s_vpn, NM_TIREDVPN_KEY_STRATEGY);
	secret   = nm_setting_vpn_get_secret (s_vpn, NM_TIREDVPN_KEY_SECRET);

	if (!g_strcmp0 (server, "megaunit")) {
		g_set_error_literal (error, NM_VPN_PLUGIN_ERROR, NM_VPN_PLUGIN_ERROR_FAILED,
		                     "System Megaunit profiles cannot be exported as a server URI");
		return FALSE;
	}
	if (!secret || !*secret) {
		g_set_error_literal (error, NM_VPN_PLUGIN_ERROR, NM_VPN_PLUGIN_ERROR_FAILED,
		                     "Cannot export without a shared secret");
		return FALSE;
	}
	uri = tiredvpn_uri_build (server, secret, strategy);
	return g_file_set_contents_full (path, uri, -1, G_FILE_SET_CONTENTS_CONSISTENT, 0600, error);
}

static char *
get_suggested_filename (NMVpnEditorPlugin *plugin, NMConnection *connection)
{
	NMSettingConnection *s_con = nm_connection_get_setting_connection (connection);
	const char *id = s_con ? nm_setting_connection_get_id (s_con) : NULL;

	return g_strdup_printf ("%s.tiredvpn", (id && *id) ? id : "tiredvpn");
}

/*****************************************************************************/

static void
tiredvpn_editor_plugin_init (TiredvpnEditorPlugin *plugin)
{
}

static void
tiredvpn_editor_plugin_class_init (TiredvpnEditorPluginClass *klass)
{
	GObjectClass *object_class = G_OBJECT_CLASS (klass);

	object_class->get_property = get_property;

	g_object_class_override_property (object_class, PROP_NAME,
	                                  NM_VPN_EDITOR_PLUGIN_NAME);
	g_object_class_override_property (object_class, PROP_DESC,
	                                  NM_VPN_EDITOR_PLUGIN_DESCRIPTION);
	g_object_class_override_property (object_class, PROP_SERVICE,
	                                  NM_VPN_EDITOR_PLUGIN_SERVICE);
}

static void
tiredvpn_editor_plugin_interface_init (NMVpnEditorPluginInterface *iface)
{
	iface->get_editor = get_editor;
	iface->get_capabilities = get_capabilities;
	iface->import_from_file = import_from_file;
	iface->export_to_file = export_to_file;
	iface->get_suggested_filename = get_suggested_filename;
}

/*****************************************************************************/

G_MODULE_EXPORT NMVpnEditorPlugin *
nm_vpn_editor_plugin_factory (GError **error)
{
	return g_object_new (TIREDVPN_TYPE_EDITOR_PLUGIN, NULL);
}
