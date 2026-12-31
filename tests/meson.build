# Keep test modules separate so no installed plugins or UI files are needed.
test_args = [
  '-DPLUGINDIR="@0@"'.format(meson.current_build_dir()),
  '-DUIDIR="@0@"'.format(meson.current_source_dir() / '../data'),
]
test_core = shared_module('test-core', ['../src/nm-tiredvpn-editor-plugin.c'] + common_sources,
  dependencies: [libnm_dep, gio_dep, gmod_dep], c_args: test_args)
foreach pair : [[gtk_dep, 'nm-vpn-plugin-tiredvpn-editor'], [gtk4_dep, 'nm-gtk4-vpn-plugin-tiredvpn-editor']]
  gtk = pair[0]
  editor = shared_module(pair[1], ['../src/nm-tiredvpn-editor.c'] + common_sources,
    dependencies: [gtk, libnm_dep, gio_dep, gmod_dep], c_args: test_args)
  smoke = executable('test-' + gtk.name(), 'editor.c', '../src/nm-tiredvpn-helpers.c',
    dependencies: [gtk, libnm_dep, gmod_dep], include_directories: incdir)
  test(gtk.name(), smoke, args: [test_core, files('sample.tiredvpn')[0]], depends: editor)
endforeach
