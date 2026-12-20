#include "fx-common.h"

/* Rounded corners with an optional border, anti-aliased. Gives cameras and
 * captures the soft "card" look of modern UIs. Place it before a
 * "Drop Shadow" filter for a floating card effect. */

#define SETTING_RADIUS "radius"
#define SETTING_BORDER_WIDTH "border_width"
#define SETTING_BORDER_COLOR "border_color"
#define SETTING_BORDER_OPACITY "border_opacity"

struct fx_rounded_corners_filter {
	obs_source_t *context;

	gs_effect_t *effect;
	gs_eparam_t *param_size;
	gs_eparam_t *param_corner_radius;
	gs_eparam_t *param_border_width;
	gs_eparam_t *param_border_color;

	float radius;
	float border_width;
	struct vec4 border_color;
};

static const char *fx_rounded_corners_get_name(void *unused)
{
	UNUSED_PARAMETER(unused);
	return obs_module_text("FxRoundedCornersFilter");
}

static void fx_rounded_corners_update(void *data, obs_data_t *settings)
{
	struct fx_rounded_corners_filter *filter = data;

	filter->radius = (float)obs_data_get_double(settings, SETTING_RADIUS);
	filter->border_width = (float)obs_data_get_double(settings, SETTING_BORDER_WIDTH);

	const uint32_t color = (uint32_t)obs_data_get_int(settings, SETTING_BORDER_COLOR) | 0xFF000000;
	const float opacity = (float)obs_data_get_double(settings, SETTING_BORDER_OPACITY) / 100.0f;
	fx_color_to_linear_premultiplied(&filter->border_color, color, opacity);
}

static void fx_rounded_corners_destroy(void *data)
{
	struct fx_rounded_corners_filter *filter = data;

	obs_enter_graphics();
	gs_effect_destroy(filter->effect);
	obs_leave_graphics();

	bfree(filter);
}

static void *fx_rounded_corners_create(obs_data_t *settings, obs_source_t *context)
{
	struct fx_rounded_corners_filter *filter = bzalloc(sizeof(*filter));
	char *path = obs_module_file("fx_rounded_corners.effect");

	filter->context = context;

	obs_enter_graphics();
	filter->effect = gs_effect_create_from_file(path, NULL);
	if (filter->effect) {
		filter->param_size = gs_effect_get_param_by_name(filter->effect, "size");
		filter->param_corner_radius = gs_effect_get_param_by_name(filter->effect, "corner_radius");
		filter->param_border_width = gs_effect_get_param_by_name(filter->effect, "border_width");
		filter->param_border_color = gs_effect_get_param_by_name(filter->effect, "border_color");
	}
	obs_leave_graphics();

	bfree(path);

	if (!filter->effect) {
		fx_rounded_corners_destroy(filter);
		return NULL;
	}

	fx_rounded_corners_update(filter, settings);
	return filter;
}

static void fx_rounded_corners_render(void *data, gs_effect_t *effect)
{
	UNUSED_PARAMETER(effect);

	struct fx_rounded_corners_filter *filter = data;
	obs_source_t *target = obs_filter_get_target(filter->context);
	const uint32_t cx = obs_source_get_base_width(target);
	const uint32_t cy = obs_source_get_base_height(target);
	const enum gs_color_space space = fx_get_source_space(filter->context);

	if (space == GS_CS_709_EXTENDED || !cx || !cy) {
		obs_source_skip_video_filter(filter->context);
		return;
	}

	const enum gs_color_format format = gs_get_format_from_space(space);
	if (!obs_source_process_filter_begin_with_color_space(filter->context, format, space,
							      OBS_ALLOW_DIRECT_RENDERING))
		return;

	struct vec2 size;
	vec2_set(&size, (float)cx, (float)cy);

	gs_effect_set_vec2(filter->param_size, &size);
	gs_effect_set_float(filter->param_corner_radius, filter->radius);
	gs_effect_set_float(filter->param_border_width, filter->border_width);
	gs_effect_set_vec4(filter->param_border_color, &filter->border_color);

	gs_blend_state_push();
	gs_blend_function(GS_BLEND_ONE, GS_BLEND_INVSRCALPHA);

	obs_source_process_filter_end(filter->context, filter->effect, 0, 0);

	gs_blend_state_pop();
}

static obs_properties_t *fx_rounded_corners_properties(void *data)
{
	UNUSED_PARAMETER(data);

	obs_properties_t *props = obs_properties_create();
	obs_property_t *p;

	obs_properties_add_text(props, "sdr_only_info", obs_module_text("SdrOnlyInfo"), OBS_TEXT_INFO);

	p = obs_properties_add_float_slider(props, SETTING_RADIUS, obs_module_text("Fx.CornerRadius"), 0.0, 500.0, 1.0);
	obs_property_float_set_suffix(p, " px");
	p = obs_properties_add_float_slider(props, SETTING_BORDER_WIDTH, obs_module_text("Fx.BorderWidth"), 0.0, 100.0,
					    0.5);
	obs_property_float_set_suffix(p, " px");
	obs_properties_add_color(props, SETTING_BORDER_COLOR, obs_module_text("Fx.BorderColor"));
	p = obs_properties_add_float_slider(props, SETTING_BORDER_OPACITY, obs_module_text("Opacity"), 0.0, 100.0, 1.0);
	obs_property_float_set_suffix(p, "%");

	return props;
}

static void fx_rounded_corners_defaults(obs_data_t *settings)
{
	obs_data_set_default_double(settings, SETTING_RADIUS, 24.0);
	obs_data_set_default_double(settings, SETTING_BORDER_WIDTH, 0.0);
	obs_data_set_default_int(settings, SETTING_BORDER_COLOR, 0xFFFFFFFF);
	obs_data_set_default_double(settings, SETTING_BORDER_OPACITY, 100.0);
}

static enum gs_color_space fx_rounded_corners_get_color_space(void *data, size_t count,
							      const enum gs_color_space *preferred_spaces)
{
	UNUSED_PARAMETER(count);
	UNUSED_PARAMETER(preferred_spaces);

	struct fx_rounded_corners_filter *filter = data;
	return fx_get_color_space(filter->context);
}

struct obs_source_info fx_rounded_corners_filter = {
	.id = "fx_rounded_corners_filter",
	.type = OBS_SOURCE_TYPE_FILTER,
	.output_flags = OBS_SOURCE_VIDEO | OBS_SOURCE_SRGB,
	.get_name = fx_rounded_corners_get_name,
	.create = fx_rounded_corners_create,
	.destroy = fx_rounded_corners_destroy,
	.update = fx_rounded_corners_update,
	.video_render = fx_rounded_corners_render,
	.get_properties = fx_rounded_corners_properties,
	.get_defaults = fx_rounded_corners_defaults,
	.video_get_color_space = fx_rounded_corners_get_color_space,
};
