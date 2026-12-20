#include "fx-common.h"

/* Gaussian blur of the whole source. Typical uses: blurred background behind
 * a camera, privacy blur on a window capture, "frosted glass" panels. */

#define SETTING_RADIUS "radius"

struct fx_blur_filter {
	obs_source_t *context;
	struct fx_blur_state blur;
	gs_texrender_t *source;
	float radius;
};

static const char *fx_blur_get_name(void *unused)
{
	UNUSED_PARAMETER(unused);
	return obs_module_text("FxBlurFilter");
}

static void fx_blur_update(void *data, obs_data_t *settings)
{
	struct fx_blur_filter *filter = data;
	filter->radius = (float)obs_data_get_double(settings, SETTING_RADIUS);
}

static void fx_blur_destroy(void *data)
{
	struct fx_blur_filter *filter = data;

	fx_blur_free(&filter->blur);

	obs_enter_graphics();
	gs_texrender_destroy(filter->source);
	obs_leave_graphics();

	bfree(filter);
}

static void *fx_blur_create(obs_data_t *settings, obs_source_t *context)
{
	struct fx_blur_filter *filter = bzalloc(sizeof(*filter));
	filter->context = context;

	if (!fx_blur_init(&filter->blur)) {
		fx_blur_destroy(filter);
		return NULL;
	}

	fx_blur_update(filter, settings);
	return filter;
}

static void fx_blur_render(void *data, gs_effect_t *effect)
{
	UNUSED_PARAMETER(effect);

	struct fx_blur_filter *filter = data;
	obs_source_t *target = obs_filter_get_target(filter->context);
	const uint32_t cx = obs_source_get_base_width(target);
	const uint32_t cy = obs_source_get_base_height(target);
	const enum gs_color_space space = fx_get_source_space(filter->context);

	if (filter->radius < 0.5f || space == GS_CS_709_EXTENDED || !cx || !cy) {
		obs_source_skip_video_filter(filter->context);
		return;
	}

	gs_texture_t *tex = fx_render_target(filter->context, &filter->source, cx, cy, 0, 0, space);
	if (!tex) {
		obs_source_skip_video_filter(filter->context);
		return;
	}

	tex = fx_blur_apply(&filter->blur, tex, cx, cy, filter->radius, space);
	fx_draw_output(obs_get_base_effect(OBS_EFFECT_DEFAULT), "DrawMultiply", tex, cx, cy);
}

static obs_properties_t *fx_blur_properties(void *data)
{
	UNUSED_PARAMETER(data);

	obs_properties_t *props = obs_properties_create();
	obs_property_t *p;

	obs_properties_add_text(props, "sdr_only_info", obs_module_text("SdrOnlyInfo"), OBS_TEXT_INFO);
	p = obs_properties_add_float_slider(props, SETTING_RADIUS, obs_module_text("Fx.Radius"), 0.0, 200.0, 0.5);
	obs_property_float_set_suffix(p, " px");

	return props;
}

static void fx_blur_defaults(obs_data_t *settings)
{
	obs_data_set_default_double(settings, SETTING_RADIUS, 12.0);
}

static enum gs_color_space fx_blur_get_color_space(void *data, size_t count,
						   const enum gs_color_space *preferred_spaces)
{
	UNUSED_PARAMETER(count);
	UNUSED_PARAMETER(preferred_spaces);

	struct fx_blur_filter *filter = data;
	return fx_get_color_space(filter->context);
}

struct obs_source_info fx_blur_filter = {
	.id = "fx_blur_filter",
	.type = OBS_SOURCE_TYPE_FILTER,
	.output_flags = OBS_SOURCE_VIDEO | OBS_SOURCE_SRGB,
	.get_name = fx_blur_get_name,
	.create = fx_blur_create,
	.destroy = fx_blur_destroy,
	.update = fx_blur_update,
	.video_render = fx_blur_render,
	.get_properties = fx_blur_properties,
	.get_defaults = fx_blur_defaults,
	.video_get_color_space = fx_blur_get_color_space,
};
