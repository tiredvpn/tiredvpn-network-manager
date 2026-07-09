# TiredVPN NetworkManager - work plan

Two related tasks in one repository, `tiredvpn-network-manager`.

## Task A - NetworkManager VPN plugin (core)

An `org.freedesktop.NetworkManager.VPN.Plugin` that lets NetworkManager bring a
tiredvpn tunnel up as a normal VPN connection (nmcli, keyfile, D-Bus). No GUI -
pure integration into the NM stack.

Components:
- **service** (`nm-tiredvpn-service`) - the D-Bus daemon implementing VPN.Plugin.
  On `Connect` it creates a TUN device, hands the fd to `tiredvpn client
  -tun-fd`, and returns addresses, routes, MTU and DNS to NetworkManager via
  `Ip4Config`/`Config`. NM owns the interface (address, routes, DNS,
  split-tunnel); tiredvpn only does fd I/O. This is exactly the client's Android
  model (`-tun-fd`, `-android`).
- **properties/keyfile** (`libnm-vpn-plugin-tiredvpn.so`, core) - read/write of
  the VPN connection settings in the NM keyfile
  (`org.freedesktop.NetworkManager.tiredvpn`).
- **.name descriptor** (`nm-tiredvpn-service.name`) - registers the service in NM.
- **D-Bus policy** - lets root/NM own the service name.

VPN connection data model (keyfile `[vpn]` section):
| key | type | description |
|---|---|---|
| `server` | string | server `host:port` (required) |
| `server-v6` | string | IPv6 server `[addr]:port` (optional) |
| `strategy` | string | force a strategy, empty = auto |
| `routes` | string | comma-separated CIDRs, default `0.0.0.0/0` |
| `mtu` | int | tun MTU, default 1400 |
| `secret` | secret | shared secret (kept in secrets, not the keyfile) |

## Task B - GNOME / GUI (editor plugin)

A GTK3 editor plugin `libnm-vpn-plugin-tiredvpn-editor.so` implementing
`NMVpnEditorPlugin` + `NMVpnEditor`. It is loaded by `nm-connection-editor` and
GNOME Settings -> Network -> VPN, showing the settings dialog (server, secret,
strategy, routes). Plus import/export of `tired://` links and keyfiles.

## CI / package publishing

CI (GitHub Actions) builds `.deb`/`.rpm` in a container with `libnm-dev` +
GTK3-dev (nfpm, like the main repo), and `publish-repo` drops them into the same
public package repository `tiredvpn/tiredvpn` (gh-pages, reprepro APT +
createrepo YUM). A user who already added the `install.sh` repository installs
`apt install tiredvpn-network-manager` with no new sources.

Required CI secrets (in the tiredvpn repo/org):
- `GPG_PRIVATE_KEY`, `GPG_PASSPHRASE` - the same release key that signs APT/YUM.
- `PAGES_PUBLISH_TOKEN` - a PAT with write to `tiredvpn/tiredvpn` (cross-repo
  push into gh-pages).

Details: `docs/epic-nm-plugin.md`, `docs/epic-gnome-editor.md`.
