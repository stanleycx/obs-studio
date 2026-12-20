#include "fx-common.h"

/* Cinematic vignette: darkens (or tints) the edges of the source. */

#define SETTING_INTENSITY "intensity"
#define SETTING_RADIUS "radius"
#define SETTING_SOFTNESS "softness"
#define SETTING_ROUNDNESS "roundness"
#define SETTING_COLOR "color"

struct fx_vignette_filter {
	obs_source_t *context;

	gs_effect_t *effect;
	gs_eparam_t *param_intensity;
	gs_eparam_t *param_inner_radius;
	gs_eparam_t *param_softness;
	gs_eparam_t *param_roundness;
	gs_eparam_t *param_aspect;
	gs_eparam_t *param_color;

	float intensity;
	float radius;
	float softness;
	float roundness;
	struct vec4 color;
};

static const char *fx_vignette_get_name(void *unused)
{
	UNUSED_PARAMETER(unused);
	return obs_module_text("FxVignetteFilter");
}

static void fx_vignette_update(void *data, obs_data_t *settings)
{
	struct fx_vignette_filter *filter = data;

	filter->intensity = (float)obs_data_get_double(settings, SETTING_INTENSITY) / 100.0f;
	filter->radius = (float)obs_data_get_double(settings, SETTING_RADIUS) / 100.0f;
	filter->softness = (float)obs_data_get_double(settings, SETTING_SOFTNESS) / 100.0f;
	filter->roundness = (float)obs_data_get_double(settings, SETTING_ROUNDNESS) / 100.0f;
	vec4_from_rgba_srgb(&filter->color, (uint32_t)obs_data_get_int(settings, SETTING_COLOR) | 0xFF000000);

	if (filter->softness < 0.001f)
		filter->softness = 0.001f;
}

static void fx_vignette_destroy(void *data)
{
	struct fx_vignette_filter *filter = data;

	obs_enter_graphics();
	gs_effect_destroy(filter->effect);
	obs_leave_graphics();

	bfree(filter);
}

static void *fx_vignette_create(obs_data_t *settings, obs_source_t *context)
{
	struct fx_vignette_filter *filter = bzalloc(sizeof(*filter));
	char *path = obs_module_file("fx_vignette.effect");

	filter->context = context;

	obs_enter_graphics();
	filter->effect = gs_effect_create_from_file(path, NULL);
	if (filter->effect) {
		filter->param_intensity = gs_effect_get_param_by_name(filter->effect, "intensity");
		filter->param_inner_radius = gs_effect_get_param_by_name(filter->effect, "inner_radius");
		filter->param_softness = gs_effect_get_param_by_name(filter->effect, "softness");
		filter->param_roundness = gs_effect_get_param_by_name(filter->effect, "roundness");
		filter->param_aspect = gs_effect_get_param_by_name(filter->effect, "aspect");
		filter->param_color = gs_effect_get_param_by_name(filter->effect, "vignette_color");
	}
	obs_leave_graphics();

	bfree(path);

	if (!filter->effect) {
		fx_vignette_destroy(filter);
		return NULL;
	}

	fx_vignette_update(filter, settings);
	return filter;
}

static void fx_vignette_render(void *data, gs_effect_t *effect)
{
	UNUSED_PARAMETER(effect);

	struct fx_vignette_filter *filter = data;
	obs_source_t *target = obs_filter_get_target(filter->context);
	const uint32_t cx = obs_source_get_base_width(target);
	const uint32_t cy = obs_source_get_base_height(target);
	const enum gs_color_space space = fx_get_source_space(filter->context);

	if (space == GS_CS_709_EXTENDED || filter->intensity <= 0.0f || !cx || !cy) {
		obs_source_skip_video_filter(filter->context);
		return;
	}

	const enum gs_color_format format = gs_get_format_from_space(space);
	if (!obs_source_process_filter_begin_with_color_space(filter->context, format, space,
							      OBS_ALLOW_DIRECT_RENDERING))
		return;

	gs_effect_set_float(filter->param_intensity, filter->intensity);
	gs_effect_set_float(filter->param_inner_radius, filter->radius);
	gs_effect_set_float(filter->param_softness, filter->softness);
	gs_effect_set_float(filter->param_roundness, filter->roundness);
	gs_effect_set_float(filter->param_aspect, (float)cx / (float)cy);
	gs_effect_set_vec4(filter->param_color, &filter->color);

	gs_blend_state_push();
	gs_blend_function(GS_BLEND_ONE, GS_BLEND_INVSRCALPHA);

	obs_source_process_filter_end(filter->context, filter->effect, 0, 0);

	gs_blend_state_pop();
}

static obs_properties_t *fx_vignette_properties(void *data)
{
	UNUSED_PARAMETER(data);

	obs_properties_t *props = obs_properties_create();
	obs_property_t *p;

	obs_properties_add_text(props, "sdr_only_info", obs_module_text("SdrOnlyInfo"), OBS_TEXT_INFO);

	p = obs_properties_add_float_slider(props, SETTING_INTENSITY, obs_module_text("Fx.Intensity"), 0.0, 100.0, 1.0);
	obs_property_float_set_suffix(p, "%");
	p = obs_properties_add_float_slider(props, SETTING_RADIUS, obs_module_text("Fx.Vignette.Size"), 0.0, 150.0,
					    1.0);
	obs_property_float_set_suffix(p, "%");
	p = obs_properties_add_float_slider(props, SETTING_SOFTNESS, obs_module_text("Fx.Softness"), 0.0, 150.0, 1.0);
	obs_property_float_set_suffix(p, "%");
	p = obs_properties_add_float_slider(props, SETTING_ROUNDNESS, obs_module_text("Fx.Roundness"), 0.0, 100.0, 1.0);
	obs_property_float_set_suffix(p, "%");
	obs_properties_add_color(props, SETTING_COLOR, obs_module_text("Color"));

	return props;
}

static void fx_vignette_defaults(obs_data_t *settings)
{
	obs_data_set_default_double(settings, SETTING_INTENSITY, 60.0);
	obs_data_set_default_double(settings, SETTING_RADIUS, 60.0);
	obs_data_set_default_double(settings, SETTING_SOFTNESS, 80.0);
	obs_data_set_default_double(settings, SETTING_ROUNDNESS, 50.0);
	obs_data_set_default_int(settings, SETTING_COLOR, 0xFF000000);
}

static enum gs_color_space fx_vignette_get_color_space(void *data, size_t count,
						       const enum gs_color_space *preferred_spaces)
{
	UNUSED_PARAMETER(count);
	UNUSED_PARAMETER(preferred_spaces);

	struct fx_vignette_filter *filter = data;
	return fx_get_color_space(filter->context);
}

struct obs_source_info fx_vignette_filter = {
	.id = "fx_vignette_filter",
	.type = OBS_SOURCE_TYPE_FILTER,
	.output_flags = OBS_SOURCE_VIDEO | OBS_SOURCE_SRGB,
	.get_name = fx_vignette_get_name,
	.create = fx_vignette_create,
	.destroy = fx_vignette_destroy,
	.update = fx_vignette_update,
	.video_render = fx_vignette_render,
	.get_properties = fx_vignette_properties,
	.get_defaults = fx_vignette_defaults,
	.video_get_color_space = fx_vignette_get_color_space,
};
