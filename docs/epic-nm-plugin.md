# Epic: NetworkManager VPN plugin (core + service)

Implements PRD `docs/prd-nm-plugin.md`.

## Architecture

```
              D-Bus (system bus)
NetworkManager  <----------------->  nm-tiredvpn-service   (our daemon)
   |  Connect(conn, details)             |
   |  ---------------------------------> | 1. read [vpn] from conn
   |                                     | 2. open("/dev/net/tun"), TUNSETIFF -> tiredvpn0, fd
   |                                     | 3. fork+exec:
   |                                     |    tiredvpn client -android -tun-fd <fd>
   |                                     |      -server <s> -strategy <x>
   |                                     |    (secret via env TIREDVPN_SECRET)
   |  <--- SetConfig{tundev,mtu,...}     | 4. send config back
   |  <--- SetIp4Config{addr,ptp,routes} | 5. address/routes/DNS -> NM owns them
   |  <--- StateChanged(STARTED)         |
```

NM creates the address/routes/DNS on `tiredvpn0`; tiredvpn moves packets over the
fd. This is the client's Android model (`-tun-fd`, and `-android` disables the
client's own routing/os-exec).

## Components and files

| file | role |
|---|---|
| `src/nm-tiredvpn-service.c` | daemon: `NMVpnServicePlugin` subclass, Connect/Disconnect/NeedSecrets, TUN, spawn |
| `src/nm-tiredvpn-service-defines.h` | VPN keys (`NM_TIREDVPN_KEY_SERVER` etc.), service name |
| `src/nm-tiredvpn-helpers.c/.h` | keyfile value parsing, server/routes validation |
| `src/nm-tiredvpn-uri.c/.h` | `tired://` parse/build, shared with import/export |
| `data/nm-tiredvpn-service.name.in` | `.name` descriptor (template, @LIBEXECDIR@/@PLUGINDIR@) |
| `data/nm-tiredvpn-service.conf` | D-Bus policy |
| `meson.build` | build |

## Streams (task breakdown)

- **A1** defines + helpers (data model, validation)
- **A2** service plugin (D-Bus, states)
- **A3** TUN + spawn tiredvpn + reap child
- **A4** Ip4Config report into NM (routes/dns/mtu)
- **A5** `.name` + D-Bus policy + install paths

## Technical decisions

- **Secret out of argv**: the `tiredvpn client` reads `TIREDVPN_SECRET` from the
  environment (already supported by the client's `resolveSecret`).
- **TUN fd**: the plugin does `TUNSETIFF` with `IFF_TUN|IFF_NO_PI`, name
  `tiredvpn0`, no persist. The fd is inherited by the child (clear `FD_CLOEXEC`
  before exec, spawn with `LEAVE_DESCRIPTORS_OPEN`).
- **Addressing**: in fd mode the client does not assign `tun-ip`/`tun-peer-ip` -
  NM assigns them. MVP: fixed 10.8.0.2/24 ptp 10.8.0.1 (the client defaults);
  later, read the real assigned address over the client control-socket.
- **DNS**: default is to leave DNS to the connection's ipv4 setting; MVP is
  configurable via the keyfile `dns` key.
- **Reap**: `g_child_watch_add` on the pid -> on exit send FAILED and clean up.

## Open questions (in tiredvpn-oss)
- Confirm `-android` on Linux fully skips netlink configuration so NM owns the
  interface without a conflict (if not, a small `-host-managed` flag is needed).
- A way to learn the tunnel's assigned IP (the control-socket used for Android
  can be reused).

## Definition of Done
- meson build passes in CI (container with libnm-dev).
- `nmcli con up` brings the tunnel up on the test server; `down` reverts.
- The package installs the `.name`, the service binary into `$libexecdir`, and
  the D-Bus policy.
