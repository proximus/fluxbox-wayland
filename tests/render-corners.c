// render-corners.c - the rounded clip of wlroots' render pass (carried in
// the bundled wlroots, see subprojects/README.md), drawn by the renderer
// WLR_RENDERER picks (pixman, gles2, vulkan): round corners of rectangles
// and textures, opaque ones too, with alpha, per corner, a box larger than
// what is drawn. Each picture is read back and checked pixel by pixel.
//
//   render-corners          exit 0: all right, 1: a check failed, 77: the
//                           renderer has no rounded clip (skip)
// Part of fluxbox-wayland. MIT license, see COPYING.
#define _POSIX_C_SOURCE 200809L
#include <drm_fourcc.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wayland-server-core.h>
#include <wlr/backend.h>
#include <wlr/backend/headless.h>
#include <wlr/render/allocator.h>
#include <wlr/render/gles2.h>
#include <wlr/render/pass.h>
#include <wlr/render/pixman.h>
#include <wlr/render/vulkan.h>
#include <wlr/render/wlr_renderer.h>
#include <wlr/render/wlr_texture.h>
#include <wlr/types/wlr_output.h>
#include <wlr/util/log.h>

#define S 64
static struct wlr_output *output;
static struct wlr_renderer *renderer;
static uint32_t px[S * S];
static int failed;

typedef void (*draw_fn)(struct wlr_render_pass *pass);

// draws into a fresh picture of the output (black first), reads it back
static int draw(draw_fn fn) {
	struct wlr_output_state st;
	wlr_output_state_init(&st);
	wlr_output_state_set_enabled(&st, true);
	struct wlr_render_pass *pass = wlr_output_begin_render_pass(output, &st, NULL);
	if (!pass) {
		wlr_output_state_finish(&st);
		return 0;
	}
	wlr_render_pass_add_rect(pass, &(struct wlr_render_rect_options){
		.box = { 0, 0, S, S }, .color = { 0, 0, 0, 1 }, .blend_mode = WLR_RENDER_BLEND_MODE_NONE });
	fn(pass);
	if (!wlr_render_pass_submit(pass)) {
		wlr_output_state_finish(&st);
		return 0;
	}
	struct wlr_texture *tex = wlr_texture_from_buffer(renderer, st.buffer);
	bool ok = tex && wlr_texture_read_pixels(tex, &(struct wlr_texture_read_pixels_options){
		.data = px, .format = DRM_FORMAT_ARGB8888, .stride = S * 4 });
	if (tex)
		wlr_texture_destroy(tex);
	wlr_output_state_finish(&st);
	return ok;
}

// the green channel of a pixel (the pictures are grey: 0 black, 255 white)
static int g(int x, int y) { return (px[y * S + x] >> 8) & 0xff; }

static void check(const char *what, int ok) {
	printf("%s %s\n", ok ? "ok  " : "FAIL", what);
	if (!ok)
		failed = 1;
}

static const float white[4] = { 1, 1, 1, 1 };

static void rect_all(struct wlr_render_pass *pass) {
	wlr_render_pass_add_rect(pass, &(struct wlr_render_rect_options){
		.box = { 0, 0, S, S }, .color = { white[0], white[1], white[2], white[3] },
		.rounded_clip = { .box = { 0, 0, S, S }, .top_left = 12, .top_right = 12, .bottom_right = 12, .bottom_left = 12 },
	});
}

static void rect_top_left(struct wlr_render_pass *pass) {
	wlr_render_pass_add_rect(pass, &(struct wlr_render_rect_options){
		.box = { 0, 0, S, S }, .color = { 1, 1, 1, 1 },
		.rounded_clip = { .box = { 0, 0, S, S }, .top_left = 12 },
	});
}

static struct wlr_texture *opaque_white, *half_white;

static void texture_opaque(struct wlr_render_pass *pass) {
	// blend mode none: copied where it is whole, blended at the curve
	wlr_render_pass_add_texture(pass, &(struct wlr_render_texture_options){
		.texture = opaque_white, .dst_box = { 0, 0, S, S }, .blend_mode = WLR_RENDER_BLEND_MODE_NONE,
		.rounded_clip = { .box = { 0, 0, S, S }, .top_left = 12, .top_right = 12, .bottom_right = 12, .bottom_left = 12 },
	});
}

static void texture_alpha(struct wlr_render_pass *pass) {
	float alpha = 0.5f;
	wlr_render_pass_add_texture(pass, &(struct wlr_render_texture_options){
		.texture = opaque_white, .dst_box = { 0, 0, S, S }, .alpha = &alpha,
		.rounded_clip = { .box = { 0, 0, S, S }, .top_left = 12, .top_right = 12, .bottom_right = 12, .bottom_left = 12 },
	});
}

static void texture_inside_box(struct wlr_render_pass *pass) {
	// the picture 8 in from the round box's sides: its corners inside the curve
	wlr_render_pass_add_texture(pass, &(struct wlr_render_texture_options){
		.texture = opaque_white, .dst_box = { 8, 8, S - 16, S - 16 },
		.rounded_clip = { .box = { 0, 0, S, S }, .top_left = 12, .top_right = 12, .bottom_right = 12, .bottom_left = 12 },
	});
}

static void texture_translucent(struct wlr_render_pass *pass) {
	wlr_render_pass_add_texture(pass, &(struct wlr_render_texture_options){
		.texture = half_white, .dst_box = { 0, 0, S, S },
		.rounded_clip = { .box = { 0, 0, S, S }, .bottom_right = 12 },
	});
}

// without a rounded clip, through the shaders (not a clear)
static void texture_plain(struct wlr_render_pass *pass) {
	wlr_render_pass_add_texture(pass, &(struct wlr_render_texture_options){
		.texture = opaque_white, .dst_box = { 0, 0, S, S } });
}

static void rect_blended(struct wlr_render_pass *pass) {
	wlr_render_pass_add_rect(pass, &(struct wlr_render_rect_options){
		.box = { 0, 0, S, S }, .color = { 0.5f, 0.5f, 0.5f, 0.5f } });
}

static void none(struct wlr_render_pass *pass) {
	wlr_render_pass_add_rect(pass, &(struct wlr_render_rect_options){
		.box = { 0, 0, S, S }, .color = { 1, 1, 1, 1 } });
}

int main(void) {
	wlr_log_init(WLR_ERROR, NULL);
	struct wl_display *display = wl_display_create();
	struct wl_event_loop *loop = wl_display_get_event_loop(display);
	struct wlr_backend *backend = wlr_headless_backend_create(loop);
	renderer = backend ? wlr_renderer_autocreate(backend) : NULL;
	struct wlr_allocator *alloc = renderer ? wlr_allocator_autocreate(backend, renderer) : NULL;
	if (!alloc || !wlr_backend_start(backend)) {
		fprintf(stderr, "render-corners: no renderer\n");
		return 1;
	}
	const char *name = wlr_renderer_is_pixman(renderer) ? "pixman"
		: wlr_renderer_is_gles2(renderer) ? "gles2" : wlr_renderer_is_vk(renderer) ? "vulkan" : "?";
	printf("renderer %s\n", name);
	if (!renderer->features.rounded_clip) {
		printf("skip: the %s renderer has no rounded clip\n", name);
		return 77;
	}
	output = wlr_headless_add_output(backend, S, S);
	wlr_output_init_render(output, alloc, renderer);

	uint32_t w[S * S], h[S * S];
	for (int i = 0; i < S * S; i++) {
		w[i] = 0xffffffff;
		h[i] = 0x80808080; // half white, premultiplied
	}
	opaque_white = wlr_texture_from_pixels(renderer, DRM_FORMAT_XRGB8888, S * 4, S, S, w);
	half_white = wlr_texture_from_pixels(renderer, DRM_FORMAT_ARGB8888, S * 4, S, S, h);

	if (!draw(none)) {
		fprintf(stderr, "render-corners: cannot draw or read back\n");
		return 1;
	}
	check("no rounded clip, a rect: the corner pixel drawn", g(0, 0) == 255 && g(S - 1, S - 1) == 255);
	draw(texture_plain);
	check("no rounded clip, a texture: the corners drawn", g(0, 0) == 255 && g(S - 1, S - 1) == 255);
	draw(rect_blended);
	check("no rounded clip, a blended rect: the corners drawn", g(0, 0) > 100 && g(S - 1, S - 1) > 100);

	draw(rect_all);
	check("rect, radius 12: the corner pixels not drawn", g(0, 0) == 0 && g(S - 1, 0) == 0 && g(0, S - 1) == 0 &&
	      g(S - 1, S - 1) == 0);
	check("inside the curve drawn", g(12, 12) == 255 && g(5, 5) == 255);
	check("along the sides drawn (not cut)", g(S / 2, 0) == 255 && g(0, S / 2) == 255);
	// pixel 3,3: 12.02 from the centre 12,12, a little under half covered
	check("at the curve part covered (antialiased)", g(3, 3) > 20 && g(3, 3) < 235);

	draw(rect_top_left);
	check("only the top left corner round", g(0, 0) == 0 && g(S - 1, 0) == 255 && g(S - 1, S - 1) == 255 &&
	      g(0, S - 1) == 255);

	draw(texture_opaque);
	check("an opaque texture copied: its corners blend with what is under them", g(0, 0) == 0 && g(3, 3) > 20 &&
	      g(3, 3) < 235 && g(S / 2, S / 2) == 255);

	draw(texture_alpha);
	check("a texture with alpha 0.5: its corners not drawn, the rest half", g(0, 0) == 0 &&
	      abs(g(S / 2, S / 2) - 128) < 70 && g(S / 2, S / 2) > 0);

	draw(texture_inside_box);
	check("a texture inside the round box: its own corners inside the curve, drawn",
	      g(8, 8) == 255 && g(S - 9, S - 9) == 255 && g(4, 4) == 0);

	draw(texture_translucent);
	check("a translucent texture: its bottom right corner not drawn, the others are",
	      g(S - 1, S - 1) == 0 && g(0, 0) > 0 && g(S - 1, 0) > 0);

	printf("%s\n", failed ? "FAILED" : "all rounded clip checks passed");
	wlr_texture_destroy(opaque_white);
	wlr_texture_destroy(half_white);
	wlr_output_destroy(output);
	wlr_allocator_destroy(alloc);
	wlr_renderer_destroy(renderer);
	wlr_backend_destroy(backend);
	wl_display_destroy(display);
	return failed;
}
