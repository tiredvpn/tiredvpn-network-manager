# Epic: GNOME editor plugin (GTK3 GUI)

Implements PRD `docs/prd-gnome.md`. Depends on the `nm-plugin` epic.

## Architecture

`nm-connection-editor` / GNOME Settings load `libnm-vpn-plugin-tiredvpn-editor.so`
as a GModule and call `nm_vpn_editor_plugin_factory()` -> an `NMVpnEditorPlugin`
object. It can describe itself (name/service/capabilities), create an
`NMVpnEditor` (widget), and import/export.

```
nm-connection-editor
   |  dlopen editor.so, nm_vpn_editor_plugin_factory()
   v
NMVpnEditorPlugin (TiredvpnEditorPlugin)
   |  get_editor(conn) -> NMVpnEditor
   v
NMVpnEditor (TiredvpnEditor)  -- holds GtkBuilder(nm-tiredvpn-dialog.ui)
   |  get_widget() -> GObject (the form)
   |  update_connection() -> writes NMSettingVpn
```

The core plugin (`libnm-vpn-plugin-tiredvpn.so`) has no GTK dependency and
dlopen()s this editor `.so` from `get_editor()`, so nmcli never pulls GTK.

## Components and files

| file | role |
|---|---|
| `src/nm-tiredvpn-editor-plugin.c/.h` | `NMVpnEditorPlugin` factory, capabilities, import/export `tired://` |
| `src/nm-tiredvpn-editor.c` | `NMVpnEditor`: GtkBuilder, field <-> NMSettingVpn binding |
| `data/nm-tiredvpn-dialog.ui` | GtkBuilder GTK3: Gateway, Secret, Strategy, Routes, MTU |

## Streams

- **B1** editor-plugin factory + capabilities + type description
- **B2** GtkBuilder UI file (the form)
- **B3** `NMVpnEditor` field binding and validation
- **B4** import/export `tired://` (parser shared with core helpers)

## Technical decisions
- GTK3 (`gtk+-3.0`), because `nm-connection-editor` and the editor ABI are GTK3.
- MVP uses plain GtkEntry + a show-secret checkbox instead of libnma widgets.
- Strings in the gettext domain `tiredvpn-network-manager`.
- The `tired://` parser lives in `src/nm-tiredvpn-uri.c`, shared with core.

## Definition of Done
- The `.so` loads in `nm-connection-editor` (the "TiredVPN" type is visible, the
  form opens and saves).
- GNOME Settings shows the connection.
- `tired://` import/export round-trips.
- The `-Dgnome=true/false` meson option toggles the editor (headless servers do
  not need it).
