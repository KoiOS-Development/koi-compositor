project('koi-compositor', ['vala', 'c'],
  version: '0.1.0',
  meson_version: '>= 1.0')

# koi-compositor: picom for Koi OS (settings window + CLI).
#   meson setup build --prefix ~/.local && meson install -C build

build_config = configure_file(
  output: 'build-config.vala',
  configuration: {'BINDIR': get_option('prefix') / get_option('bindir')},
  input: 'src/build-config.vala.in')

executable('koi-compositor',
  'src/main.vala',
  'src/settings.vala',
  'src/config.vala',
  'src/picom.vala',
  'src/window.vala',
  build_config,
  dependencies: [
    dependency('gtk+-3.0'),
    dependency('libwnck-3.0'),
    meson.get_compiler('vala').find_library('posix'),
  ],
  c_args: ['-w', '-DWNCK_I_KNOW_THIS_IS_UNSTABLE'],
  install: true)

install_data('data/org.koi.Compositor.desktop',
  install_dir: get_option('datadir') / 'applications')
