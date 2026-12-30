<h1 align="center">fluxbox-wayland</h1>
<p align="center">The fluxbox window manager on Wayland.</p>
<p align="center">
    <a href="https://github.com/proximus/fluxbox-wayland/actions/workflows/ci.yml"><img alt="CI" src="https://github.com/proximus/fluxbox-wayland/actions/workflows/ci.yml/badge.svg"></a>
    <a href="https://github.com/proximus/fluxbox-wayland/releases"><img alt="Release" src="https://img.shields.io/github/v/release/proximus/fluxbox-wayland?sort=semver&logo=github"></a>
    <a href="COPYING"><img alt="License: MIT" src="https://img.shields.io/badge/license-MIT-blue.svg"></a>
</p>
<p align="center">
    <a href="#getting-started">Getting started</a> | <a href="docs/configuration.md">Configuration</a> | <a href="docs/settings.md">All settings</a> | <a href="docs/differences.md">Differences from fluxbox</a>
</p>

<table>
<tr>
<td width="50%"><a href="docs/screenshots/BlueNight.png"><img src="docs/screenshots/BlueNight.png" alt="BlueNight style" width="100%"></a></td>
<td width="50%"><a href="docs/screenshots/Emerge.png"><img src="docs/screenshots/Emerge.png" alt="Emerge style" width="100%"></a></td>
</tr>
<tr><td>BlueNight</td><td>Emerge</td></tr>
<tr>
<td width="50%"><a href="docs/screenshots/zimek_darkblue.png"><img src="docs/screenshots/zimek_darkblue.png" alt="zimek_darkblue style" width="100%"></a></td>
<td width="50%"><a href="docs/screenshots/Flux.png"><img src="docs/screenshots/Flux.png" alt="Flux style" width="100%"></a></td>
</tr>
<tr><td>zimek_darkblue</td><td>Flux</td></tr>
</table>

## About

fluxbox-wayland is a Wayland compositor that looks and works like fluxbox.
It reads your `~/.fluxbox` as it is: the same styles, keys, menus and apps
file, shared with X11 fluxbox, so you can switch between the two at the
login screen. It is built on wlroots and written in C++.

## Features

- **Your fluxbox setup as it is** — `init`, `keys`, `menu`, `apps`, `overlay`
  and all 30 stock styles
- **The fluxbox look** — titlebars with tabs, handles and grips, every
  fluxbox texture, the toolbar and the menus
- **fluxbox' window management** — workspaces, layers, focus models, edge
  snapping, placement, MRU alt-tab, about 130 commands, key chains and key
  modes, mouse bindings
- **Restart without losing windows** — `Restart` and `Reconfigure` read
  everything again and every window stays where it is
- **X11 programs** through XWayland, sharp at any scale; dock apps in the
  [slit](docs/configuration.md#slit)
- **[System tray](docs/configuration.md#system-tray)** — current applications
  (StatusNotifierItem, AppIndicator) and old X11 ones (XEmbed)
- **[Monitors](docs/configuration.md#monitors)** — the highest refresh rate by default, a
  mode menu that falls back on its own, settings per monitor
- **[Sharp scaling](docs/configuration.md#scaling)** — fractional scaling, picked from the
  monitor's size
- **[HDR](docs/configuration.md#hdr)** for each monitor, and color management:
  HDR videos and games in HDR, the desktop as before
- **[Gaming](docs/settings.md#monitors-scale-and-rendering)** — adaptive sync (VRR)
  for fullscreen windows, or only for games so a video does not flicker,
  tearing, a frame rate tool in the toolbar
- **[Special keys](docs/settings.md#special-keys)** — volume, microphone, brightness
  (DDC/CI) and media players (MPRIS) work without a keys file entry, with an
  on-screen level
- **A volume tool** in the toolbar — a slider, the output and input to
  use, and each program's own volume
- **[Clipboard](docs/configuration.md#clipboard)** — what was copied stays after its program quits
- **[Lock screen](docs/configuration.md#lock-screen) and [screen off](docs/configuration.md#oled-monitors-burn-in)** —
  swaylock and friends, locking before sleep, OLED friendly dimming
- **[Run dialog](docs/configuration.md#run-dialog-and-text-input-dialogs)** — `fbrun` built
  in, with completion and history
- **Window icons** everywhere — the iconbar, the tabs and the menus
- **Wayland protocols** for panels, launchers, screenshots, screen sharing,
  `wlr-randr` and `kanshi`

The full list: [docs/features.md](docs/features.md).

## Install

On **Ubuntu 26.04** (amd64):

```sh
wget https://github.com/proximus/fluxbox-wayland/releases/download/latest/fluxbox-wayland_latest_amd64.deb
sudo apt install ./fluxbox-wayland_latest_amd64.deb
```

That is the newest build of `main`; versioned releases are under
[Releases](https://github.com/proximus/fluxbox-wayland/releases). On other
systems, build it from source: [docs/development.md](docs/development.md).

## Getting started

1. Log out and choose **Fluxbox (Wayland)** in the login screen (from a
   text console: `startfluxbox-wayland`).
2. Your `~/.fluxbox` is used as it is. Without one, the first login makes
   one with the default `init`, `keys` and `menu`.
3. Programs to start with the session go into `~/.fluxbox/startup-wayland`,
   and settings only fluxbox-wayland knows into `~/.fluxbox/init-wayland`.

The session's log is `~/.local/state/fluxbox-wayland/fluxbox-wayland.log`.

## Status

fluxbox-wayland is used every day on its author's desktop. Some questions
you may have:

- **Multi-monitor**: yes, with a scale, mode and position per monitor.
- **Fractional scaling**: yes; Wayland programs, the titlebars and the
  menus stay sharp.
- **NVIDIA**: yes, with the proprietary driver (and AMD, Intel, nouveau):
  [GPU support](docs/gpu.md).
- **XWayland**: yes, built in. Games and Steam work.
- **HDR**: yes, for each monitor, with the Vulkan renderer: [HDR](docs/configuration.md#hdr).
- **Not there yet**: vertical toolbars, rounded corners, KDE and
  WindowMaker dock apps; see [Differences from fluxbox](docs/differences.md).

## Documentation

- [Features](docs/features.md), in detail
- [Configuration](docs/configuration.md): starting a session, Wayland-only settings, the
  keyboard and mouse, monitors, HDR and scaling, the clipboard, the tray and the
  slit, the lock screen
- [All settings](docs/settings.md), with their defaults
- [Differences from X11 fluxbox](docs/differences.md)
- [GPU support](docs/gpu.md)
- [Building, debugging and testing](docs/development.md)

## Why

I have used fluxbox since I was a little kid and I still really love it to
this day. I couldn't find any Wayland or HDR support for fluxbox, so I tried
a couple of other window managers, but they were too fancy-pancy and I kept
going back to fluxbox. So this project brings fluxbox to Wayland instead.

## Acknowledgements

- [fluxbox](https://github.com/fluxbox/fluxbox) — the window manager this
  follows: its configuration, styles and parts of its code
- [wlroots](https://gitlab.freedesktop.org/wlroots/wlroots) — the Wayland
  compositor library it is built on

## License

MIT, see [COPYING](COPYING). This is an unofficial, independent project. It
is not affiliated with or endorsed by the fluxbox developers. It reuses
fluxbox' configuration format, its styles and parts of its code, under the
MIT license ([COPYING.fluxbox](COPYING.fluxbox)).
