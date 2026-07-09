# PRD: NetworkManager VPN plugin for TiredVPN

## Problem

The TiredVPN client on Linux is started by hand (`tiredvpn client -tun ...`) or
from a systemd unit. That is alien to a normal desktop-Linux user: they expect a
VPN in the network list, an on/off toggle, automatic DNS and split-tunnel like
OpenVPN/WireGuard. Without NetworkManager integration there is no UI slot, no
per-connection settings, no nmcli/keyfile management.

## Goal

A NetworkManager plugin: once installed, a tiredvpn connection is created and
brought up with standard NM tooling - `nmcli connection up`, a keyfile in
`/etc/NetworkManager/system-connections/`, D-Bus. NM owns the interface (address,
routes, DNS, split-tunnel); tiredvpn owns the transport.

## User stories

- As a user, I run `apt install tiredvpn-network-manager` and see a "TiredVPN"
  VPN type in nmcli/GUI.
- As a user, I import a `tired://` link and get a ready connection.
- As a user, I turn the VPN on and all (or split) traffic goes through the
  tunnel, DNS is swapped, and turning it off reverts everything - no manual edits.
- As an admin, I roll out a keyfile profile via Ansible, no GUI.

## Requirements

### Functional
1. Register the VPN service `org.freedesktop.NetworkManager.tiredvpn` via `.name`.
2. The service plugin implements `org.freedesktop.NetworkManager.VPN.Plugin`:
   Connect / NeedSecrets / Disconnect / SetConfig / SetIp4Config / states.
3. On Connect: create a TUN device, pass its fd to
   `tiredvpn client -tun-fd <fd> -android -server <s> -secret <sec> [-strategy]`,
   return the Ip4Config to NM (address/ptp/prefix, routes, mtu), tundev, DNS.
4. The secret must not appear in `ps`: passed via the environment or a control
   socket, never in argv.
5. React to the child dying -> NM FAILED state, TUN cleanup.
6. keyfile read/write of settings (see the data model in plan.md).
7. IPv4 is mandatory; IPv6 (`server-v6`) is desirable.

### Non-functional
- Language: C (ABI compatibility with libnm, like every NM VPN plugin).
- NM >= 1.20 (Ubuntu 20.04+, Debian 11+, Fedora 34+).
- No fd/memory leaks across repeated Connect/Disconnect.
- The `tiredvpn` binary is a package dependency (`tiredvpn`).

## Out of scope (this PRD)
- The GUI editor -> separate PRD `prd-gnome.md`.
- Server secret management, admin API.

## Acceptance criteria
- `nmcli connection import type tiredvpn ...` creates a profile.
- `nmcli connection up tiredvpn-test` brings the tunnel up; `ip route` shows the
  default via the tun, external IP = the server's.
- `nmcli connection down` fully reverts routes/DNS, the TUN is removed, the
  process is killed.
- The package installs/removes cleanly (postinst/prerm), NM picks the service up
  without a reboot.
