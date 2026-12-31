#include <gtk/gtk.h>
#include <NetworkManager.h>
#include <gmodule.h>
#include "nm-tiredvpn-helpers.h"

int main (int argc, char **argv)
{
#if GTK_MAJOR_VERSION >= 4
	gtk_init ();
#else
	gtk_init (&argc, &argv);
#endif
	g_assert_cmpint (argc, ==, 3);
	GModule *module = g_module_open (argv[1], G_MODULE_BIND_LOCAL);
	NMVpnEditorPlugin *(*factory) (GError **);
	g_assert_nonnull (module);
	g_assert_true (g_module_symbol (module, "nm_vpn_editor_plugin_factory", (gpointer *)&factory));
	GError *error = NULL;
	NMVpnEditorPlugin *plugin = factory (&error);
	g_assert_no_error (error);
	NMConnection *c = nm_vpn_editor_plugin_import (plugin, argv[2], &error);
	g_assert_no_error (error);
	NMSettingVpn *vpn = nm_connection_get_setting_vpn (c);
	nm_setting_vpn_add_data_item (vpn, "extra", "keep");
	NMVpnEditor *editor = nm_vpn_editor_plugin_get_editor (plugin, c, &error);
	g_assert_no_error (error);
	g_assert_true (GTK_IS_WIDGET (nm_vpn_editor_get_widget (editor)));
	g_assert_true (nm_vpn_editor_update_connection (editor, c, &error));
	g_assert_no_error (error);
	vpn = nm_connection_get_setting_vpn (c);
	g_assert_cmpstr (nm_setting_vpn_get_data_item (vpn, "extra"), ==, "keep");
	g_assert_cmpstr (nm_setting_vpn_get_secret (vpn, "secret"), ==, "a+b c");
	g_assert_false (tiredvpn_validate_server (":443"));
	g_assert_true (tiredvpn_validate_mtu (NULL));
	g_assert_true (tiredvpn_validate_routes (NULL));
	g_assert_false (tiredvpn_validate_routes ("192.0.2.1"));
	g_assert_false (tiredvpn_validate_routes ("192.0.2.1/32,"));
	g_assert_true (tiredvpn_validate_routes ("10.0.0.0/8, 192.168.0.0/16"));
	g_assert_false (tiredvpn_validate_routes ("10.0.0.0/33"));
	g_assert_false (tiredvpn_validate_server ("tired://example.org:443"));
	g_object_unref (editor);
	nm_setting_vpn_add_data_item (vpn, "server", "megaunit");
	nm_setting_vpn_remove_secret (vpn, "secret");
	editor = nm_vpn_editor_plugin_get_editor (plugin, c, &error);
	g_assert_no_error (error);
	g_assert_true (nm_vpn_editor_update_connection (editor, c, &error));
	g_assert_no_error (error);
	g_object_unref (editor);
	g_object_unref (c);
	g_object_unref (plugin);
	return 0;
}
