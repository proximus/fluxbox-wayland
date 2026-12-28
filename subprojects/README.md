# Bundled libraries

## wlroots

`wlroots/` is wlroots 0.19.3 (https://gitlab.freedesktop.org/wlroots/wlroots,
tag 0.19.3) with two fixes from wlroots' master cherry-picked:

- 08a9f9f1 "xwayland/xwm: fix association/map race"
- 3ced153d "xwayland/xwm: fix X11 events stuck in the queue"

Ubuntu 26.04 ships 0.19.2, which lacks them and 4279ee50 "render/allocator:
add missing wlr_buffer_finish() in destroy impls" (in 0.19.3; without it the
software renderer's buffers are freed without their destroy signal, #62).
It is built static and linked into fluxbox-wayland (`-Dwlroots=bundled`,
the default; `-Dwlroots=system` uses the system's `wlroots-0.19`). When
Ubuntu has the fixes the bundled copy goes again (#64).

The tree is `git archive` of the 0.19.3 tag with the two cherry-picks,
without `.builds/` (wlroots' own CI). Its license: `wlroots/LICENSE` (MIT).
