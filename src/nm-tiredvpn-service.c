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
	int         tun_fd;         /* fd of the TUN device we handed to tiredvpn  */
	char       *tun_name;       /* actual device name                          */
	GPid        child_pid;      /* tiredvpn client process                     */
	guint       child_watch;    /* g_child_watch source id                     */
	GIOChannel *err_chan;       /* child stderr, watched for the ready marker  */
	guint       err_watch;      /* stderr watch source id                      */
	guint       connect_timeout;/* readiness deadline source id                */
	guint32     gateway;        /* resolved server IP (network byte order)     */
	gboolean    reported;       /* TRUE once we sent Ip4Config to NM           */
	char       *routes;
	guint32     mtu;
} NMTiredvpnPluginPrivate;

/* How long to wait for the client to report the tunnel is up before failing.
 * Kept under NetworkManager's own VPN start timeout. */
#define NM_TIREDVPN_CONNECT_TIMEOUT_SEC 45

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

static void child_teardown (NMTiredvpnPlugin *self);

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

/* Build and push the NM interface config so NM owns address/routes/DNS.
 * @local is the tunnel address the server assigned us (network byte order). */
static void
send_ip4_config (NMTiredvpnPlugin *self, guint32 local, guint32 gateway)
{
	NMTiredvpnPluginPrivate *priv = NM_TIREDVPN_PLUGIN_GET_PRIVATE (self);
	GVariantBuilder cfg, ip4;
	struct in_addr addr, ptp;

	addr.s_addr = local;
	inet_pton (AF_INET, NM_TIREDVPN_PEER_IP, &ptp);

	/* Generic config: external gateway (server IP), device, we provide IPv4.
	 * NM reads the gateway from THIS dict, not the ip4 dict. */
	g_variant_builder_init (&cfg, G_VARIANT_TYPE_VARDICT);
	g_variant_builder_add (&cfg, "{sv}", NM_VPN_PLUGIN_CONFIG_MTU, g_variant_new_uint32 (priv->mtu));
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
	if (priv->routes && *priv->routes) {
		g_auto (GStrv) cidrs = g_strsplit (priv->routes, ",", -1);
		GVariantBuilder routes;
		gboolean split = TRUE;
		g_variant_builder_init (&routes, G_VARIANT_TYPE ("aau"));
		for (guint i = 0; cidrs[i]; i++) {
			char *host = g_strstrip (cidrs[i]);
			char *slash = strchr (host, '/'); /* validated before spawning */
			*slash = '\0';
			guint32 prefix = g_ascii_strtoull (slash + 1, NULL, 10);
			if (prefix == 0) {
				split = FALSE;
				continue;
			}
			guint32 route[] = { inet_addr (host), prefix, 0, 0 };
			g_variant_builder_add_value (&routes, g_variant_new_fixed_array (
			    G_VARIANT_TYPE_UINT32, route, G_N_ELEMENTS (route), sizeof (guint32)));
		}
		g_variant_builder_add (&ip4, "{sv}", NM_VPN_PLUGIN_IP4_CONFIG_ROUTES, g_variant_builder_end (&routes));
		if (split)
			g_variant_builder_add (&ip4, "{sv}", NM_VPN_PLUGIN_IP4_CONFIG_NEVER_DEFAULT, g_variant_new_boolean (TRUE));
	}
	nm_vpn_service_plugin_set_ip4_config (NM_VPN_SERVICE_PLUGIN (self),
	                                      g_variant_builder_end (&ip4));

	priv->reported = TRUE;
}

/* Parse the client's readiness log line and, once seen, report config to NM.
 * The client (internal/tun/vpn.go) logs, on a live tunnel:
 *   "VPN connected via <strat> (server IP: <ip>, assigned IP: <a.b.c.d>)"
 * We hold NM in the "starting" state until then, so NM never configures the
 * interface for a tunnel that has not actually come up. */
static gboolean
handle_ready_line (NMTiredvpnPlugin *self, const char *line)
{
	NMTiredvpnPluginPrivate *priv = NM_TIREDVPN_PLUGIN_GET_PRIVATE (self);
	const char *marker = "assigned IP: ";
	const char *p;
	char ipbuf[INET_ADDRSTRLEN];
	struct in_addr local;
	guint i = 0;

	if (priv->reported)
		return FALSE;
	if (!strstr (line, "VPN connected via "))
		return FALSE;
	p = strstr (line, marker);
	if (!p)
		return FALSE;
	p += strlen (marker);
	while (p[i] && (g_ascii_isdigit (p[i]) || p[i] == '.') && i < sizeof (ipbuf) - 1) {
		ipbuf[i] = p[i];
		i++;
	}
	ipbuf[i] = '\0';
	if (inet_pton (AF_INET, ipbuf, &local) != 1)
		return FALSE;

	if (priv->connect_timeout) {
		g_source_remove (priv->connect_timeout);
		priv->connect_timeout = 0;
	}
	g_message ("tunnel up, assigned IP %s; reporting config to NetworkManager", ipbuf);
	send_ip4_config (self, local.s_addr, priv->gateway);
	return TRUE;
}

/* stderr line reader: drives readiness, then keeps draining so the child never
 * blocks on a full pipe. */
static gboolean
on_child_stderr (GIOChannel *chan, GIOCondition cond, gpointer user_data)
{
	NMTiredvpnPlugin *self = user_data;

	if (cond & G_IO_IN) {
		/* Drain every buffered line; the channel is non-blocking so read_line
		 * returns AGAIN once no complete line remains. */
		for (;;) {
			g_autofree char *line = NULL;
			gsize len = 0;
			GIOStatus st = g_io_channel_read_line (chan, &line, &len, NULL, NULL);

			if (st == G_IO_STATUS_NORMAL && line)
				handle_ready_line (self, line);
			else if (st == G_IO_STATUS_EOF)
				goto closed;
			else
				break; /* AGAIN or ERROR */
		}
	}
	if (cond & (G_IO_HUP | G_IO_ERR))
		goto closed;
	return TRUE;

closed:
	NM_TIREDVPN_PLUGIN_GET_PRIVATE (self)->err_watch = 0;
	return FALSE;
}

/* Readiness deadline: if the client never reports a live tunnel, fail cleanly. */
static gboolean
connect_timed_out (gpointer user_data)
{
	NMTiredvpnPlugin *self = user_data;
	NMTiredvpnPluginPrivate *priv = NM_TIREDVPN_PLUGIN_GET_PRIVATE (self);

	priv->connect_timeout = 0;
	if (priv->reported)
		return G_SOURCE_REMOVE;

	g_warning ("tunnel did not come up within %ds; failing",
	           NM_TIREDVPN_CONNECT_TIMEOUT_SEC);
	child_teardown (self);
	nm_vpn_service_plugin_failure (NM_VPN_SERVICE_PLUGIN (self),
	                               NM_VPN_PLUGIN_FAILURE_CONNECT_FAILED);
	return G_SOURCE_REMOVE;
}

/*****************************************************************************/

static void
child_teardown (NMTiredvpnPlugin *self)
{
	NMTiredvpnPluginPrivate *priv = NM_TIREDVPN_PLUGIN_GET_PRIVATE (self);

	if (priv->connect_timeout) {
		g_source_remove (priv->connect_timeout);
		priv->connect_timeout = 0;
	}
	if (priv->err_watch) {
		g_source_remove (priv->err_watch);
		priv->err_watch = 0;
	}
	g_clear_pointer (&priv->err_chan, g_io_channel_unref);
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
	g_clear_pointer (&priv->routes, g_free);
	priv->reported = FALSE;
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
	int stderr_fd = -1;

	s_vpn = nm_connection_get_setting_vpn (connection);
	if (!s_vpn) {
		g_set_error_literal (error, NM_TIREDVPN_ERROR, 0, "connection has no VPN setting");
		return FALSE;
	}

	server   = nm_setting_vpn_get_data_item (s_vpn, NM_TIREDVPN_KEY_SERVER);
	strategy = nm_setting_vpn_get_data_item (s_vpn, NM_TIREDVPN_KEY_STRATEGY);
	mtu_str  = nm_setting_vpn_get_data_item (s_vpn, NM_TIREDVPN_KEY_MTU);
	secret   = nm_setting_vpn_get_secret (s_vpn, NM_TIREDVPN_KEY_SECRET);

	gboolean mega = g_strcmp0 (server, "megaunit") == 0;
	g_autofree char *env = NULL;
	if (mega) {
		/* Only an administrator can provision a UUID-bound authorization.
		 * Never accept a config path or environment from VPN data. */
		const char *prefix = "TIREDVPN_SECRET=";
		const char *uuid = nm_connection_get_uuid (connection);
		if (!uuid || !g_file_get_contents ("/etc/tiredvpn/megaunit.env", &env, NULL, error))
			return FALSE;
		g_strchomp (env);
		if (!g_str_has_prefix (env, prefix) || !env[strlen (prefix)] || strchr (env, '\n')) {
			g_set_error_literal (error, NM_TIREDVPN_ERROR, 0, "Invalid Megaunit environment");
			return FALSE;
		}
		const char *key = env + strlen (prefix);
		const char *gateway = nm_setting_vpn_get_data_item (s_vpn, "gateway");
		const char *cidrs = nm_setting_vpn_get_data_item (s_vpn, NM_TIREDVPN_KEY_ROUTES);
		if (!gateway || !cidrs || !*cidrs || !tiredvpn_validate_server (gateway)) {
			g_set_error_literal (error, NM_TIREDVPN_ERROR, 0, "Invalid Megaunit profile");
			return FALSE;
		}
		g_autofree char *message = g_strdup_printf ("megaunit-v1\n%s\n%s\n%s", uuid, gateway, cidrs);
		g_autofree char *auth = g_compute_hmac_for_string (G_CHECKSUM_SHA256,
		    (const guchar *) key, strlen (key), message, -1);
		if (g_strcmp0 (auth, secret)) {
			g_set_error_literal (error, NM_TIREDVPN_ERROR, 0, "Reimport Megaunit as administrator");
			return FALSE;
		}
		secret = key;
		server = nm_setting_vpn_get_data_item (s_vpn, "gateway");
	}
	if (!tiredvpn_validate_server (server)) {
		g_set_error_literal (error, NM_TIREDVPN_ERROR, 0,
		                     "missing or invalid '" NM_TIREDVPN_KEY_SERVER "' (host:port)");
		return FALSE;
	}
	const char *routes = nm_setting_vpn_get_data_item (s_vpn, NM_TIREDVPN_KEY_ROUTES);
	if (!tiredvpn_validate_routes (routes) || !tiredvpn_validate_mtu (mtu_str)) {
		g_set_error_literal (error, NM_TIREDVPN_ERROR, 0, "Invalid IPv4 routes or MTU");
		return FALSE;
	}
	if (mtu_str && *mtu_str)
		mtu = (int) g_ascii_strtoll (mtu_str, NULL, 10);
	priv->mtu = mtu;
	g_free (priv->routes);
	priv->routes = g_strdup (routes);

	/* 1. TUN device. */
	priv->tun_fd = tun_open (NM_TIREDVPN_DEFAULT_TUN, &priv->tun_name, error);
	if (priv->tun_fd < 0)
		return FALSE;

	/* 2. argv: host-managed fd mode (client does no netlink/os-exec of its own). */
	argv = g_ptr_array_new_with_free_func (g_free);
	g_ptr_array_add (argv, g_strdup (NM_TIREDVPN_BINARY));
	g_ptr_array_add (argv, g_strdup ("client"));
	g_ptr_array_add (argv, g_strdup ("-android"));         /* host owns the interface */
	g_ptr_array_add (argv, g_strdup ("-tun"));
	g_ptr_array_add (argv, g_strdup ("-tun-fd"));
	g_ptr_array_add (argv, g_strdup_printf ("%d", priv->tun_fd));
	g_ptr_array_add (argv, g_strdup ("-tun-name"));
	g_ptr_array_add (argv, g_strdup (priv->tun_name)); /* kernel-assigned name */
	g_ptr_array_add (argv, g_strdup (mega ? "-config" : "-server"));
	g_ptr_array_add (argv, g_strdup (mega ? "/etc/tiredvpn/megaunit.toml" : server));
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

	/* Capture the client's stderr so we can watch for its readiness marker.
	 * NM stays in "starting" until then (no optimistic config). */
	priv->gateway = resolve_gateway (server);
	if (!g_spawn_async_with_pipes (NULL, (char **) argv->pdata, envp,
	                               G_SPAWN_DO_NOT_REAP_CHILD | G_SPAWN_LEAVE_DESCRIPTORS_OPEN,
	                               child_setup, GINT_TO_POINTER (priv->tun_fd),
	                               &priv->child_pid,
	                               NULL, NULL, &stderr_fd, error)) {
		child_teardown (self);
		return FALSE;
	}
	priv->child_watch = g_child_watch_add (priv->child_pid, child_exited, self);

	priv->err_chan = g_io_channel_unix_new (stderr_fd);
	g_io_channel_set_close_on_unref (priv->err_chan, TRUE);
	g_io_channel_set_flags (priv->err_chan, G_IO_FLAG_NONBLOCK, NULL);
	g_io_channel_set_encoding (priv->err_chan, NULL, NULL);
	priv->err_watch = g_io_add_watch (priv->err_chan,
	                                  G_IO_IN | G_IO_HUP | G_IO_ERR,
	                                  on_child_stderr, self);

	/* 4. Report config only once the tunnel is actually up (see on_child_stderr);
	 * fail if that never happens. */
	priv->connect_timeout = g_timeout_add_seconds (NM_TIREDVPN_CONNECT_TIMEOUT_SEC,
	                                                connect_timed_out, self);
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
