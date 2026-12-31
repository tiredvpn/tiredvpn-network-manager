# tiredvpn-network-manager

NetworkManager VPN plugin for [TiredVPN](https://github.com/tiredvpn/tiredvpn).
Puts tiredvpn next to OpenVPN and WireGuard: bring a tunnel up through nmcli, a
keyfile, or the GNOME GUI, while NetworkManager owns addressing, routing and DNS.

## How it works

The plugin does not reimplement the client. It creates a TUN device, hands its
file descriptor to the `tiredvpn` binary (the same mode used on Android,
`-tun-fd`), and reports the interface config back to NetworkManager. The client
only moves packets over the fd. NM owns addressing, split-tunnel and DNS, exactly
like it does for any built-in VPN type.

Three parts:

- `nm-tiredvpn-service` - the D-Bus daemon
  (`org.freedesktop.NetworkManager.VPN.Plugin`). It spawns the client and
  reports config to NM. The secret is passed via `TIREDVPN_SECRET`, so it never
  shows up in `ps`.
- `libnm-vpn-plugin-tiredvpn.so` - the core plugin, no GTK. nmcli and NM load it.
  It handles `tired://` import/export.
- GNOME Settings loads the GTK4 form. The separate GTK3 form supports
  nm-connection-editor. Build both with `-Dgnome=true`.

## Install

Download the plugin package for your architecture from GitHub Releases. Add the
TiredVPN repository for the client dependency if you haven't already done so.

### Add the repository

Debian/Ubuntu:

```bash
curl -fsSL https://tiredvpn.github.io/tiredvpn/gpg.key \
  | sudo gpg --dearmor -o /usr/share/keyrings/tiredvpn-archive-keyring.gpg
echo "deb [arch=$(dpkg --print-architecture) signed-by=/usr/share/keyrings/tiredvpn-archive-keyring.gpg] https://tiredvpn.github.io/tiredvpn/apt stable main" \
  | sudo tee /etc/apt/sources.list.d/tiredvpn.list
sudo apt-get update
```

Fedora/RHEL:

```bash
sudo tee /etc/yum.repos.d/tiredvpn.repo >/dev/null <<'EOF'
[tiredvpn]
name=TiredVPN
baseurl=https://tiredvpn.github.io/tiredvpn/rpm/$basearch
enabled=1
gpgcheck=1
repo_gpgcheck=1
gpgkey=https://tiredvpn.github.io/tiredvpn/gpg.key
EOF
```

### Install the package

```bash
sudo apt install ./tiredvpn-network-manager_*.deb  # Debian/Ubuntu
sudo dnf install ./tiredvpn-network-manager-*.rpm  # Fedora/RHEL
```

The package pulls in `tiredvpn` and `network-manager`. The GNOME form comes with
the recommended `network-manager-gnome` / `nm-connection-editor`.

## Configure a connection

With nmcli:

```bash
nmcli connection import type tiredvpn file my-server.tiredvpn
# or by hand:
nmcli connection add type vpn con-name work vpn-type tiredvpn \
  vpn.data 'server=vpn.example.com:443'
nmcli connection up work    # prompts for the secret interactively
```

With GNOME: Settings -> Network -> VPN -> "+" -> TiredVPN. Or import a `tired://`
link in nm-connection-editor.

Connection fields:

| key | meaning |
|---|---|
| `server` | server `host:port`, required |
| `secret` | shared secret, stored in NM secrets |
| `strategy` | force a strategy; empty = auto |
| `routes` | comma-separated CIDRs; empty = full tunnel `0.0.0.0/0` |
| `mtu` | tunnel MTU, default 1400 |

## Build from source

Needs `meson`, `libnm-dev`, GLib 2.66 or later (`libglib2.0-dev`), and for the GUI both `libgtk-3-dev` and `libgtk-4-dev`.

```bash
meson setup build -Dgnome=true
meson compile -C build
sudo meson install -C build
```

`-Dgnome=false` builds only core+service, for servers and headless machines that
have no GTK. `-Dtiredvpn_bin=/path/to/tiredvpn` changes the client path.

## System Megaunit profile

On a host with an existing `tiredvpn-megaunit` unit, run
`sudo /usr/bin/python3 -I packaging/import-megaunit.py` from a trusted checkout.
The helper needs Python 3.11 or later and the system `dbus` module. It reads
IPv4 split routes from the unit's `-tun-routes` argument without starting it.
Keep the unit stopped when using NetworkManager.

The client reads `/etc/tiredvpn/megaunit.toml` on each connection. The first
server must have an IPv4 address. Keep all endpoints outside the split routes.
The root-owned `megaunit.env` in that directory must contain a single
`TIREDVPN_SECRET=value` line. Only root should be able to read either file.
NetworkManager stores a profile token instead of the server keys. Reimport
after changing the key, gateway or routes. Development profiles from before
0.2.0 also need reimporting.

The plugin configures IPv4 only. IPv6 traffic can bypass the tunnel. Configure
DNS in NetworkManager. Exported `tired://` files contain the shared secret.

## License

GPL-2.0-or-later. NetworkManager plugins link against libnm (LGPL/GPL), so this
project is GPL rather than the main project's AGPL.
