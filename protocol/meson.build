fs = import('fs')
wl_protocol_dir = wlprotos.get_variable('pkgdatadir')
if not fs.is_dir(wl_protocol_dir)
  # development builds against an unpacked sysroot (scripts/devenv.sh)
  sysroot = run_command('sh', '-c', 'printf %s "$PKG_CONFIG_SYSROOT_DIR"', check: true).stdout()
  wl_protocol_dir = sysroot / wl_protocol_dir.substring(1)
endif
wayland_scanner = find_program('wayland-scanner', native: true)

protocols = [
  wl_protocol_dir / 'stable/xdg-shell/xdg-shell.xml',
  wl_protocol_dir / 'stable/tablet/tablet-v2.xml',
  wl_protocol_dir / 'unstable/xdg-decoration/xdg-decoration-unstable-v1.xml',
  wl_protocol_dir / 'unstable/pointer-constraints/pointer-constraints-unstable-v1.xml',
  wl_protocol_dir / 'staging/cursor-shape/cursor-shape-v1.xml',
  wl_protocol_dir / 'staging/color-management/color-management-v1.xml',
  wl_protocol_dir / 'staging/content-type/content-type-v1.xml',
  wl_protocol_dir / 'staging/tearing-control/tearing-control-v1.xml',
  wl_protocol_dir / 'staging/ext-foreign-toplevel-list/ext-foreign-toplevel-list-v1.xml',
  wl_protocol_dir / 'staging/ext-image-capture-source/ext-image-capture-source-v1.xml',
  wl_protocol_dir / 'staging/ext-image-copy-capture/ext-image-copy-capture-v1.xml',
  'wlr-layer-shell-unstable-v1.xml',
  'wlr-output-power-management-unstable-v1.xml',
  'wlr-output-management-unstable-v1.xml',
  'wlr-foreign-toplevel-management-unstable-v1.xml',
]

protocol_srcs = []
foreach xml : protocols
  protocol_srcs += custom_target(
    xml.underscorify() + '_c',
    input: xml,
    output: '@BASENAME@-protocol.c',
    command: [wayland_scanner, 'private-code', '@INPUT@', '@OUTPUT@'],
  )
  protocol_srcs += custom_target(
    xml.underscorify() + '_server_h',
    input: xml,
    output: '@BASENAME@-protocol.h',
    command: [wayland_scanner, 'server-header', '@INPUT@', '@OUTPUT@'],
  )
endforeach

protocol_dep = declare_dependency(
  sources: protocol_srcs,
  include_directories: include_directories('.'),
)
