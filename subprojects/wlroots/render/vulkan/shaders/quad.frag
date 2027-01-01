#version 450

layout(location = 0) out vec4 out_color;
// struct wlr_vk_frag_quad_pcr_data
layout(push_constant) uniform UBO {
	layout(offset = 80) vec4 color;
	vec4 round_box;
	vec4 round_radius;
} data;

// the rounded clip (struct wlr_vk_rounded_clip_pcr_data): the coverage of
// this pixel, 1 outside the round corners. The same in quad.frag and
// texture.frag, and in the pixman and GLES2 renderers.
float round_coverage(vec4 box, vec4 radius) {
	vec2 p = gl_FragCoord.xy;
	vec2 lo = box.xy;
	vec2 hi = box.xy + box.zw;
	float r;
	vec2 c;
	// a corner with radius 0 is square (and no rounded clip has a box)
	if (radius.x > 0.0 && p.x < lo.x + radius.x && p.y < lo.y + radius.x) {
		r = radius.x;
		c = lo + vec2(r);
	} else if (radius.y > 0.0 && p.x > hi.x - radius.y && p.y < lo.y + radius.y) {
		r = radius.y;
		c = vec2(hi.x - r, lo.y + r);
	} else if (radius.z > 0.0 && p.x > hi.x - radius.z && p.y > hi.y - radius.z) {
		r = radius.z;
		c = hi - vec2(r);
	} else if (radius.w > 0.0 && p.x < lo.x + radius.w && p.y > hi.y - radius.w) {
		r = radius.w;
		c = vec2(lo.x + r, hi.y - r);
	} else {
		return 1.0;
	}
	return clamp(0.5 - (length(p - c) - r), 0.0, 1.0);
}

void main() {
	out_color = data.color * round_coverage(data.round_box, data.round_radius);
}
