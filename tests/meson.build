tests_exe = executable('test_core', 'test_core.cc',
  dependencies: [core_dep],
  cpp_args: ['-DTEST_DATA="@0@"'.format(meson.current_source_dir() / 'data'),
             '-DSTYLES_DIR="@0@"'.format(meson.project_source_root() / 'data' / 'styles')],
)
test('core', tests_exe)

# virtual input driver for interactive tests (scripts/headless.sh, tests/interactive.sh)
input_protos = []
foreach xml : ['protocol/wlr-virtual-pointer-unstable-v1.xml', 'protocol/virtual-keyboard-unstable-v1.xml']
  input_protos += custom_target(xml.underscorify() + '_client_h', input: xml,
    output: '@BASENAME@-client-protocol.h',
    command: [wayland_scanner, 'client-header', '@INPUT@', '@OUTPUT@'])
  input_protos += custom_target(xml.underscorify() + '_client_c', input: xml,
    output: '@BASENAME@-protocol.c',
    command: [wayland_scanner, 'private-code', '@INPUT@', '@OUTPUT@'])
endforeach
executable('fbwl-input', 'fbwl-input.c', input_protos,
  dependencies: [wayland_c, xkbcommon])

# X11 client behaving like Chromium/CEF for tests/x11focus.sh
executable('x11-focusloop', 'x11-focusloop.c', dependencies: [xcb, xcb_icccm])
executable('x11-animate', 'x11-animate.c', dependencies: [xcb])

# xdg client with a margin around its window geometry for tests/csd.sh
xdg_client_protos = [
  custom_target('xdg_shell_client_h', input: wl_protocol_dir / 'stable/xdg-shell/xdg-shell.xml',
    output: 'xdg-shell-client-protocol.h',
    command: [wayland_scanner, 'client-header', '@INPUT@', '@OUTPUT@']),
  custom_target('xdg_shell_client_c', input: wl_protocol_dir / 'stable/xdg-shell/xdg-shell.xml',
    output: 'xdg-shell-client-protocol.c',
    command: [wayland_scanner, 'private-code', '@INPUT@', '@OUTPUT@']),
]
foreach xml : ['unstable/idle-inhibit/idle-inhibit-unstable-v1.xml', 'staging/xdg-toplevel-icon/xdg-toplevel-icon-v1.xml']
  xdg_client_protos += custom_target(xml.underscorify() + '_client_h', input: wl_protocol_dir / xml,
    output: '@BASENAME@-client-protocol.h',
    command: [wayland_scanner, 'client-header', '@INPUT@', '@OUTPUT@'])
  xdg_client_protos += custom_target(xml.underscorify() + '_client_c', input: wl_protocol_dir / xml,
    output: '@BASENAME@-client-protocol.c',
    command: [wayland_scanner, 'private-code', '@INPUT@', '@OUTPUT@'])
endforeach
csd_protos = []
foreach xml : ['staging/fractional-scale/fractional-scale-v1.xml', 'staging/content-type/content-type-v1.xml']
  foreach kind : ['client-header', 'private-code']
    csd_protos += custom_target(xml.underscorify() + '_' + kind.underscorify(),
      input: wl_protocol_dir / xml,
      output: kind == 'client-header' ? '@BASENAME@-client-protocol.h' : '@BASENAME@-client-protocol.c',
      command: [wayland_scanner, kind, '@INPUT@', '@OUTPUT@'])
  endforeach
endforeach
executable('csd-client', 'csd-client.c', xdg_client_protos, csd_protos, dependencies: [wayland_c])
executable('x11-pointer', 'x11-pointer.c', dependencies: [xcb])
# a lock screen (ext-session-lock-v1) for tests/lock.sh
lock_protos = []
foreach kind : ['client-header', 'private-code']
  lock_protos += custom_target('ext_session_lock_' + kind.underscorify(),
    input: wl_protocol_dir / 'staging/ext-session-lock/ext-session-lock-v1.xml',
    output: kind == 'client-header' ? '@BASENAME@-client-protocol.h' : '@BASENAME@-client-protocol.c',
    command: [wayland_scanner, kind, '@INPUT@', '@OUTPUT@'])
endforeach
executable('lock-client', 'lock-client.c', lock_protos, dependencies: [wayland_c])
# copies and pastes for tests/clipboard.sh
clip_protos = []
foreach kind : ['client-header', 'private-code']
  clip_protos += custom_target('primary_selection_' + kind.underscorify(),
    input: wl_protocol_dir / 'unstable/primary-selection/primary-selection-unstable-v1.xml',
    output: kind == 'client-header' ? '@BASENAME@-client-protocol.h' : '@BASENAME@-client-protocol.c',
    command: [wayland_scanner, kind, '@INPUT@', '@OUTPUT@'])
endforeach
executable('clip-client', 'clip-client.c', clip_protos, xdg_client_protos, dependencies: [wayland_c])
# a parent and its dialog in two programs (xdg-foreign, xdg-dialog) for tests/xdgdialog.sh
dialog_protos = []
foreach xml : ['unstable/xdg-foreign/xdg-foreign-unstable-v1.xml', 'unstable/xdg-foreign/xdg-foreign-unstable-v2.xml',
               'staging/xdg-dialog/xdg-dialog-v1.xml']
  foreach kind : ['client-header', 'private-code']
    dialog_protos += custom_target(xml.underscorify() + '_' + kind.underscorify(), input: wl_protocol_dir / xml,
      output: kind == 'client-header' ? '@BASENAME@-client-protocol.h' : '@BASENAME@-client-protocol.c',
      command: [wayland_scanner, kind, '@INPUT@', '@OUTPUT@'])
  endforeach
endforeach
executable('dialog-client', 'dialog-client.c', dialog_protos, xdg_client_protos, dependencies: [wayland_c])
# a window that asks for the focus or rings the bell, for tests/urgency.sh
activate_protos = []
foreach xml : ['staging/xdg-activation/xdg-activation-v1.xml', 'staging/xdg-system-bell/xdg-system-bell-v1.xml']
  foreach kind : ['client-header', 'private-code']
    activate_protos += custom_target(xml.underscorify() + '_' + kind.underscorify(), input: wl_protocol_dir / xml,
      output: kind == 'client-header' ? '@BASENAME@-client-protocol.h' : '@BASENAME@-client-protocol.c',
      command: [wayland_scanner, kind, '@INPUT@', '@OUTPUT@'])
  endforeach
endforeach
executable('activate-client', 'activate-client.c', activate_protos, xdg_client_protos, dependencies: [wayland_c])
# drag and drop within a window with the icon under the pointer, for tests/dnd.sh
executable('dnd-client', 'dnd-client.c', xdg_client_protos, dependencies: [wayland_c])
# a window drawing at every frame callback with a tearing hint, for tests/tearing.sh
tearing_protos = []
foreach kind : ['client-header', 'private-code']
  tearing_protos += custom_target('tearing_control_' + kind.underscorify(),
    input: wl_protocol_dir / 'staging/tearing-control/tearing-control-v1.xml',
    output: kind == 'client-header' ? '@BASENAME@-client-protocol.h' : '@BASENAME@-client-protocol.c',
    command: [wayland_scanner, kind, '@INPUT@', '@OUTPUT@'])
endforeach
executable('tearing-client', 'tearing-client.c', xdg_client_protos, tearing_protos, dependencies: [wayland_c])
# a window that answers configures late (a busy video player), for tests/configure.sh
executable('slow-client', 'slow-client.c', xdg_client_protos, dependencies: [wayland_c])
# an X11 window with a _NET_WM_ICON for tests/icons.sh
executable('x11-icon', 'x11-icon.c', dependencies: [xcb])
executable('x11-trayicon', 'x11-trayicon.c', dependencies: [xcb])
executable('x11-position', 'x11-position.c', dependencies: [xcb, xcb_icccm])
executable('x11-selfmove', 'x11-selfmove.c', dependencies: [xcb])
# a StatusNotifierItem with a dbusmenu for tests/tray.sh
executable('sni-item', 'sni-item.c', dependencies: [libsystemd])
# a media player over MPRIS for tests/mediakeys.sh
executable('mpris-player', 'mpris-player.c', dependencies: [libsystemd])
# the rounded clip of the bundled wlroots render pass, drawn by the renderer
# WLR_RENDERER picks (tests/render-corners.sh: pixman; gles2 and vulkan on a GPU)
if get_option('wlroots') != 'system'
  executable('render-corners', 'render-corners.c', dependencies: [wlroots, wayland_s, pixman],
    c_args: ['-DWLR_USE_UNSTABLE'])
endif
