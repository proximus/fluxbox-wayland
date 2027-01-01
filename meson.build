project('fluxbox-wayland', ['c', 'cpp'],
  version: '0.3.0',
  license: 'MIT',
  meson_version: '>=1.0.0',
  default_options: [
    'cpp_std=c++20',
    'warning_level=2',
    'buildtype=debugoptimized',
  ],
)

add_project_arguments([
    '-DWLR_USE_UNSTABLE',
    '-DFBWL_VERSION="@0@"'.format(meson.project_version()),
    '-DFBWL_DATADIR="@0@"'.format(get_option('prefix') / get_option('datadir') / 'fluxbox-wayland'),
    '-DFBWL_LIBEXECDIR="@0@"'.format(get_option('prefix') / get_option('libexecdir') / 'fluxbox-wayland'),
    '-Wno-unused-parameter',
    '-Wno-missing-field-initializers',
  ], language: ['c', 'cpp'])
# The wlroots C headers are included through src/wlr.hh which needs these.
add_project_arguments(['-Wno-pedantic'], language: 'cpp')

# wlroots: by default the bundled one (subprojects/wlroots: 0.20.3 and an
# XWayland fix from master, see subprojects/README.md), static, in the
# binary; -Dwlroots=system for the distribution's (#64)
if get_option('wlroots') == 'system'
  # 0.20.3: a surface committed before it is paired with its X11 window is
  # mapped (before, it stayed invisible)
  wlroots = dependency('wlroots-0.20', version: '>=0.20.3')
else
  wlroots_proj = subproject('wlroots', default_options: [
    'default_library=static', 'examples=false', 'werror=false',
    'xwayland=enabled', 'session=enabled', 'color-management=enabled', 'libliftoff=enabled',
    'xcb-errors=enabled', 'renderers=gles2,vulkan', 'backends=drm,libinput,x11',
    'allocators=gbm,udmabuf',
  ])
  wlroots = wlroots_proj.get_variable('wlroots')
endif
# round window content (#11): the bundled wlroots' rounded clip on scene
# trees (subprojects/README.md); a system wlroots without it keeps the
# corners to the decorations
if get_option('wlroots') != 'system' or meson.get_compiler('c').has_header_symbol(
    'wlr/types/wlr_scene.h', 'wlr_scene_tree_set_rounded_clip', dependencies: wlroots,
    args: ['-DWLR_USE_UNSTABLE'])
  add_project_arguments(['-DFBWL_ROUNDED_CLIP'], language: ['c', 'cpp'])
endif
wayland_s = dependency('wayland-server')
wayland_c = dependency('wayland-client')
wlprotos  = dependency('wayland-protocols', version: '>=1.41')
xkbcommon = dependency('xkbcommon')
pixman    = dependency('pixman-1')
cairo     = dependency('cairo')
pango     = dependency('pangocairo')
gdkpixbuf = dependency('gdk-pixbuf-2.0')
xcb       = dependency('xcb')
xcb_icccm = dependency('xcb-icccm')
libinput  = dependency('libinput')
libdrm    = dependency('libdrm') # drm_fourcc.h (src/wlr.hh)
threads   = dependency('threads')
libsystemd = dependency('libsystemd') # sd-bus: the system tray (StatusNotifierItem)
libpulse = dependency('libpulse') # the sound server (PipeWire's pipewire-pulse or PulseAudio)
gio       = dependency('gio-2.0')    # the icon theme setting (GSettings)

subdir('protocol')

srcs = files(
  'src/main.cc',
  'src/Server.cc',
  'src/Output.cc',
  'src/Input.cc',
  'src/Window.cc',
  'src/Client.cc',
  'src/XdgClient.cc',
  'src/XwlClient.cc',
  'src/Frame.cc',
  'src/SceneImage.cc',
  'src/LayerShell.cc',
  'src/Commands.cc',
  'src/Keys.cc',
  'src/Menu.cc',
  'src/MenuParser.cc',
  'src/Toolbar.cc',
  'src/Placement.cc',
  'src/Remember.cc',
  'src/ClientPattern.cc',
  'src/Background.cc',
  'src/Ipc.cc',
  'src/OutputManagement.cc',
  'src/ForeignToplevel.cc',
  'src/ScreenIdle.cc',
  'src/Tray.cc',
  'src/WindowIcon.cc',
  'src/Slit.cc',
  'src/Logind.cc',
  'src/Clipboard.cc',
  'src/Tooltip.cc',
  'src/TextDialog.cc',
  'src/SyncBuffers.cc',
  'src/Process.cc',
  'src/Audio.cc',
  'src/LevelOsd.cc',
  'src/PulseLoop.cc',
  'src/VolumeSlider.cc',
  'src/UserBus.cc',
  'src/Mpris.cc',
  'src/Brightness.cc',
)

# Everything that does not need wlroots lives in a static library so the
# unit tests can link against it without a running compositor.
core_srcs = files(
  'src/Spawn.cc',
  'src/Hdr.cc',
  'src/ResourceDB.cc',
  'src/Color.cc',
  'src/Texture.cc',
  'src/Font.cc',
  'src/Theme.cc',
  'src/Config.cc',
  'src/StringUtil.cc',
  'src/KeysParser.cc',
  'src/CommandParser.cc',
  'src/MenuFile.cc',
  'src/AppsFile.cc',
  'src/Image.cc',
  'src/OutputModes.cc',
  'src/KeyboardConfig.cc',
  'src/ResizeDirection.cc',
  'src/IdlePolicy.cc',
  'src/ClipboardPolicy.cc',
  'src/FocusProtection.cc',
  'src/IconTheme.cc',
  'src/SlitLayout.cc',
  'src/InputConfig.cc',
  'src/LineEdit.cc',
  'src/DefaultFiles.cc',
  'src/DesktopApps.cc',
  'src/ToolbarSettings.cc',
  'src/Corners.cc',
  'src/AppsEdit.cc',
  'src/Trace.cc',
  'src/AdaptiveSync.cc',
  'src/AudioCommands.cc',
  'src/RefreshStats.cc',
  'src/Programs.cc',
  'src/MediaPlayers.cc',
  'src/DdcCommands.cc',
  'src/MimeDefaults.cc',
  'src/HeldBuffers.cc',
)

core_deps = [cairo, pango, gdkpixbuf, xkbcommon]
# data/defaults (init, keys, menu) built in: written into ~/.fluxbox for a
# new user, and what applies when a file cannot be read
python = find_program('python3')
defaults_h = custom_target('defaults-h',
  input: ['scripts/embed-defaults.py', 'data/defaults/init', 'data/defaults/keys', 'data/defaults/menu'],
  output: 'DefaultsData.hh',
  command: [python, '@INPUT0@', '@OUTPUT@', 'kDefaultInit=@INPUT1@', 'kDefaultKeys=@INPUT2@',
            'kDefaultMenu=@INPUT3@'],
)
core_srcs += [defaults_h]
core = static_library('fbwlcore', core_srcs, dependencies: core_deps)
core_dep = declare_dependency(link_with: core, dependencies: core_deps,
  include_directories: include_directories('src'))

executable('fluxbox-wayland', srcs,
  dependencies: [core_dep, wlroots, wayland_s, xkbcommon, pixman, cairo, pango,
                 gdkpixbuf, xcb, xcb_icccm, libdrm, libinput, threads, libsystemd, libpulse, gio, protocol_dep],
  install: true,
)

executable('fluxbox-remote-wayland', 'src/remote/fluxbox-remote.cc', install: true)
# the X11 tray (XEmbed) -> StatusNotifierItem bridge, started by the compositor
xcb_damage = dependency('xcb-damage')
executable('fluxbox-wayland-xembed', 'src/fluxbox-wayland-xembed.cc',
  dependencies: [xcb, xcb_damage, libsystemd],
  install: true, install_dir: get_option('libexecdir') / 'fluxbox-wayland',
)

install_data('data/fluxbox-wayland.desktop', install_dir: get_option('datadir') / 'wayland-sessions')
install_data('data/startfluxbox-wayland', install_dir: get_option('bindir'), install_mode: 'rwxr-xr-x')
install_subdir('data/styles', install_dir: get_option('datadir') / 'fluxbox-wayland')
# xdg-desktop-portal reads it from its own data dir (/usr/share), not /usr/local
install_data('data/fluxbox-portals.conf', install_dir: get_option('datadir') / 'xdg-desktop-portal')

if get_option('tests')
  subdir('tests')
endif
