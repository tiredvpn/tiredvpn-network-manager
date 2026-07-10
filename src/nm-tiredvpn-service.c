/* SPDX-License-Identifier: GPL-2.0-or-later
 *
 * nm-tiredvpn-service - NetworkManager VPN service plugin for TiredVPN.
 *
 * Flow on Connect:
 *   1. read [vpn] data + secret from the NMConnection
 *   2. create a TUN device (tiredvpn0) and keep its fd
 *   3. spawn `tiredvpn client -android -tun-fd <fd> -server .. [-strategy ..]`,
 *      passing the secret via the TIREDVPN_SECRET environment variable so it
 *      never appears in argv / ps output
 *   4. hand NetworkManager the interface config (tundev, mtu, address, ptp,
 *      routes) so NM owns addressing/routing/DNS; tiredvpn only does packet I/O
 *   5. watch the child; its death -> NM failure + teardown
 */

#include <errno.h>
#include <fcntl.h>
#include <linux/if.h>
#include <linux/if_tun.h>
#include <netdb.h>
#include <signal.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/types.h>
#include <unistd.h>
#include <arpa/inet.h>

#include <glib-unix.h>
#include <NetworkManager.h>

#include "nm-tiredvpn-service-defines.h"
#include "nm-tiredvpn-helpers.h"

/*****************************************************************************/

typedef struct {
	int      tun_fd;      /* fd of the TUN device we handed to tiredvpn  */
	char    *tun_name;    /* actual device name                          */
	GPid     child_pid;   /* tiredvpn client process                     */
	guint    child_watch; /* g_child_watch source id                     */
	gboolean connected;
} NMTiredvpnPluginPrivate;

typedef struct {
	NMVpnServicePlugin parent;
} NMTiredvpnPlugin;

typedef struct {
	NMVpnServicePluginClass parent;
} NMTiredvpnPluginClass;

GType nm_tiredvpn_plugin_get_type (void);

#define NM_TYPE_TIREDVPN_PLUGIN (nm_tiredvpn_plugin_get_type ())
#define NM_TIREDVPN_PLUGIN(o) \
	(G_TYPE_CHECK_INSTANCE_CAST ((o), NM_TYPE_TIREDVPN_PLUGIN, NMTiredvpnPlugin))

G_DEFINE_TYPE_WITH_PRIVATE (NMTiredvpnPlugin, nm_tiredvpn_plugin, NM_TYPE_VPN_SERVICE_PLUGIN)

#define NM_TIREDVPN_PLUGIN_GET_PRIVATE(o) \
	((NMTiredvpnPluginPrivate *) nm_tiredvpn_plugin_get_instance_private ((NMTiredvpnPlugin *) (o)))

static G_DEFINE_QUARK (nm-tiredvpn-error-quark, nm_tiredvpn_error);
#define NM_TIREDVPN_ERROR (nm_tiredvpn_error_quark ())

/*****************************************************************************/

/* Create /dev/net/tun device @name (IFF_TUN|IFF_NO_PI). Returns fd or -1. */
static int
tun_open (const char *name, char **out_name, GError **error)
{
	struct ifreq ifr;
	int fd;

	fd = open ("/dev/net/tun", O_RDWR | O_CLOEXEC);
	if (fd < 0) {
		g_set_error (error, NM_TIREDVPN_ERROR, 0,
		             "open /dev/net/tun failed: %s", g_strerror (errno));
		return -1;
	}

	memset (&ifr, 0, sizeof (ifr));
	ifr.ifr_flags = IFF_TUN | IFF_NO_PI;
	g_strlcpy (ifr.ifr_name, name, IFNAMSIZ);

	if (ioctl (fd, TUNSETIFF, &ifr) < 0) {
		g_set_error (error, NM_TIREDVPN_ERROR, 0,
		             "TUNSETIFF(%s) failed: %s", name, g_strerror (errno));
		close (fd);
		return -1;
	}
	if (out_name)
		*out_name = g_strndup (ifr.ifr_name, IFNAMSIZ);
	return fd;
}

/* g_spawn child setup: clear CLOEXEC on the TUN fd so the client inherits it. */
static void
child_setup (gpointer user_data)
{
	int fd = GPOINTER_TO_INT (user_data);
	int flags = fcntl (fd, F_GETFD);

	if (flags >= 0)
		fcntl (fd, F_SETFD, flags & ~FD_CLOEXEC);
}

/*****************************************************************************/

/* Resolve "host:port" to the first IPv4 address (network byte order). Returns 0
 * on failure. NM needs the external gateway to install the server-bypass route. */
static guint32
resolve_gateway (const char *server)
{
	g_autofree char *host = NULL;
	const char *colon;
	struct addrinfo hints, *res = NULL;
	guint32 addr = 0;

	colon = strrchr (server, ':');
	host = colon ? g_strndup (server, colon - server) : g_strdup (server);

	memset (&hints, 0, sizeof (hints));
	hints.ai_family = AF_INET;
	if (getaddrinfo (host, NULL, &hints, &res) == 0 && res) {
		addr = ((struct sockaddr_in *) res->ai_addr)->sin_addr.s_addr;
		freeaddrinfo (res);
	}
	return addr;
}

/* Build and push the NM interface config so NM owns address/routes/DNS. */
static void
send_ip4_config (NMTiredvpnPlugin *self, guint32 gateway)
{
	NMTiredvpnPluginPrivate *priv = NM_TIREDVPN_PLUGIN_GET_PRIVATE (self);
	GVariantBuilder cfg, ip4;
	struct in_addr addr, ptp;

	inet_pton (AF_INET, NM_TIREDVPN_LOCAL_IP, &addr);
	inet_pton (AF_INET, NM_TIREDVPN_PEER_IP, &ptp);

	/* Generic config: external gateway (server IP), device, we provide IPv4.
	 * NM reads the gateway from THIS dict, not the ip4 dict. */
	g_variant_builder_init (&cfg, G_VARIANT_TYPE_VARDICT);
	g_variant_builder_add (&cfg, "{sv}", NM_VPN_PLUGIN_CONFIG_EXT_GATEWAY,
	                       g_variant_new_uint32 (gateway));
	g_variant_builder_add (&cfg, "{sv}", NM_VPN_PLUGIN_CONFIG_TUNDEV,
	                       g_variant_new_string (priv->tun_name));
	g_variant_builder_add (&cfg, "{sv}", NM_VPN_PLUGIN_CONFIG_HAS_IP4,
	                       g_variant_new_boolean (TRUE));
	nm_vpn_service_plugin_set_config (NM_VPN_SERVICE_PLUGIN (self),
	                                  g_variant_builder_end (&cfg));

	/* IPv4: local address, point-to-point peer, prefix. Routes/DNS are taken
	 * from the connection's ipv4 setting by NM; a full-tunnel default route is
	 * requested via never-default = FALSE (NM default). */
	g_variant_builder_init (&ip4, G_VARIANT_TYPE_VARDICT);
	g_variant_builder_add (&ip4, "{sv}", NM_VPN_PLUGIN_IP4_CONFIG_ADDRESS,
	                       g_variant_new_uint32 (addr.s_addr));
	g_variant_builder_add (&ip4, "{sv}", NM_VPN_PLUGIN_IP4_CONFIG_PTP,
	                       g_variant_new_uint32 (ptp.s_addr));
	g_variant_builder_add (&ip4, "{sv}", NM_VPN_PLUGIN_IP4_CONFIG_PREFIX,
	                       g_variant_new_uint32 (NM_TIREDVPN_LOCAL_PREFIX));
	nm_vpn_service_plugin_set_ip4_config (NM_VPN_SERVICE_PLUGIN (self),
	                                      g_variant_builder_end (&ip4));

	priv->connected = TRUE;
}

/*****************************************************************************/

static void
child_teardown (NMTiredvpnPlugin *self)
{
	NMTiredvpnPluginPrivate *priv = NM_TIREDVPN_PLUGIN_GET_PRIVATE (self);

	if (priv->child_watch) {
		g_source_remove (priv->child_watch);
		priv->child_watch = 0;
	}
	if (priv->child_pid) {
		kill (priv->child_pid, SIGTERM);
		g_spawn_close_pid (priv->child_pid);
		priv->child_pid = 0;
	}
	if (priv->tun_fd >= 0) {
		close (priv->tun_fd);
		priv->tun_fd = -1;
	}
	g_clear_pointer (&priv->tun_name, g_free);
	priv->connected = FALSE;
}

static void
child_exited (GPid pid, gint status, gpointer user_data)
{
	NMTiredvpnPlugin *self = user_data;
	NMTiredvpnPluginPrivate *priv = NM_TIREDVPN_PLUGIN_GET_PRIVATE (self);

	priv->child_watch = 0;
	priv->child_pid = 0;
	g_spawn_close_pid (pid);

	g_warning ("tiredvpn client exited (status %d)", status);
	child_teardown (self);
	nm_vpn_service_plugin_failure (NM_VPN_SERVICE_PLUGIN (self),
	                               NM_VPN_PLUGIN_FAILURE_CONNECT_FAILED);
}

/*****************************************************************************/

static gboolean
real_connect (NMVpnServicePlugin *plugin, NMConnection *connection, GError **error)
{
	NMTiredvpnPlugin *self = NM_TIREDVPN_PLUGIN (plugin);
	NMTiredvpnPluginPrivate *priv = NM_TIREDVPN_PLUGIN_GET_PRIVATE (self);
	NMSettingVpn *s_vpn;
	const char *server, *strategy, *secret, *mtu_str;
	g_autoptr (GPtrArray) argv = NULL;
	g_auto (GStrv) envp = NULL;
	int mtu = NM_TIREDVPN_DEFAULT_MTU;

	s_vpn = nm_connection_get_setting_vpn (connection);
	if (!s_vpn) {
		g_set_error_literal (error, NM_TIREDVPN_ERROR, 0, "connection has no VPN setting");
		return FALSE;
	}

	server   = nm_setting_vpn_get_data_item (s_vpn, NM_TIREDVPN_KEY_SERVER);
	strategy = nm_setting_vpn_get_data_item (s_vpn, NM_TIREDVPN_KEY_STRATEGY);
	mtu_str  = nm_setting_vpn_get_data_item (s_vpn, NM_TIREDVPN_KEY_MTU);
	secret   = nm_setting_vpn_get_secret (s_vpn, NM_TIREDVPN_KEY_SECRET);

	if (!tiredvpn_validate_server (server)) {
		g_set_error_literal (error, NM_TIREDVPN_ERROR, 0,
		                     "missing or invalid '" NM_TIREDVPN_KEY_SERVER "' (host:port)");
		return FALSE;
	}
	if (mtu_str && tiredvpn_validate_mtu (mtu_str))
		mtu = (int) g_ascii_strtoll (mtu_str, NULL, 10);

	/* 1. TUN device. */
	priv->tun_fd = tun_open (NM_TIREDVPN_DEFAULT_TUN, &priv->tun_name, error);
	if (priv->tun_fd < 0)
		return FALSE;

	/* 2. argv: host-managed fd mode (client does no netlink/os-exec of its own). */
	argv = g_ptr_array_new_with_free_func (g_free);
	g_ptr_array_add (argv, g_strdup (NM_TIREDVPN_BINARY));
	g_ptr_array_add (argv, g_strdup ("client"));
	g_ptr_array_add (argv, g_strdup ("-android"));         /* host owns the interface */
	g_ptr_array_add (argv, g_strdup ("-tun-fd"));
	g_ptr_array_add (argv, g_strdup_printf ("%d", priv->tun_fd));
	g_ptr_array_add (argv, g_strdup ("-tun-name"));
	g_ptr_array_add (argv, g_strdup (priv->tun_name)); /* kernel-assigned name */
	g_ptr_array_add (argv, g_strdup ("-server"));
	g_ptr_array_add (argv, g_strdup (server));
	g_ptr_array_add (argv, g_strdup ("-tun-mtu"));
	g_ptr_array_add (argv, g_strdup_printf ("%d", mtu));
	if (strategy && *strategy) {
		g_ptr_array_add (argv, g_strdup ("-strategy"));
		g_ptr_array_add (argv, g_strdup (strategy));
	}
	g_ptr_array_add (argv, NULL);

	/* 3. env: secret out of argv. */
	envp = g_get_environ ();
	envp = g_environ_setenv (envp, "TIREDVPN_SECRET", secret ? secret : "", TRUE);

	if (!g_spawn_async (NULL, (char **) argv->pdata, envp,
	                    G_SPAWN_DO_NOT_REAP_CHILD | G_SPAWN_LEAVE_DESCRIPTORS_OPEN,
	                    child_setup, GINT_TO_POINTER (priv->tun_fd),
	                    &priv->child_pid, error)) {
		child_teardown (self);
		return FALSE;
	}
	priv->child_watch = g_child_watch_add (priv->child_pid, child_exited, self);

	/* 4. NM owns addressing/routing/DNS. */
	send_ip4_config (self, resolve_gateway (server));
	return TRUE;
}

static gboolean
real_need_secrets (NMVpnServicePlugin *plugin, NMConnection *connection,
                   const char **setting_name, GError **error)
{
	NMSettingVpn *s_vpn = nm_connection_get_setting_vpn (connection);
	const char *secret;

	if (!s_vpn)
		return FALSE;
	secret = nm_setting_vpn_get_secret (s_vpn, NM_TIREDVPN_KEY_SECRET);
	if (!secret || !*secret) {
		*setting_name = NM_SETTING_VPN_SETTING_NAME;
		return TRUE; /* NM must prompt for the shared secret */
	}
	return FALSE;
}

static gboolean
real_disconnect (NMVpnServicePlugin *plugin, GError **error)
{
	child_teardown (NM_TIREDVPN_PLUGIN (plugin));
	return TRUE;
}

/*****************************************************************************/

static void
nm_tiredvpn_plugin_init (NMTiredvpnPlugin *self)
{
	NM_TIREDVPN_PLUGIN_GET_PRIVATE (self)->tun_fd = -1;
}

static void
dispose (GObject *object)
{
	child_teardown (NM_TIREDVPN_PLUGIN (object));
	G_OBJECT_CLASS (nm_tiredvpn_plugin_parent_class)->dispose (object);
}

static void
nm_tiredvpn_plugin_class_init (NMTiredvpnPluginClass *klass)
{
	GObjectClass *object_class = G_OBJECT_CLASS (klass);
	NMVpnServicePluginClass *plugin_class = NM_VPN_SERVICE_PLUGIN_CLASS (klass);

	object_class->dispose = dispose;
	plugin_class->connect      = real_connect;
	plugin_class->need_secrets = real_need_secrets;
	plugin_class->disconnect   = real_disconnect;
}

/*****************************************************************************/

static NMTiredvpnPlugin *
nm_tiredvpn_plugin_new (const char *bus_name, GError **error)
{
	return g_initable_new (NM_TYPE_TIREDVPN_PLUGIN, NULL, error,
	                       NM_VPN_SERVICE_PLUGIN_DBUS_SERVICE_NAME, bus_name,
	                       NM_VPN_SERVICE_PLUGIN_DBUS_WATCH_PEER, TRUE,
	                       NULL);
}

int
main (int argc, char *argv[])
{
	NMTiredvpnPlugin *plugin;
	GMainLoop *loop;
	g_autoptr (GError) error = NULL;
	gboolean persist = FALSE;
	const char *bus_name = NM_DBUS_SERVICE_TIREDVPN;
	GOptionContext *opt_ctx;
	GOptionEntry options[] = {
		{ "persist", 0, 0, G_OPTION_ARG_NONE, &persist,
		  "Don't quit when VPN connection terminates", NULL },
		{ "bus-name", 0, 0, G_OPTION_ARG_STRING, &bus_name,
		  "D-Bus name to use for this instance", NULL },
		{ NULL }
	};

	opt_ctx = g_option_context_new (NULL);
	g_option_context_set_summary (opt_ctx, "nm-tiredvpn-service provides "
	                              "integration of TiredVPN with NetworkManager.");
	g_option_context_add_main_entries (opt_ctx, options, NULL);
	if (!g_option_context_parse (opt_ctx, &argc, &argv, &error)) {
		g_printerr ("error parsing options: %s\n", error->message);
		g_option_context_free (opt_ctx);
		return 1;
	}
	g_option_context_free (opt_ctx);

	plugin = nm_tiredvpn_plugin_new (bus_name, &error);
	if (!plugin) {
		g_printerr ("failed to initialize plugin: %s\n",
		            error ? error->message : "(unknown)");
		return 1;
	}

	loop = g_main_loop_new (NULL, FALSE);
	if (!persist)
		g_signal_connect_swapped (plugin, "quit", G_CALLBACK (g_main_loop_quit), loop);

	g_main_loop_run (loop);

	g_main_loop_unref (loop);
	g_object_unref (plugin);
	return 0;
}
