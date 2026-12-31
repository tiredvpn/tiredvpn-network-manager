/* SPDX-License-Identifier: GPL-2.0-or-later
 *
 * GTK3 NMVpnEditor for TiredVPN. Loaded (dlopen) by the core plugin's
 * get_editor() only when a GUI front-end (nm-connection-editor / GNOME) asks
 * for one. Builds the settings form and maps it to/from NMSettingVpn.
 */

#include <gmodule.h>
#include <gtk/gtk.h>

#include <NetworkManager.h>

#include "nm-tiredvpn-service-defines.h"
#include "nm-tiredvpn-helpers.h"

#if GTK_MAJOR_VERSION >= 4
#define gtk_entry_get_text(e) gtk_editable_get_text (GTK_EDITABLE (e))
#define gtk_entry_set_text(e,v) gtk_editable_set_text (GTK_EDITABLE (e), v)
#define gtk_toggle_button_get_active(b) gtk_check_button_get_active (GTK_CHECK_BUTTON (b))
#define DIALOG_FILE "nm-tiredvpn-dialog-gtk4.ui"
#else
#define DIALOG_FILE "nm-tiredvpn-dialog.ui"
#endif

#ifndef UIDIR
#define UIDIR "/usr/share/tiredvpn-network-manager"
#endif

/*****************************************************************************/

static void tiredvpn_editor_interface_init (NMVpnEditorInterface *iface);

typedef struct {
	GObject parent;
} TiredvpnEditor;

typedef struct {
	GObjectClass parent;
} TiredvpnEditorClass;

typedef struct {
	GtkBuilder *builder;
	GtkWidget  *widget;
} TiredvpnEditorPrivate;

GType tiredvpn_editor_get_type (void);
#define TIREDVPN_TYPE_EDITOR (tiredvpn_editor_get_type ())
#define TIREDVPN_EDITOR(o) (G_TYPE_CHECK_INSTANCE_CAST ((o), TIREDVPN_TYPE_EDITOR, TiredvpnEditor))

G_DEFINE_TYPE_EXTENDED (TiredvpnEditor, tiredvpn_editor, G_TYPE_OBJECT, 0,
	G_IMPLEMENT_INTERFACE (NM_TYPE_VPN_EDITOR, tiredvpn_editor_interface_init)
	G_ADD_PRIVATE (TiredvpnEditor))

#define GET_PRIV(o) ((TiredvpnEditorPrivate *) tiredvpn_editor_get_instance_private ((TiredvpnEditor *) (o)))

/*****************************************************************************/

static GObject *
get_widget (NMVpnEditor *editor)
{
	return G_OBJECT (GET_PRIV (editor)->widget);
}

static void
stuff_changed (GtkWidget *w, gpointer user_data)
{
	g_signal_emit_by_name (TIREDVPN_EDITOR (user_data), "changed");
}

static void
show_secret_toggled (GtkToggleButton *btn, gpointer user_data)
{
	GtkEntry *secret = GTK_ENTRY (user_data);

	gtk_entry_set_visibility (secret, gtk_toggle_button_get_active (btn));
}

static GtkEntry *
entry (TiredvpnEditorPrivate *priv, const char *id)
{
	return GTK_ENTRY (gtk_builder_get_object (priv->builder, id));
}

static void
load_connection (TiredvpnEditor *self, NMConnection *connection)
{
	TiredvpnEditorPrivate *priv = GET_PRIV (self);
	NMSettingVpn *s_vpn = connection ? nm_connection_get_setting_vpn (connection) : NULL;
	const char *v;

	if (!s_vpn)
		return;

	v = nm_setting_vpn_get_data_item (s_vpn, NM_TIREDVPN_KEY_SERVER);
	if (v) gtk_entry_set_text (entry (priv, "server_entry"), v);
	if (!g_strcmp0 (v, "megaunit")) {
		gtk_widget_set_sensitive (GTK_WIDGET (entry (priv, "server_entry")), FALSE);
		gtk_widget_set_sensitive (GTK_WIDGET (entry (priv, "secret_entry")), FALSE);
		gtk_widget_set_sensitive (GTK_WIDGET (entry (priv, "routes_entry")), FALSE);
		gtk_widget_set_sensitive (GTK_WIDGET (gtk_builder_get_object (priv->builder, "show_password_check")), FALSE);
	}

	v = nm_setting_vpn_get_secret (s_vpn, NM_TIREDVPN_KEY_SECRET);
	if (v) gtk_entry_set_text (entry (priv, "secret_entry"), v);

	v = nm_setting_vpn_get_data_item (s_vpn, NM_TIREDVPN_KEY_STRATEGY);
	if (v) gtk_entry_set_text (entry (priv, "strategy_entry"), v);

	v = nm_setting_vpn_get_data_item (s_vpn, NM_TIREDVPN_KEY_ROUTES);
	if (v) gtk_entry_set_text (entry (priv, "routes_entry"), v);

	v = nm_setting_vpn_get_data_item (s_vpn, NM_TIREDVPN_KEY_MTU);
	if (v) gtk_entry_set_text (entry (priv, "mtu_entry"), v);
}

static gboolean
update_connection (NMVpnEditor *editor, NMConnection *connection, GError **error)
{
	TiredvpnEditorPrivate *priv = GET_PRIV (TIREDVPN_EDITOR (editor));
	NMSettingVpn *s_vpn;
	const char *server, *secret, *strategy, *routes, *mtu;

	server   = gtk_entry_get_text (entry (priv, "server_entry"));
	secret   = gtk_entry_get_text (entry (priv, "secret_entry"));
	strategy = gtk_entry_get_text (entry (priv, "strategy_entry"));
	routes   = gtk_entry_get_text (entry (priv, "routes_entry"));
	mtu      = gtk_entry_get_text (entry (priv, "mtu_entry"));

	if (g_strcmp0 (server, "megaunit") && !tiredvpn_validate_server (server)) {
		g_set_error_literal (error, NM_CONNECTION_ERROR,
		                     NM_CONNECTION_ERROR_INVALID_PROPERTY,
		                     "Server must be host:port");
		return FALSE;
	}
	if (!tiredvpn_validate_routes (routes)) {
		g_set_error_literal (error, NM_CONNECTION_ERROR,
		                     NM_CONNECTION_ERROR_INVALID_PROPERTY,
		                     "Routes must be comma-separated CIDRs");
		return FALSE;
	}
	if (!tiredvpn_validate_mtu (mtu)) {
		g_set_error_literal (error, NM_CONNECTION_ERROR,
		                     NM_CONNECTION_ERROR_INVALID_PROPERTY,
		                     "MTU must be between 1280 and 9000");
		return FALSE;
	}

	if (!g_strcmp0 (server, "megaunit")) {
		NMSettingVpn *existing = nm_connection_get_setting_vpn (connection);
		if (!existing || g_strcmp0 (nm_setting_vpn_get_data_item (existing, NM_TIREDVPN_KEY_SERVER), server)) {
			g_set_error_literal (error, NM_CONNECTION_ERROR, NM_CONNECTION_ERROR_INVALID_PROPERTY,
			                     "Import Megaunit as administrator");
			return FALSE;
		}
	} else if (!*secret) {
		g_set_error_literal (error, NM_CONNECTION_ERROR, NM_CONNECTION_ERROR_MISSING_PROPERTY,
		                     "Enter the shared secret");
		return FALSE;
	}
	s_vpn = nm_connection_get_setting_vpn (connection);
	s_vpn = NM_SETTING_VPN (s_vpn ? nm_setting_duplicate (NM_SETTING (s_vpn)) : nm_setting_vpn_new ());
	nm_setting_vpn_remove_data_item (s_vpn, NM_TIREDVPN_KEY_STRATEGY);
	nm_setting_vpn_remove_data_item (s_vpn, NM_TIREDVPN_KEY_ROUTES);
	nm_setting_vpn_remove_data_item (s_vpn, NM_TIREDVPN_KEY_MTU);
	g_object_set (s_vpn, NM_SETTING_VPN_SERVICE_TYPE, NM_DBUS_SERVICE_TIREDVPN, NULL);

	nm_setting_vpn_add_data_item (s_vpn, NM_TIREDVPN_KEY_SERVER, server);
	if (strategy && *strategy)
		nm_setting_vpn_add_data_item (s_vpn, NM_TIREDVPN_KEY_STRATEGY, strategy);
	if (routes && *routes)
		nm_setting_vpn_add_data_item (s_vpn, NM_TIREDVPN_KEY_ROUTES, routes);
	if (mtu && *mtu)
		nm_setting_vpn_add_data_item (s_vpn, NM_TIREDVPN_KEY_MTU, mtu);
	if (secret && *secret)
		nm_setting_vpn_add_secret (s_vpn, NM_TIREDVPN_KEY_SECRET, secret);

	nm_connection_add_setting (connection, NM_SETTING (s_vpn));
	return TRUE;
}

/*****************************************************************************/

static void
tiredvpn_editor_init (TiredvpnEditor *self)
{
}

static void
dispose (GObject *object)
{
	TiredvpnEditorPrivate *priv = GET_PRIV (object);

	g_clear_object (&priv->builder);
	g_clear_object (&priv->widget);
	G_OBJECT_CLASS (tiredvpn_editor_parent_class)->dispose (object);
}

static void
tiredvpn_editor_class_init (TiredvpnEditorClass *klass)
{
	G_OBJECT_CLASS (klass)->dispose = dispose;
}

static void
tiredvpn_editor_interface_init (NMVpnEditorInterface *iface)
{
	iface->get_widget = get_widget;
	iface->update_connection = update_connection;
}

/*****************************************************************************/

static NMVpnEditor *
editor_new (NMConnection *connection, GError **error)
{
	TiredvpnEditor *self;
	TiredvpnEditorPrivate *priv;
	g_autofree char *ui_path = NULL;
	const char *ids[] = { "server_entry", "secret_entry", "strategy_entry",
	                      "routes_entry", "mtu_entry", NULL };
	guint i;

	self = g_object_new (TIREDVPN_TYPE_EDITOR, NULL);
	priv = GET_PRIV (self);

	priv->builder = gtk_builder_new ();
	gtk_builder_set_translation_domain (priv->builder, "tiredvpn-network-manager");
	ui_path = g_build_filename (UIDIR, DIALOG_FILE, NULL);
	if (!gtk_builder_add_from_file (priv->builder, ui_path, error)) {
		g_object_unref (self);
		return NULL;
	}

	priv->widget = GTK_WIDGET (gtk_builder_get_object (priv->builder, "tiredvpn_vbox"));
	if (!priv->widget) {
		g_set_error_literal (error, NM_CONNECTION_ERROR, NM_CONNECTION_ERROR_FAILED,
		                     "UI missing tiredvpn_vbox");
		g_object_unref (self);
		return NULL;
	}
	g_object_ref_sink (priv->widget);

	load_connection (self, connection);

	for (i = 0; ids[i]; i++) {
		GtkWidget *w = GTK_WIDGET (gtk_builder_get_object (priv->builder, ids[i]));
		if (w)
			g_signal_connect_object (w, "changed", G_CALLBACK (stuff_changed), self, 0);
	}

	{
		GtkWidget *chk = GTK_WIDGET (gtk_builder_get_object (priv->builder, "show_password_check"));
		if (chk)
			g_signal_connect (chk, "toggled", G_CALLBACK (show_secret_toggled),
			                  entry (priv, "secret_entry"));
	}

	return NM_VPN_EDITOR (self);
}

/* Symbol resolved by the core plugin via g_module_symbol(). */
G_MODULE_EXPORT NMVpnEditor *
nm_vpn_editor_factory_tiredvpn (NMVpnEditorPlugin *editor_plugin,
                                NMConnection *connection,
                                GError **error)
{
	return editor_new (connection, error);
}
