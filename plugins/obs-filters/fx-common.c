#include "fx-common.h"

#include <math.h>
#include <graphics/srgb.h>

enum gs_color_space fx_get_source_space(obs_source_t *filter)
{
	const enum gs_color_space preferred_spaces[] = {
		GS_CS_SRGB,
		GS_CS_SRGB_16F,
		GS_CS_709_EXTENDED,
	};

	obs_source_t *target = obs_filter_get_target(filter);
	if (!target)
		return GS_CS_SRGB;

	return obs_source_get_color_space(target, OBS_COUNTOF(preferred_spaces), preferred_spaces);
}

enum gs_color_space fx_get_color_space(obs_source_t *filter)
{
	return fx_get_source_space(filter);
}

static gs_texrender_t *ensure_texrender(gs_texrender_t **texrender, enum gs_color_space space)
{
	const enum gs_color_format format = gs_get_format_from_space(space);

	if (*texrender && gs_texrender_get_format(*texrender) != format) {
		gs_texrender_destroy(*texrender);
		*texrender = NULL;
	}

	if (!*texrender)
		*texrender = gs_texrender_create(format, GS_ZS_NONE);

	gs_texrender_reset(*texrender);
	return *texrender;
}

gs_texture_t *fx_render_target(obs_source_t *filter, gs_texrender_t **texrender, uint32_t cx, uint32_t cy,
			       uint32_t pad_x, uint32_t pad_y, enum gs_color_space space)
{
	obs_source_t *target = obs_filter_get_target(filter);
	obs_source_t *parent = obs_filter_get_parent(filter);
	if (!target || !parent || !cx || !cy)
		return NULL;

	gs_texrender_t *tr = ensure_texrender(texrender, space);
	gs_texture_t *result = NULL;

	gs_blend_state_push();
	gs_blend_function(GS_BLEND_ONE, GS_BLEND_ZERO);

	const uint32_t width = cx + 2 * pad_x;
	const uint32_t height = cy + 2 * pad_y;

	if (gs_texrender_begin_with_color_space(tr, width, height, space)) {
		const uint32_t parent_flags = obs_source_get_output_flags(target);
		const bool custom_draw = (parent_flags & OBS_SOURCE_CUSTOM_DRAW) != 0;
		const bool async = (parent_flags & OBS_SOURCE_ASYNC) != 0;
		struct vec4 clear_color;

		vec4_zero(&clear_color);
		gs_clear(GS_CLEAR_COLOR, &clear_color, 0.0f, 0);
		gs_ortho(-(float)pad_x, (float)(cx + pad_x), -(float)pad_y, (float)(cy + pad_y), -100.0f, 100.0f);

		if (target == parent && !custom_draw && !async)
			obs_source_default_render(target);
		else
			obs_source_video_render(target);

		gs_texrender_end(tr);
		result = gs_texrender_get_texture(tr);
	}

	gs_blend_state_pop();
	return result;
}

void fx_set_texture(gs_eparam_t *param, gs_texture_t *texture)
{
	gs_effect_set_texture_srgb(param, texture);
}

gs_texture_t *fx_render_pass(gs_texrender_t **texrender, gs_effect_t *effect, const char *technique,
			     gs_texture_t *input, uint32_t cx, uint32_t cy, enum gs_color_space space)
{
	if (!input || !cx || !cy)
		return NULL;

	gs_texrender_t *tr = ensure_texrender(texrender, space);
	gs_texture_t *result = NULL;

	gs_blend_state_push();
	gs_blend_function(GS_BLEND_ONE, GS_BLEND_ZERO);

	if (gs_texrender_begin_with_color_space(tr, cx, cy, space)) {
		struct vec4 clear_color;
		vec4_zero(&clear_color);
		gs_clear(GS_CLEAR_COLOR, &clear_color, 0.0f, 0);
		gs_ortho(0.0f, (float)cx, 0.0f, (float)cy, -100.0f, 100.0f);

		const bool previous = gs_framebuffer_srgb_enabled();
		gs_enable_framebuffer_srgb(true);

		fx_set_texture(gs_effect_get_param_by_name(effect, "image"), input);
		while (gs_effect_loop(effect, technique))
			gs_draw_sprite(input, 0, cx, cy);

		gs_enable_framebuffer_srgb(previous);

		gs_texrender_end(tr);
		result = gs_texrender_get_texture(tr);
	}

	gs_blend_state_pop();
	return result;
}

void fx_draw_output(gs_effect_t *effect, const char *technique, gs_texture_t *texture, uint32_t cx, uint32_t cy)
{
	if (!texture)
		return;

	gs_eparam_t *multiplier = gs_effect_get_param_by_name(effect, "multiplier");
	if (multiplier)
		gs_effect_set_float(multiplier, fx_output_multiplier());

	const bool previous = gs_framebuffer_srgb_enabled();
	gs_enable_framebuffer_srgb(true);

	gs_blend_state_push();
	gs_blend_function(GS_BLEND_ONE, GS_BLEND_INVSRCALPHA);

	fx_set_texture(gs_effect_get_param_by_name(effect, "image"), texture);
	while (gs_effect_loop(effect, technique))
		gs_draw_sprite(texture, 0, cx, cy);

	gs_blend_state_pop();
	gs_enable_framebuffer_srgb(previous);
}

float fx_output_multiplier(void)
{
	if (gs_get_color_space() == GS_CS_709_SCRGB)
		return obs_get_video_sdr_white_level() / 80.0f;
	return 1.0f;
}

void fx_color_to_linear_premultiplied(struct vec4 *dst, uint32_t abgr, float opacity)
{
	vec4_from_rgba_srgb(dst, abgr);
	const float alpha = dst->w * opacity;
	dst->x *= alpha;
	dst->y *= alpha;
	dst->z *= alpha;
	dst->w = alpha;
}

bool fx_blur_init(struct fx_blur_state *blur)
{
	char *path = obs_module_file("fx_blur.effect");

	obs_enter_graphics();
	blur->effect = gs_effect_create_from_file(path, NULL);
	if (blur->effect) {
		blur->param_image = gs_effect_get_param_by_name(blur->effect, "image");
		blur->param_texel_step = gs_effect_get_param_by_name(blur->effect, "texel_step");
		blur->param_taps = gs_effect_get_param_by_name(blur->effect, "taps");
		blur->param_sigma = gs_effect_get_param_by_name(blur->effect, "sigma");
	}
	obs_leave_graphics();

	bfree(path);
	return blur->effect != NULL;
}

void fx_blur_free(struct fx_blur_state *blur)
{
	obs_enter_graphics();
	gs_effect_destroy(blur->effect);
	for (size_t i = 0; i < OBS_COUNTOF(blur->down); i++)
		gs_texrender_destroy(blur->down[i]);
	gs_texrender_destroy(blur->ping);
	gs_texrender_destroy(blur->pong);
	obs_leave_graphics();

	memset(blur, 0, sizeof(*blur));
}

gs_texture_t *fx_blur_apply(struct fx_blur_state *blur, gs_texture_t *input, uint32_t cx, uint32_t cy, float radius,
			    enum gs_color_space space)
{
	if (!input || !blur->effect || radius < 0.5f)
		return input;

	/* Halve the resolution (up to 3 times) while the radius is too large
	 * for the kernel: a gaussian blur hides the precision loss and this
	 * keeps big blurs cheap. */
	gs_effect_t *copy = obs_get_base_effect(OBS_EFFECT_DEFAULT);
	gs_texture_t *tex = input;
	size_t level = 0;

	while (radius > (float)FX_MAX_TAPS * 0.75f && level < OBS_COUNTOF(blur->down) && cx >= 8 && cy >= 8) {
		cx = (cx + 1) / 2;
		cy = (cy + 1) / 2;
		radius *= 0.5f;
		tex = fx_render_pass(&blur->down[level++], copy, "Draw", tex, cx, cy, space);
		if (!tex)
			return input;
	}

	int taps = (int)ceilf(radius);
	if (taps > FX_MAX_TAPS)
		taps = FX_MAX_TAPS;
	const float sigma = fmaxf(radius / 3.0f, 0.5f);

	struct vec2 step;

	vec2_set(&step, 1.0f / (float)cx, 0.0f);
	gs_effect_set_vec2(blur->param_texel_step, &step);
	gs_effect_set_int(blur->param_taps, taps);
	gs_effect_set_float(blur->param_sigma, sigma);
	tex = fx_render_pass(&blur->ping, blur->effect, "Draw", tex, cx, cy, space);
	if (!tex)
		return input;

	vec2_set(&step, 0.0f, 1.0f / (float)cy);
	gs_effect_set_vec2(blur->param_texel_step, &step);
	gs_effect_set_int(blur->param_taps, taps);
	gs_effect_set_float(blur->param_sigma, sigma);
	tex = fx_render_pass(&blur->pong, blur->effect, "Draw", tex, cx, cy, space);

	return tex ? tex : input;
}
