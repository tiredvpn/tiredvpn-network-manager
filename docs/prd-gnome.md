# PRD: GNOME / GUI support (NM editor plugin)

## Problem

Even with a working VPN plugin (PRD `prd-nm-plugin.md`), tiredvpn cannot be
configured in GNOME: Settings -> Network -> "+" -> VPN has no "TiredVPN" type,
and `nm-connection-editor` shows no form. The reason is a missing editor plugin
(`NMVpnEditorPlugin`) that draws the GTK settings widget and handles
import/export.

## Goal

A GTK3 editor plugin that GNOME Settings and `nm-connection-editor` pick up,
showing the tiredvpn connection dialog. Plus import/export of `tired://` and
keyfiles.

## User stories

- As a GNOME user, I click "+" in the VPN section, pick "TiredVPN", fill in
  server/secret/strategy/routes - and the connection is ready, no terminal.
- As a user, I import a `.tiredvpn` file or a `tired://` link via the "Import
  saved VPN configuration" dialog.
- As a user, I edit an existing connection and see my values.

## Requirements

### Functional
1. `libnm-vpn-plugin-tiredvpn-editor.so` implements `NMVpnEditorPlugin`
   (factory `nm_vpn_editor_plugin_factory`) + `NMVpnEditor`.
2. A GtkBuilder UI (`nm-tiredvpn-dialog.ui`): Gateway (server host:port), Secret
   (with show/secret-flags), Strategy, Routes, MTU.
3. `update_connection` -> validation and write into `NMSettingVpn`.
4. Import/Export: `IMPORT | EXPORT` capability, parse/build `tired://`.
5. An icon/name of type "TiredVPN" in the VPN list.
6. GTK3 (the `nm-connection-editor` ABI).

### Non-functional
- Strings ready for translation (gettext), translation itself later.
- No heavy dependencies beyond `libnm` and `gtk+-3.0`.

## Dependencies
- Requires task A (the service/core plugin) - the editor writes the same keyfile
  keys.

## Acceptance criteria
- `nm-connection-editor` shows "TiredVPN" under "+", the form opens and saves.
- GNOME Settings shows and edits the connection.
- `tired://` import/export round-trips.
- The package installs the `.so` into `$libdir/NetworkManager` and the `.ui` into
  `$datadir`.
