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
- `libnm-vpn-plugin-tiredvpn-editor.so` - the GTK3 form for GNOME Settings and
  nm-connection-editor. Built only with `-Dgnome=true`.

## Install

The package lives in the same TiredVPN repository as the main client. If you
already added it (via `install.sh`), skip to the install command.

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
sudo apt install tiredvpn-network-manager      # Debian/Ubuntu
sudo dnf install tiredvpn-network-manager      # Fedora/RHEL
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

Needs `meson`, `libnm-dev`, `libglib2.0-dev`, and for the GUI `libgtk-3-dev`.

```bash
meson setup build -Dgnome=true
meson compile -C build
sudo meson install -C build
```

`-Dgnome=false` builds only core+service, for servers and headless machines that
have no GTK. `-Dtiredvpn_bin=/path/to/tiredvpn` changes the client path.

## Status

Early release (0.1.x). Working: IPv4 full tunnel, `tired://` import/export, GNOME
GUI. Next steps live in `docs/plan.md` and the `docs/epic-*.md` files: read the
real tunnel address over the client control-socket (the MVP uses the default
10.8.0.2/24 addressing), IPv6, DNS push, per-connection split-tunnel from the UI.

## License

GPL-2.0-or-later. NetworkManager plugins link against libnm (LGPL/GPL), so this
project is GPL rather than the main project's AGPL.
