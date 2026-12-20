#include "fx-common.h"

#include <math.h>
#include <string.h>

/* Glow / bloom.
 * - "Outer glow" mode draws the halo behind the source: neon text, logos,
 *   alert images (threshold 0 makes the whole shape glow).
 * - "Bloom" mode adds the light on top of the source too, with a threshold
 *   so only the bright parts bloom: camera highlights, games.
 *
 * The output is enlarged by the glow radius on every side so the halo is
 * not cut at the edges of the source. */

#define SETTING_MODE "mode"
#define SETTING_RADIUS "radius"
#define SETTING_INTENSITY "intensity"
#define SETTING_THRESHOLD "threshold"
#define SETTING_USE_COLOR "use_color"
#define SETTING_COLOR "color"

struct fx_glow_filter {
	obs_source_t *context;
	struct fx_blur_state blur;

	gs_effect_t *effect;
	gs_eparam_t *param_glow_image;
	gs_eparam_t *param_threshold;
	gs_eparam_t *param_use_color;
	gs_eparam_t *param_glow_color;
	gs_eparam_t *param_intensity;
	gs_eparam_t *param_bloom;

	gs_texrender_t *source;
	gs_texrender_t *bright;

	bool bloom;
	float radius;
	float intensity;
	float threshold;
	bool use_color;
	struct vec4 color;
};

static const char *fx_glow_get_name(void *unused)
{
	UNUSED_PARAMETER(unused);
	return obs_module_text("FxGlowFilter");
}

static uint32_t fx_glow_padding(struct fx_glow_filter *filter)
{
	if (filter->intensity <= 0.0f || fx_get_source_space(filter->context) == GS_CS_709_EXTENDED)
		return 0;
	return (uint32_t)ceilf(filter->radius);
}

static void fx_glow_update(void *data, obs_data_t *settings)
{
	struct fx_glow_filter *filter = data;

	filter->bloom = strcmp(obs_data_get_string(settings, SETTING_MODE), "bloom") == 0;
	filter->radius = (float)obs_data_get_double(settings, SETTING_RADIUS);
	filter->intensity = (float)obs_data_get_double(settings, SETTING_INTENSITY);
	filter->threshold = (float)obs_data_get_double(settings, SETTING_THRESHOLD);
	filter->use_color = obs_data_get_bool(settings, SETTING_USE_COLOR);
	vec4_from_rgba_srgb(&filter->color, (uint32_t)obs_data_get_int(settings, SETTING_COLOR) | 0xFF000000);
}

static void fx_glow_destroy(void *data)
{
	struct fx_glow_filter *filter = data;

	fx_blur_free(&filter->blur);

	obs_enter_graphics();
	gs_effect_destroy(filter->effect);
	gs_texrender_destroy(filter->source);
	gs_texrender_destroy(filter->bright);
	obs_leave_graphics();

	bfree(filter);
}

static void *fx_glow_create(obs_data_t *settings, obs_source_t *context)
{
	struct fx_glow_filter *filter = bzalloc(sizeof(*filter));
	char *path = obs_module_file("fx_glow.effect");

	filter->context = context;

	obs_enter_graphics();
	filter->effect = gs_effect_create_from_file(path, NULL);
	if (filter->effect) {
		filter->param_glow_image = gs_effect_get_param_by_name(filter->effect, "glow_image");
		filter->param_threshold = gs_effect_get_param_by_name(filter->effect, "threshold");
		filter->param_use_color = gs_effect_get_param_by_name(filter->effect, "use_color");
		filter->param_glow_color = gs_effect_get_param_by_name(filter->effect, "glow_color");
		filter->param_intensity = gs_effect_get_param_by_name(filter->effect, "intensity");
		filter->param_bloom = gs_effect_get_param_by_name(filter->effect, "bloom");
	}
	obs_leave_graphics();

	bfree(path);

	if (!filter->effect || !fx_blur_init(&filter->blur)) {
		fx_glow_destroy(filter);
		return NULL;
	}

	fx_glow_update(filter, settings);
	return filter;
}

static void fx_glow_render(void *data, gs_effect_t *effect)
{
	UNUSED_PARAMETER(effect);

	struct fx_glow_filter *filter = data;
	obs_source_t *target = obs_filter_get_target(filter->context);
	const uint32_t cx = obs_source_get_base_width(target);
	const uint32_t cy = obs_source_get_base_height(target);
	const enum gs_color_space space = fx_get_source_space(filter->context);

	if (space == GS_CS_709_EXTENDED || filter->intensity <= 0.0f || !cx || !cy) {
		obs_source_skip_video_filter(filter->context);
		return;
	}

	const uint32_t pad = fx_glow_padding(filter);
	const uint32_t width = cx + 2 * pad;
	const uint32_t height = cy + 2 * pad;

	gs_texture_t *source = fx_render_target(filter->context, &filter->source, cx, cy, pad, pad, space);
	if (!source) {
		obs_source_skip_video_filter(filter->context);
		return;
	}

	gs_effect_set_float(filter->param_threshold, filter->threshold);
	gs_effect_set_float(filter->param_use_color, filter->use_color ? 1.0f : 0.0f);
	gs_effect_set_vec4(filter->param_glow_color, &filter->color);
	gs_texture_t *glow = fx_render_pass(&filter->bright, filter->effect, "Bright", source, width, height, space);
	glow = fx_blur_apply(&filter->blur, glow, width, height, filter->radius, space);
	if (!glow) {
		obs_source_skip_video_filter(filter->context);
		return;
	}

	fx_set_texture(filter->param_glow_image, glow);
	gs_effect_set_float(filter->param_intensity, filter->intensity);
	gs_effect_set_float(filter->param_bloom, filter->bloom ? 1.0f : 0.0f);
	fx_draw_output(filter->effect, "Draw", source, width, height);
}

static uint32_t fx_glow_get_width(void *data)
{
	struct fx_glow_filter *filter = data;
	obs_source_t *target = obs_filter_get_target(filter->context);
	const uint32_t cx = obs_source_get_base_width(target);
	return cx ? cx + 2 * fx_glow_padding(filter) : 0;
}

static uint32_t fx_glow_get_height(void *data)
{
	struct fx_glow_filter *filter = data;
	obs_source_t *target = obs_filter_get_target(filter->context);
	const uint32_t cy = obs_source_get_base_height(target);
	return cy ? cy + 2 * fx_glow_padding(filter) : 0;
}

static bool fx_glow_use_color_changed(obs_properties_t *props, obs_property_t *p, obs_data_t *settings)
{
	UNUSED_PARAMETER(p);
	obs_property_set_visible(obs_properties_get(props, SETTING_COLOR),
				 obs_data_get_bool(settings, SETTING_USE_COLOR));
	return true;
}

static obs_properties_t *fx_glow_properties(void *data)
{
	UNUSED_PARAMETER(data);

	obs_properties_t *props = obs_properties_create();
	obs_property_t *p;

	obs_properties_add_text(props, "sdr_only_info", obs_module_text("SdrOnlyInfo"), OBS_TEXT_INFO);

	p = obs_properties_add_list(props, SETTING_MODE, obs_module_text("Fx.Glow.Mode"), OBS_COMBO_TYPE_LIST,
				    OBS_COMBO_FORMAT_STRING);
	obs_property_list_add_string(p, obs_module_text("Fx.Glow.Mode.Outer"), "outer");
	obs_property_list_add_string(p, obs_module_text("Fx.Glow.Mode.Bloom"), "bloom");

	p = obs_properties_add_float_slider(props, SETTING_RADIUS, obs_module_text("Fx.Radius"), 0.0, 200.0, 0.5);
	obs_property_float_set_suffix(p, " px");
	obs_properties_add_float_slider(props, SETTING_INTENSITY, obs_module_text("Fx.Intensity"), 0.0, 4.0, 0.01);
	p = obs_properties_add_float_slider(props, SETTING_THRESHOLD, obs_module_text("Fx.Threshold"), 0.0, 1.0, 0.01);
	obs_property_set_long_description(p, obs_module_text("Fx.Threshold.Description"));

	p = obs_properties_add_bool(props, SETTING_USE_COLOR, obs_module_text("Fx.Glow.UseColor"));
	obs_property_set_modified_callback(p, fx_glow_use_color_changed);
	obs_properties_add_color(props, SETTING_COLOR, obs_module_text("Color"));

	return props;
}

static void fx_glow_defaults(obs_data_t *settings)
{
	obs_data_set_default_string(settings, SETTING_MODE, "outer");
	obs_data_set_default_double(settings, SETTING_RADIUS, 16.0);
	obs_data_set_default_double(settings, SETTING_INTENSITY, 1.0);
	obs_data_set_default_double(settings, SETTING_THRESHOLD, 0.0);
	obs_data_set_default_bool(settings, SETTING_USE_COLOR, false);
	obs_data_set_default_int(settings, SETTING_COLOR, 0xFFFFFFFF);
}

static enum gs_color_space fx_glow_get_color_space(void *data, size_t count,
						   const enum gs_color_space *preferred_spaces)
{
	UNUSED_PARAMETER(count);
	UNUSED_PARAMETER(preferred_spaces);

	struct fx_glow_filter *filter = data;
	return fx_get_color_space(filter->context);
}

struct obs_source_info fx_glow_filter = {
	.id = "fx_glow_filter",
	.type = OBS_SOURCE_TYPE_FILTER,
	.output_flags = OBS_SOURCE_VIDEO | OBS_SOURCE_SRGB,
	.get_name = fx_glow_get_name,
	.create = fx_glow_create,
	.destroy = fx_glow_destroy,
	.update = fx_glow_update,
	.video_render = fx_glow_render,
	.get_width = fx_glow_get_width,
	.get_height = fx_glow_get_height,
	.get_properties = fx_glow_properties,
	.get_defaults = fx_glow_defaults,
	.video_get_color_space = fx_glow_get_color_space,
};
