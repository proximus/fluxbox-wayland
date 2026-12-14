#!/bin/sh
# devenv.sh - environment for building and testing against the unpacked
# dependency root in ~/.local/fbwl-root (no root privileges needed).
#
#   . scripts/devenv.sh
#   meson setup build && ninja -C build
#
# Not needed once the -dev packages are installed system wide.
R=${FBWL_ROOT:-$HOME/.local/fbwl-root}
if [ -d "$R" ]; then
    export FBWL_ROOT=$R
    export PATH="$R/usr/bin:$PATH"
    export PKG_CONFIG_PATH="$R/usr/lib/x86_64-linux-gnu/pkgconfig:$R/usr/share/pkgconfig:$R/usr/lib/pkgconfig"
    export PKG_CONFIG_SYSROOT_DIR="$R"
    export CPATH="$R/usr/include:$R/usr/include/x86_64-linux-gnu"
    export LIBRARY_PATH="$R/usr/lib/x86_64-linux-gnu"
    export LDFLAGS="-Wl,-rpath-link,$R/usr/lib/x86_64-linux-gnu"
    export LD_LIBRARY_PATH="$R/usr/lib/x86_64-linux-gnu${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
    export PYTHONPATH="$R/usr/lib/python3/dist-packages"
    export XDG_DATA_DIRS="$R/usr/share:${XDG_DATA_DIRS:-/usr/local/share:/usr/share}"
    if [ -d "$R/usr/lib/x86_64-linux-gnu/gdk-pixbuf-2.0/2.10.0/loaders" ] && \
       [ ! -f /usr/lib/x86_64-linux-gnu/gdk-pixbuf-2.0/2.10.0/loaders.cache ]; then
        cache="$R/gdk-pixbuf-loaders.cache"
        [ -f "$cache" ] || GDK_PIXBUF_MODULEDIR="$R/usr/lib/x86_64-linux-gnu/gdk-pixbuf-2.0/2.10.0/loaders" \
            "$R/usr/lib/x86_64-linux-gnu/gdk-pixbuf-2.0/gdk-pixbuf-query-loaders" > "$cache" 2>/dev/null
        export GDK_PIXBUF_MODULE_FILE="$cache"
    fi
fi
