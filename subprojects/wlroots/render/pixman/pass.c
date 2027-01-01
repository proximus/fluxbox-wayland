#include <assert.h>
#include <math.h>
#include <stdlib.h>
#include "render/pixman.h"

static const struct wlr_render_pass_impl render_pass_impl;

static struct wlr_pixman_render_pass *get_render_pass(struct wlr_render_pass *wlr_pass) {
	assert(wlr_pass->impl == &render_pass_impl);
	struct wlr_pixman_render_pass *pass = wl_container_of(wlr_pass, pass, base);
	return pass;
}

static struct wlr_pixman_texture *get_texture(struct wlr_texture *wlr_texture) {
	assert(wlr_texture_is_pixman(wlr_texture));
	struct wlr_pixman_texture *texture = wl_container_of(wlr_texture, texture, wlr_texture);
	return texture;
}

static bool render_pass_submit(struct wlr_render_pass *wlr_pass) {
	struct wlr_pixman_render_pass *pass = get_render_pass(wlr_pass);

	wlr_buffer_end_data_ptr_access(pass->buffer->buffer);
	wlr_buffer_unlock(pass->buffer->buffer);
	free(pass);

	return true;
}

static pixman_op_t get_pixman_blending(enum wlr_render_blend_mode mode) {
	switch (mode) {
	case WLR_RENDER_BLEND_MODE_PREMULTIPLIED:
		return PIXMAN_OP_OVER;
	case WLR_RENDER_BLEND_MODE_NONE:
		return PIXMAN_OP_SRC;
	}
	abort();
}

struct rounded_corner {
	struct wlr_box square; // the corner's square, buffer coordinates
	pixman_image_t *mask; // its coverage (a8), the curve antialiased
};

// the coverage of pixel x,y (buffer coordinates) in a corner whose quarter
// circle has its centre at cx,cy and radius r: 1 inside, 0 outside, the
// part of the pixel inside at the curve (as the GLES2 and Vulkan shaders)
static float corner_coverage(int x, int y, float cx, float cy, float r) {
	float dx = x + 0.5f - cx, dy = y + 0.5f - cy;
	float d = sqrtf(dx * dx + dy * dy) - r;
	return fminf(fmaxf(0.5f - d, 0.0f), 1.0f);
}

// The round corners of a rounded clip: the square of each (radius > 0)
// and a mask with its coverage times alpha. Returns how many.
static int rounded_corners(const struct wlr_render_rounded_clip *clip, float alpha,
		struct rounded_corner corners[static 4]) {
	const struct wlr_box *b = &clip->box;
	struct {
		float r;
		bool right, bottom;
	} spec[] = {
		{ clip->top_left, false, false },
		{ clip->top_right, true, false },
		{ clip->bottom_right, true, true },
		{ clip->bottom_left, false, true },
	};
	int n = 0;
	for (size_t i = 0; i < sizeof(spec) / sizeof(spec[0]); i++) {
		float r = fminf(spec[i].r, fminf(b->width / 2.0f, b->height / 2.0f));
		int side = (int)ceilf(r);
		if (r <= 0 || side <= 0) {
			continue;
		}
		struct wlr_box sq = {
			.x = spec[i].right ? b->x + b->width - side : b->x,
			.y = spec[i].bottom ? b->y + b->height - side : b->y,
			.width = side,
			.height = side,
		};
		float cx = spec[i].right ? b->x + b->width - r : b->x + r;
		float cy = spec[i].bottom ? b->y + b->height - r : b->y + r;
		pixman_image_t *mask = pixman_image_create_bits(PIXMAN_a8, side, side, NULL, 0);
		if (mask == NULL) {
			continue;
		}
		uint8_t *data = (uint8_t *)pixman_image_get_data(mask);
		int stride = pixman_image_get_stride(mask);
		for (int y = 0; y < side; y++) {
			for (int x = 0; x < side; x++) {
				// as the shaders: a pixel whose centre is not within r of
				// the corner on both axes is whole
				float px = sq.x + x + 0.5f, py = sq.y + y + 0.5f;
				bool in_x = spec[i].right ? px > b->x + b->width - r : px < b->x + r;
				bool in_y = spec[i].bottom ? py > b->y + b->height - r : py < b->y + r;
				float c = in_x && in_y ? corner_coverage(sq.x + x, sq.y + y, cx, cy, r) : 1.0f;
				data[y * stride + x] = (uint8_t)lroundf(c * alpha * 255.0f);
			}
		}
		corners[n++] = (struct rounded_corner){ .square = sq, .mask = mask };
	}
	return n;
}

// Composites src onto the buffer in dest_x,dest_y,w,h (src_x,src_y its
// origin in src), clipped to `clip` (NULL: none), with `mask` (NULL: none)
// for the rest; with a rounded clip the corners through their coverage
// masks (the alpha in them), the rest as before.
static void composite_rounded(pixman_op_t op, pixman_image_t *src, pixman_image_t *mask,
		pixman_image_t *dst, const pixman_region32_t *clip,
		const struct wlr_render_rounded_clip *rounded, float alpha,
		int src_x, int src_y, int dest_x, int dest_y, int w, int h) {
	struct rounded_corner corners[4];
	int n = wlr_render_rounded_clip_is_set(rounded) ?
		rounded_corners(rounded, alpha, corners) : 0;
	if (n == 0) {
		pixman_image_set_clip_region32(dst, clip);
		pixman_image_composite32(op, src, mask, dst, src_x, src_y, 0, 0,
			dest_x, dest_y, w, h);
		pixman_image_set_clip_region32(dst, NULL);
		return;
	}

	pixman_region32_t region, rest;
	pixman_region32_init_rect(&region, dest_x, dest_y, w, h);
	if (clip != NULL) {
		pixman_region32_intersect(&region, &region, clip);
	}
	pixman_region32_init(&rest);
	pixman_region32_copy(&rest, &region);
	for (int i = 0; i < n; i++) {
		pixman_region32_t sq;
		pixman_region32_init_rect(&sq, corners[i].square.x, corners[i].square.y,
			corners[i].square.width, corners[i].square.height);
		pixman_region32_subtract(&rest, &rest, &sq);
		pixman_region32_fini(&sq);
	}
	pixman_image_set_clip_region32(dst, &rest);
	pixman_image_composite32(op, src, mask, dst, src_x, src_y, 0, 0,
		dest_x, dest_y, w, h);

	for (int i = 0; i < n; i++) {
		pixman_region32_t part;
		pixman_region32_init(&part);
		pixman_region32_intersect_rect(&part, &region, corners[i].square.x,
			corners[i].square.y, corners[i].square.width, corners[i].square.height);
		if (!pixman_region32_empty(&part)) {
			// a partly covered pixel blends with what is under it, also
			// for a source that is copied elsewhere (opaque)
			pixman_op_t corner_op = op == PIXMAN_OP_SRC ? PIXMAN_OP_OVER : op;
			pixman_image_set_clip_region32(dst, &part);
			pixman_image_composite32(corner_op, src, corners[i].mask, dst, src_x, src_y,
				dest_x - corners[i].square.x, dest_y - corners[i].square.y,
				dest_x, dest_y, w, h);
		}
		pixman_region32_fini(&part);
		pixman_image_unref(corners[i].mask);
	}
	pixman_image_set_clip_region32(dst, NULL);
	pixman_region32_fini(&rest);
	pixman_region32_fini(&region);
}

static void render_pass_add_texture(struct wlr_render_pass *wlr_pass,
		const struct wlr_render_texture_options *options) {
	struct wlr_pixman_render_pass *pass = get_render_pass(wlr_pass);
	struct wlr_pixman_texture *texture = get_texture(options->texture);
	struct wlr_pixman_buffer *buffer = pass->buffer;

	if (texture->buffer != NULL && !begin_pixman_data_ptr_access(texture->buffer,
			&texture->image, WLR_BUFFER_DATA_PTR_ACCESS_READ)) {
		return;
	}

	pixman_op_t op = get_pixman_blending(options->blend_mode);

	struct wlr_fbox src_fbox;
	wlr_render_texture_options_get_src_box(options, &src_fbox);
	struct wlr_box src_box = {
		.x = roundf(src_fbox.x),
		.y = roundf(src_fbox.y),
		.width = roundf(src_fbox.width),
		.height = roundf(src_fbox.height),
	};

	struct wlr_box dst_box;
	wlr_render_texture_options_get_dst_box(options, &dst_box);

	pixman_image_t *mask = NULL;
	float alpha = wlr_render_texture_options_get_alpha(options);
	if (alpha != 1) {
		mask = pixman_image_create_solid_fill(&(struct pixman_color){
			.alpha = 0xFFFF * alpha,
		});
	}

	// Rotate the source size into destination coordinates
	struct wlr_box src_box_transformed;
	wlr_box_transform(&src_box_transformed, &src_box, options->transform,
		buffer->buffer->width, buffer->buffer->height);

	if (options->transform != WL_OUTPUT_TRANSFORM_NORMAL ||
			src_box_transformed.width != dst_box.width ||
			src_box_transformed.height != dst_box.height) {
		// Cosinus/sinus values are exact integers for enum wl_output_transform entries
		int tr_cos = 1, tr_sin = 0, tr_x = 0, tr_y = 0;
		switch (options->transform) {
		case WL_OUTPUT_TRANSFORM_NORMAL:
		case WL_OUTPUT_TRANSFORM_FLIPPED:
			break;
		case WL_OUTPUT_TRANSFORM_90:
		case WL_OUTPUT_TRANSFORM_FLIPPED_90:
			tr_cos = 0;
			tr_sin = 1;
			tr_y = src_box.width;
			break;
		case WL_OUTPUT_TRANSFORM_180:
		case WL_OUTPUT_TRANSFORM_FLIPPED_180:
			tr_cos = -1;
			tr_sin = 0;
			tr_x = src_box.width;
			tr_y = src_box.height;
			break;
		case WL_OUTPUT_TRANSFORM_270:
		case WL_OUTPUT_TRANSFORM_FLIPPED_270:
			tr_cos = 0;
			tr_sin = -1;
			tr_x = src_box.height;
			break;
		}

		// Pixman transforms are generally the opposite of what you expect because they
		// apply to the coordinate system rather than the image.  The comments here
		// refer to what happens to the image, so all the code between
		// pixman_transform_init_identity() and pixman_image_set_transform() is probably
		// best read backwards.  Also this means translations are in the opposite
		// direction, imagine them as moving the origin around rather than moving the
		// image.
		//
		// Beware that this doesn't work quite the same as wp_viewporter: We apply crop
		// before transform and scale, whereas it defines crop in post-transform-scale
		// coordinates.  But this only applies to internal wlroots code - the viewporter
		// extension code makes sure that to clients everything works as it should.

		struct pixman_transform transform;
		pixman_transform_init_identity(&transform);

		// Apply scaling to get to the dst_box size.  Because the scaling is applied last
		// it depends on the whether the rotation swapped width and height, which is why
		// we use src_box_transformed instead of src_box.
		pixman_transform_scale(&transform, NULL,
			pixman_double_to_fixed(src_box_transformed.width / (double)dst_box.width),
			pixman_double_to_fixed(src_box_transformed.height / (double)dst_box.height));

		// pixman rotates about the origin which again leaves everything outside of the
		// viewport.  Translate the result so that its new top-left corner is back at the
		// origin.
		pixman_transform_translate(&transform, NULL,
			-pixman_int_to_fixed(tr_x), -pixman_int_to_fixed(tr_y));

		// Apply the rotation
		pixman_transform_rotate(&transform, NULL,
			pixman_int_to_fixed(tr_cos), pixman_int_to_fixed(tr_sin));

		// Apply flip before rotation
		if (options->transform >= WL_OUTPUT_TRANSFORM_FLIPPED) {
			// The flip leaves everything left of the Y axis which is outside the
			// viewport. So translate everything back into the viewport.
			pixman_transform_translate(&transform, NULL,
				-pixman_int_to_fixed(src_box.width), pixman_int_to_fixed(0));
			// Flip by applying a scale of -1 to the X axis
			pixman_transform_scale(&transform, NULL,
				pixman_int_to_fixed(-1), pixman_int_to_fixed(1));
		}

		// Apply the translation for source crop so the origin is now at the top-left of
		// the region we're actually using.  Do this last so all the other transforms
		// apply on top of this.
		pixman_transform_translate(&transform, NULL,
			pixman_int_to_fixed(src_box.x), pixman_int_to_fixed(src_box.y));

		pixman_image_set_transform(texture->image, &transform);

		switch (options->filter_mode) {
		case WLR_SCALE_FILTER_BILINEAR:
			pixman_image_set_repeat(texture->image, PIXMAN_REPEAT_PAD);
			pixman_image_set_filter(texture->image, PIXMAN_FILTER_BILINEAR, NULL, 0);
			break;
		case WLR_SCALE_FILTER_NEAREST:
			pixman_image_set_filter(texture->image, PIXMAN_FILTER_NEAREST, NULL, 0);
			break;
		}

		// Now composite the result onto the pass buffer.  We specify a source origin of 0,0
		// because the x,y part of source crop is already done using the transform. The
		// width,height part of source crop is done here by the width and height we pass:
		// because of the scaling, cropping at the end by dst_box.{width,height} is
		// equivalent to if we cropped at the start by src_box.{width,height}.
		composite_rounded(op, texture->image, mask, buffer->image, options->clip,
			&options->rounded_clip, alpha,
			0, 0, // source x,y
			dst_box.x, dst_box.y, // dest x,y
			dst_box.width, dst_box.height // composite width,height
		);

		pixman_image_set_transform(texture->image, NULL);
	} else {
		// No transforms or crop needed, just a straight blit from the source
		pixman_image_set_transform(texture->image, NULL);
		composite_rounded(op, texture->image, mask, buffer->image, options->clip,
			&options->rounded_clip, alpha, src_box.x, src_box.y, dst_box.x, dst_box.y,
			src_box.width, src_box.height);
	}

	if (texture->buffer != NULL) {
		wlr_buffer_end_data_ptr_access(texture->buffer);
	}

	if (mask != NULL) {
		pixman_image_unref(mask);
	}
}

static void render_pass_add_rect(struct wlr_render_pass *wlr_pass,
		const struct wlr_render_rect_options *options) {
	struct wlr_pixman_render_pass *pass = get_render_pass(wlr_pass);
	struct wlr_pixman_buffer *buffer = pass->buffer;
	struct wlr_box box;
	wlr_render_rect_options_get_box(options, pass->buffer->buffer, &box);

	pixman_op_t op = get_pixman_blending(options->color.a == 1 ?
		WLR_RENDER_BLEND_MODE_NONE : options->blend_mode);

	struct pixman_color color = {
		.red = options->color.r * 0xFFFF,
		.green = options->color.g * 0xFFFF,
		.blue = options->color.b * 0xFFFF,
		.alpha = options->color.a * 0xFFFF,
	};

	pixman_image_t *fill = pixman_image_create_solid_fill(&color);

	composite_rounded(op, fill, NULL, buffer->image, options->clip,
		&options->rounded_clip, 1.0f, 0, 0, box.x, box.y, box.width, box.height);

	pixman_image_unref(fill);
}

static const struct wlr_render_pass_impl render_pass_impl = {
	.submit = render_pass_submit,
	.add_texture = render_pass_add_texture,
	.add_rect = render_pass_add_rect,
};

struct wlr_pixman_render_pass *begin_pixman_render_pass(
		struct wlr_pixman_buffer *buffer) {
	struct wlr_pixman_render_pass *pass = calloc(1, sizeof(*pass));
	if (pass == NULL) {
		return NULL;
	}

	wlr_render_pass_init(&pass->base, &render_pass_impl);

	if (!begin_pixman_data_ptr_access(buffer->buffer, &buffer->image,
			WLR_BUFFER_DATA_PTR_ACCESS_READ | WLR_BUFFER_DATA_PTR_ACCESS_WRITE)) {
		free(pass);
		return NULL;
	}

	wlr_buffer_lock(buffer->buffer);
	pass->buffer = buffer;

	return pass;
}
