# Bundled libraries

## wlroots

`wlroots/` is wlroots 0.20.3 (https://gitlab.freedesktop.org/wlroots/wlroots,
tag 0.20.3) with a fix from wlroots' master cherry-picked:

- 3ced153d "xwayland/xwm: fix X11 events stuck in the queue"

and a change of our own, for round window corners (#11), to be offered to
wlroots:

- "render: add a rounded clip to textures and rects": struct
  wlr_render_rounded_clip in the render pass, round corners cut
  (antialiased) by all three renderers (pixman, GLES2, Vulkan);
  wlr_renderer.features.rounded_clip. tests/render-corners checks each.
- "scene: add a rounded clip to scene trees":
  wlr_scene_tree_set_rounded_clip(), a window's surfaces clipped to a box
  with round corners (drawing, visibility, the opaque region, input,
  direct scanout).

A build with `-Dwlroots=system` has no rounded clip: windows keep the
corners of their decorations only.

0.20 has the color management and HDR work 0.3 builds on (#65). Ubuntu
26.04 ships wlroots 0.19. It is built static and linked into
fluxbox-wayland (`-Dwlroots=bundled`, the default; `-Dwlroots=system` uses
the system's `wlroots-0.20`). When a distribution has 0.20 with the fix the
bundled copy goes again (#64).

The tree is `git archive` of the 0.20.3 tag with the cherry-pick and our
change, without `.builds/` (wlroots' own CI). Its license: `wlroots/LICENSE` (MIT).
