project('tiredvpn-network-manager', 'c',
  version: run_command('cat', 'VERSION', check: true).stdout().strip(),
  license: 'GPL-2.0-or-later',
  meson_version: '>= 0.53.0',
  default_options: ['c_std=gnu11', 'warning_level=2'],
)

cc = meson.get_compiler('c')

prefix     = get_option('prefix')
libdir     = get_option('libdir')
libexecdir = get_option('libexecdir')
datadir    = get_option('datadir')

# NM plugin .so dir and VPN .name dir. Name files always live under
# /usr/lib/NetworkManager/VPN (arch-independent lib, not libdir/lib64).
plugindir   = prefix / libdir / 'NetworkManager'
vpnnamedir  = prefix / 'lib' / 'NetworkManager' / 'VPN'
uidir       = prefix / datadir / meson.project_name()

dbus_conf_dir = get_option('dbus_conf_dir')
if dbus_conf_dir == ''
  dbus_conf_dir = datadir / 'dbus-1' / 'system.d'
endif

# Dependencies.
libnm_dep  = dependency('libnm', version: '>= 1.20')
gio_dep    = dependency('gio-2.0', version: '>= 2.66')
gmod_dep   = dependency('gmodule-2.0')

common_c_args = [
  '-DNM_TIREDVPN_BINARY="@0@"'.format(get_option('tiredvpn_bin')),
  '-DG_LOG_DOMAIN="nm-tiredvpn"',
  '-DUIDIR="@0@"'.format(uidir),
  '-DPLUGINDIR="@0@"'.format(plugindir),
]

# Shared helper sources compiled into every artifact.
common_sources = files(
  'src/nm-tiredvpn-helpers.c',
  'src/nm-tiredvpn-uri.c',
)

incdir = include_directories('src')

# 1. VPN service daemon (libexec). Uses libnm + gio, no GTK.
executable('nm-tiredvpn-service',
  ['src/nm-tiredvpn-service.c'] + common_sources,
  dependencies: [libnm_dep, gio_dep],
  include_directories: incdir,
  c_args: common_c_args,
  install: true,
  install_dir: libexecdir,
)

# 2. Core editor plugin (no GTK): factory + import/export + dlopen the GUI so.
shared_module('nm-vpn-plugin-tiredvpn',
  ['src/nm-tiredvpn-editor-plugin.c'] + common_sources,
  name_prefix: 'lib',
  dependencies: [libnm_dep, gio_dep, gmod_dep],
  include_directories: incdir,
  c_args: common_c_args,
  install: true,
  install_dir: plugindir,
)

# 3. GTK3 GUI editor (optional).
if get_option('gnome')
  gtk_dep = dependency('gtk+-3.0', version: '>= 3.4')
  shared_module('nm-vpn-plugin-tiredvpn-editor',
    ['src/nm-tiredvpn-editor.c'] + common_sources,
    name_prefix: 'lib',
    dependencies: [libnm_dep, gio_dep, gmod_dep, gtk_dep],
    include_directories: incdir,
    c_args: common_c_args,
    install: true,
    install_dir: plugindir,
  )
  gtk4_dep = dependency('gtk4')
  subdir('tests')
  shared_module('nm-gtk4-vpn-plugin-tiredvpn-editor',
    ['src/nm-tiredvpn-editor.c'] + common_sources,
    dependencies: [libnm_dep, gio_dep, gmod_dep, gtk4_dep],
    include_directories: incdir,
    c_args: common_c_args,
    install: true,
    install_dir: plugindir,
  )
  install_data('data/nm-tiredvpn-dialog.ui', 'data/nm-tiredvpn-dialog-gtk4.ui', install_dir: uidir)
endif

# .name service descriptor (substitutes libexec/plugin paths).
name_conf = configuration_data()
name_conf.set('LIBEXECDIR', prefix / libexecdir)
name_conf.set('PLUGINDIR', plugindir)
configure_file(
  input: 'data/nm-tiredvpn-service.name.in',
  output: 'nm-tiredvpn-service.name',
  configuration: name_conf,
  install: true,
  install_dir: vpnnamedir,
)

# D-Bus system policy.
install_data('data/nm-tiredvpn-service.conf', install_dir: dbus_conf_dir)

summary({
  'prefix'      : prefix,
  'plugin dir'  : plugindir,
  'vpn name dir': vpnnamedir,
  'GTK editor'  : get_option('gnome'),
  'tiredvpn bin': get_option('tiredvpn_bin'),
})
