# Changelog

All notable changes to this project are documented here.
The format is based on [Keep a Changelog](https://keepachangelog.com/).

## [0.2.0] - 2026-12-31

### Added
- GNOME Settings now loads a GTK4 editor. The GTK3 editor remains available for nm-connection-editor.
- Administrators can provision an IPv4 split profile from a system Megaunit configuration.

### Fixed
- Start the client in TUN mode. Passing the file descriptor alone left NetworkManager waiting for a tunnel while the client ran as a proxy.
- Apply IPv4 routes and MTU through NetworkManager. Reject malformed CIDRs before connecting.
- Preserve extra VPN settings on edit and decode form-encoded secrets in imported links.

## [0.1.0] - 2026-07-10

Initial release: NetworkManager VPN plugin for TiredVPN.

### Added
- VPN service plugin (`nm-tiredvpn-service`) implementing the NetworkManager
  `org.freedesktop.NetworkManager.VPN.Plugin` D-Bus interface. Creates a TUN
  device and hands its fd to `tiredvpn client -android -tun-fd`, letting
  NetworkManager own addressing, routing and DNS.
- Core editor plugin (`libnm-vpn-plugin-tiredvpn.so`, no GTK dependency) with
  `tired://` import/export, loadable by nmcli.
- GTK3 GUI editor (`libnm-vpn-plugin-tiredvpn-editor.so`) for GNOME Settings and
  nm-connection-editor. Toggle with the `-Dgnome` meson option.
- Shared secret passed via `TIREDVPN_SECRET`, kept out of the process argv.
- `.deb` / `.rpm` packaging via nfpm; CI publishes into the shared TiredVPN APT
  and YUM repositories.
