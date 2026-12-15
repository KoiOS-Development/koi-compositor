project('koi-compositor', 'c',
  version: '0.1.0',
  meson_version: '>= 1.0',
  default_options: ['c_std=gnu11', 'warning_level=2'])

# koi-compositor: picom for Koi OS (settings window + CLI).
#   meson setup build --prefix ~/.local && meson install -C build

executable('koi-compositor',
  'src/main.c',
  'src/settings.c',
  'src/config.c',
  'src/picom.c',
  'src/window.c',
  dependencies: [
    dependency('gtk+-3.0'),
    dependency('libwnck-3.0'),
    dependency('x11'),
  ],
  c_args: [
    # GObject signal callbacks often ignore some of their arguments.
    '-Wno-unused-parameter',
    '-DG_LOG_DOMAIN="koi-compositor"',
    # Where koi-compositor is installed (for the autostart entry).
    '-DBINDIR="@0@"'.format(get_option('prefix') / get_option('bindir')),
  ],
  install: true)

# The full path in Exec: GLib hides entries whose program isn't in PATH,
# and a session's PATH often lacks ~/.local/bin.
configure_file(input: 'data/org.koi.Compositor.desktop.in',
  output: 'org.koi.Compositor.desktop',
  configuration: {'BINDIR': get_option('prefix') / get_option('bindir')},
  install_dir: get_option('datadir') / 'applications')
