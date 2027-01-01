#extension GL_OES_EGL_image_external : require

#ifdef GL_FRAGMENT_PRECISION_HIGH
precision highp float;
#else
precision mediump float;
#endif

varying vec2 v_texcoord;
uniform samplerExternalOES texture0;
uniform float alpha;

// the rounded clip (struct wlr_render_rounded_clip): x, y, width, height of
// its box in buffer pixels (gl_FragCoord's, the projection is top-down)
// and the radii top left, top right, bottom right, bottom left (0: none).
// The same in quad.frag and tex_*.frag (GLSL ES 1.00 has no #include) and
// in the pixman and Vulkan renderers.
uniform vec4 round_box;
uniform vec4 round_radius;

float round_coverage() {
	vec2 p = gl_FragCoord.xy;
	vec2 lo = round_box.xy;
	vec2 hi = round_box.xy + round_box.zw;
	float r;
	vec2 c;
	// a corner with radius 0 is square (and no rounded clip has a box)
	if (round_radius.x > 0.0 && p.x < lo.x + round_radius.x && p.y < lo.y + round_radius.x) {
		r = round_radius.x;
		c = lo + vec2(r, r);
	} else if (round_radius.y > 0.0 && p.x > hi.x - round_radius.y && p.y < lo.y + round_radius.y) {
		r = round_radius.y;
		c = vec2(hi.x - r, lo.y + r);
	} else if (round_radius.z > 0.0 && p.x > hi.x - round_radius.z && p.y > hi.y - round_radius.z) {
		r = round_radius.z;
		c = hi - vec2(r, r);
	} else if (round_radius.w > 0.0 && p.x < lo.x + round_radius.w && p.y > hi.y - round_radius.w) {
		r = round_radius.w;
		c = vec2(lo.x + r, hi.y - r);
	} else {
		return 1.0;
	}
	return clamp(0.5 - (length(p - c) - r), 0.0, 1.0);
}

void main() {
	gl_FragColor = texture2D(texture0, v_texcoord) * alpha * round_coverage();
}
