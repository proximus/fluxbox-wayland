# GPU support

fluxbox-wayland has no vendor specific code. It uses the standard Linux
graphics interfaces through wlroots, so it works with any GPU whose driver
supports kernel modesetting (DRM/KMS):

| GPU | Driver | Notes |
|-----|--------|-------|
| AMD | amdgpu, radeon (Mesa) | works out of the box |
| Intel | i915, xe (Mesa) | works out of the box |
| NVIDIA | proprietary (≥ 495, GBM) | needs `nvidia-drm.modeset=1` (the default since 560) |
| NVIDIA | nouveau (Mesa) | works out of the box |
| Virtual machines | virtio-gpu, vmwgfx, QXL, ... | software rendering if the VM has no 3D acceleration; with virtio-gpu (UTM, QEMU) `startfluxbox-wayland` uses a software cursor |
| No GPU / unsupported | simpledrm, efifb | software rendering |

Rendering:

* By default wlroots uses OpenGL ES 2. `WLR_RENDERER=vulkan` selects the
  Vulkan renderer, `WLR_RENDERER=pixman` forces software rendering.
* If hardware rendering cannot be started (missing or broken GPU driver, VM
  without 3D) and `WLR_RENDERER` is not set, fluxbox-wayland falls back to
  software rendering and logs a warning instead of failing to start. When
  `WLR_RENDERER` is set explicitly and does not work, it exits with an error.
* Window decorations, menus and the toolbar are drawn with cairo on the CPU,
  so they look the same on every GPU.

Driver specific tips:

* **NVIDIA proprietary:** `startfluxbox-wayland` sets `GBM_BACKEND=nvidia-drm`
  and `__GLX_VENDOR_LIBRARY_NAME=nvidia` when the driver is loaded (only if
  you have not set them yourself). Hardware cursors are used: a software
  cursor would cost a full redraw of every frame of fullscreen games. Check that
  `cat /sys/module/nvidia_drm/parameters/modeset` prints `Y`.
* **Several GPUs (laptops with hybrid graphics):** `WLR_DRM_DEVICES=/dev/dri/card1`
  selects the GPU that drives the displays (separate several with `:`).
* **Flickering, invisible or upside down cursor:** try `WLR_NO_HARDWARE_CURSORS=1`
  (set automatically for virtio-gpu).
* **Permissions:** your user needs access to the GPU, normally granted by
  logind (start from a display manager or a TTY login) or the `video` and
  `render` groups.

Put such variables in `~/.fluxbox/startup-wayland.env`, which
`startfluxbox-wayland` reads before starting the compositor.
