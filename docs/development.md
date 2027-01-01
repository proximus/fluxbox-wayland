# Building, debugging and testing

## Building

### The Ubuntu package

The newest build of `main` (Ubuntu 26.04, amd64), replaced by every push
whose tests pass:

```sh
wget https://github.com/proximus/fluxbox-wayland/releases/download/latest/fluxbox-wayland_latest_amd64.deb
sudo apt install ./fluxbox-wayland_latest_amd64.deb
```

Releases with a version of their own are under
[Releases](https://github.com/proximus/fluxbox-wayland/releases). To build
the package yourself:

```sh
scripts/build-deb.sh            # builds in a clean ubuntu:26.04 LXD container
sudo apt install ./dist/fluxbox-wayland_*_amd64.deb
```

The package installs next to Ubuntu's `fluxbox` package: the display
manager (GDM, ...) then offers both **Fluxbox** (X11) and **Fluxbox
(Wayland)**, and both use the same `~/.fluxbox`. A new user (no
`~/.fluxbox`) gets the default `init`, `keys` and `menu` there at the first
login, with the installed programs in the menu's Applications and a scale
that suits the monitor. Every build gets a higher
version (`<version>+gitYYYYMMDDHHMM.<commit>`, e.g. `0.3.0+git…`, the same in the CI's packages;
`scripts/deb-version.sh`), so installing a newer `.deb` is an upgrade; `sudo apt remove fluxbox-wayland` removes it again. The build only
needs LXD (`lxd init --minimal` once) and nothing else on the host.

### From source

```sh
sudo apt build-dep ./           # the build dependencies of debian/control
meson setup build
ninja -C build
ninja -C build test
sudo meson install -C build --skip-subprojects
```

wlroots is bundled (`subprojects/wlroots`: 0.20.3 with an XWayland fix
from wlroots' master; Ubuntu 26.04 ships 0.19, see
`subprojects/README.md`) and linked into the binary; `--skip-subprojects`
keeps its headers and library out of the installation.
`meson setup build -Dwlroots=system` builds against the system's
`wlroots-0.20` (0.20.3 or newer) instead.

Without root, `scripts/devenv.sh` builds against debs unpacked into
`~/.local/fbwl-root` (see the script).

## Debugging

* The log of the session is `~/.local/state/fluxbox-wayland/fluxbox-wayland.log`.
* `export FBWL_TRACE=xdg,x11` in `~/.fluxbox/startup-wayland.env` traces
  windows in the log, for applications that fight the window manager or
  hang: `xdg` what Wayland windows are told (configures), acknowledge,
  commit and ask for (maximize, fullscreen, move, resize); `x11` every
  request of X11 applications and every reply; `grab` interactive moves and
  resizes; `sync` each commit's explicit sync points; `frame` each late
  refresh while adaptive sync holds the desktop steady (its gap, rendered
  or a repeat, and why: the main loop busy, a slow commit or a late page
  flip; `_outputs` counts them); `focus` each window that gets the focus
  (and which had it), each mouse button and what an iconbar click hit;
  `place` where each new window is placed and why (over its parent, a
  dialog or splash centred, the position an X11 program asks for, or
  `windowPlacement`), and a dialog that names its parent later;
  `all` all of them.
  (`FBWL_TRACE_X11=1`, the older name, is `x11,grab`.)
* A buffer of an explicit sync program (Firefox on NVIDIA) that the
  compositor holds for 3 s without showing it is logged as an error, naming
  its surface: the program may wait for its release point (wlroots signals
  it once nothing holds the buffer).
* `fluxbox-remote-wayland _menutree` prints the root menu as it was built
  from the menu file (and its includes), one item per line.

## Testing

Every push to GitHub builds fluxbox-wayland, runs all tests below in an
Ubuntu 26.04 container and builds the .deb (`.github/workflows/ci.yml`,
the .deb is an artifact of the run). `scripts/ci.sh` does the same on any
fresh Ubuntu 26.04, as root (e.g. `lxc launch ubuntu:26.04`); without a
`~/.fluxbox` the tests use `tests/data/fluxbox` (fluxbox' stock keys and
usual settings).

`FBWL_TEST_DIAG=1` makes tests print what they found when something they
wait for does not happen (the window's X11 state, the compositor log); the
CI sets it. `FBWL_TEST_OUTPUT_MODEL` gives outputs without a model that one (their
port as serial). `FBWL_TEST_OUTPUT_MM=WxH` gives outputs without a physical
size (the headless ones) that size in mm, for the automatic scale
(`tests/autoscale.sh`); `NORC=1 scripts/headless.sh start` starts it
without `-rc`, as a login does (`tests/newuser.sh`). `SANITIZE=1 scripts/ci.sh` runs all tests with the
AddressSanitizer/UBSan build (`build-asan`), as the CI's second test job
does. For a failing test, `scripts/ci.sh` collects the logs of all its
compositors and its screenshots in `ci-artifacts/<test>/`; on GitHub they
are an artifact of the run. `scripts/ci.sh -j N` runs N tests side by side
(GitHub: as many as the runner has processors), each in its own directory
(`FBWL_RUN`, `scripts/ci-test.sh`) with its own compositor; a build that is
there is used (`--wipe` builds from scratch, `--no-deps` installs nothing).
Each test's time is in its line, the slowest ones at the end.

Tests wait for what they check, not for a fixed time: `tests/lib/wait.sh`
(`wait_for WANT CMD`, `wait_until CMD`) and `tests/lib/fbwl.sh` (a reload
done, every window drawn at its size, the focused window, the compositor
stopped), on what `fluxbox-remote-wayland` tells (`_reloads`,
`_windows configuring=`, `_audio`, ...). A pause of a fixed time is only
for checking that something does not happen, or for a timer of the
compositor.

`scripts/headless.sh` runs the compositor on a virtual output (on a copy of
`~/.fluxbox`; `pid`, `running` and `stop` for its own, by its process id),
`tests/fbwl-input` drives it with virtual pointer/keyboard and
`tests/interactive*.sh`, `tests/lifecycle.sh` are scripted scenarios.
