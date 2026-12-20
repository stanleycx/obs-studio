#include "fx-common.h"

#include <math.h>
#include <stdlib.h>

/* Soft drop shadow behind the source (camera frames, text, logos, alert
 * images). Works best on sources with transparency or combined with the
 * "Rounded Corners" filter placed before it.
 *
 * The output is enlarged on every side by the blur radius + offset so the
 * shadow is never cut at the edges of the source. */

#define SETTING_OFFSET_X "offset_x"
#define SETTING_OFFSET_Y "offset_y"
#define SETTING_RADIUS "radius"
#define SETTING_COLOR "color"
#define SETTING_OPACITY "opacity"

struct fx_drop_shadow_filter {
	obs_source_t *context;
	struct fx_blur_state blur;

	gs_effect_t *effect;
	gs_eparam_t *param_shadow_image;
	gs_eparam_t *param_shadow_offset;
	gs_eparam_t *param_shadow_color;

	gs_texrender_t *source;

	int offset_x;
	int offset_y;
	float radius;
	struct vec4 color;
};

static const char *fx_drop_shadow_get_name(void *unused)
{
	UNUSED_PARAMETER(unused);
	return obs_module_text("FxDropShadowFilter");
}

static bool fx_drop_shadow_active(struct fx_drop_shadow_filter *filter)
{
	return filter->color.w > 0.0f && fx_get_source_space(filter->context) != GS_CS_709_EXTENDED;
}

static uint32_t fx_drop_shadow_pad_x(struct fx_drop_shadow_filter *filter)
{
	return fx_drop_shadow_active(filter) ? (uint32_t)ceilf(filter->radius) + (uint32_t)abs(filter->offset_x) : 0;
}

static uint32_t fx_drop_shadow_pad_y(struct fx_drop_shadow_filter *filter)
{
	return fx_drop_shadow_active(filter) ? (uint32_t)ceilf(filter->radius) + (uint32_t)abs(filter->offset_y) : 0;
}

static void fx_drop_shadow_update(void *data, obs_data_t *settings)
{
	struct fx_drop_shadow_filter *filter = data;

	filter->offset_x = (int)obs_data_get_int(settings, SETTING_OFFSET_X);
	filter->offset_y = (int)obs_data_get_int(settings, SETTING_OFFSET_Y);
	filter->radius = (float)obs_data_get_double(settings, SETTING_RADIUS);

	const uint32_t color = (uint32_t)obs_data_get_int(settings, SETTING_COLOR) | 0xFF000000;
	const float opacity = (float)obs_data_get_double(settings, SETTING_OPACITY) / 100.0f;
	fx_color_to_linear_premultiplied(&filter->color, color, opacity);
}

static void fx_drop_shadow_destroy(void *data)
{
	struct fx_drop_shadow_filter *filter = data;

	fx_blur_free(&filter->blur);

	obs_enter_graphics();
	gs_effect_destroy(filter->effect);
	gs_texrender_destroy(filter->source);
	obs_leave_graphics();

	bfree(filter);
}

static void *fx_drop_shadow_create(obs_data_t *settings, obs_source_t *context)
{
	struct fx_drop_shadow_filter *filter = bzalloc(sizeof(*filter));
	char *path = obs_module_file("fx_drop_shadow.effect");

	filter->context = context;

	obs_enter_graphics();
	filter->effect = gs_effect_create_from_file(path, NULL);
	if (filter->effect) {
		filter->param_shadow_image = gs_effect_get_param_by_name(filter->effect, "shadow_image");
		filter->param_shadow_offset = gs_effect_get_param_by_name(filter->effect, "shadow_offset");
		filter->param_shadow_color = gs_effect_get_param_by_name(filter->effect, "shadow_color");
	}
	obs_leave_graphics();

	bfree(path);

	if (!filter->effect || !fx_blur_init(&filter->blur)) {
		fx_drop_shadow_destroy(filter);
		return NULL;
	}

	fx_drop_shadow_update(filter, settings);
	return filter;
}

static void fx_drop_shadow_render(void *data, gs_effect_t *effect)
{
	UNUSED_PARAMETER(effect);

	struct fx_drop_shadow_filter *filter = data;
	obs_source_t *target = obs_filter_get_target(filter->context);
	const uint32_t cx = obs_source_get_base_width(target);
	const uint32_t cy = obs_source_get_base_height(target);

	if (!fx_drop_shadow_active(filter) || !cx || !cy) {
		obs_source_skip_video_filter(filter->context);
		return;
	}

	const enum gs_color_space space = fx_get_source_space(filter->context);
	const uint32_t pad_x = fx_drop_shadow_pad_x(filter);
	const uint32_t pad_y = fx_drop_shadow_pad_y(filter);
	const uint32_t width = cx + 2 * pad_x;
	const uint32_t height = cy + 2 * pad_y;

	gs_texture_t *source = fx_render_target(filter->context, &filter->source, cx, cy, pad_x, pad_y, space);
	if (!source) {
		obs_source_skip_video_filter(filter->context);
		return;
	}

	gs_texture_t *shadow = fx_blur_apply(&filter->blur, source, width, height, filter->radius, space);

	struct vec2 offset;
	vec2_set(&offset, (float)filter->offset_x / (float)width, (float)filter->offset_y / (float)height);

	fx_set_texture(filter->param_shadow_image, shadow);
	gs_effect_set_vec2(filter->param_shadow_offset, &offset);
	gs_effect_set_vec4(filter->param_shadow_color, &filter->color);
	fx_draw_output(filter->effect, "Draw", source, width, height);
}

static uint32_t fx_drop_shadow_get_width(void *data)
{
	struct fx_drop_shadow_filter *filter = data;
	obs_source_t *target = obs_filter_get_target(filter->context);
	const uint32_t cx = obs_source_get_base_width(target);
	return cx ? cx + 2 * fx_drop_shadow_pad_x(filter) : 0;
}

static uint32_t fx_drop_shadow_get_height(void *data)
{
	struct fx_drop_shadow_filter *filter = data;
	obs_source_t *target = obs_filter_get_target(filter->context);
	const uint32_t cy = obs_source_get_base_height(target);
	return cy ? cy + 2 * fx_drop_shadow_pad_y(filter) : 0;
}

static obs_properties_t *fx_drop_shadow_properties(void *data)
{
	UNUSED_PARAMETER(data);

	obs_properties_t *props = obs_properties_create();
	obs_property_t *p;

	obs_properties_add_text(props, "sdr_only_info", obs_module_text("SdrOnlyInfo"), OBS_TEXT_INFO);

	p = obs_properties_add_int_slider(props, SETTING_OFFSET_X, obs_module_text("Fx.OffsetX"), -100, 100, 1);
	obs_property_int_set_suffix(p, " px");
	p = obs_properties_add_int_slider(props, SETTING_OFFSET_Y, obs_module_text("Fx.OffsetY"), -100, 100, 1);
	obs_property_int_set_suffix(p, " px");
	p = obs_properties_add_float_slider(props, SETTING_RADIUS, obs_module_text("Fx.Blur"), 0.0, 100.0, 0.5);
	obs_property_float_set_suffix(p, " px");
	obs_properties_add_color(props, SETTING_COLOR, obs_module_text("Color"));
	p = obs_properties_add_float_slider(props, SETTING_OPACITY, obs_module_text("Opacity"), 0.0, 100.0, 1.0);
	obs_property_float_set_suffix(p, "%");

	return props;
}

static void fx_drop_shadow_defaults(obs_data_t *settings)
{
	obs_data_set_default_int(settings, SETTING_OFFSET_X, 0);
	obs_data_set_default_int(settings, SETTING_OFFSET_Y, 8);
	obs_data_set_default_double(settings, SETTING_RADIUS, 16.0);
	obs_data_set_default_int(settings, SETTING_COLOR, 0xFF000000);
	obs_data_set_default_double(settings, SETTING_OPACITY, 50.0);
}

static enum gs_color_space fx_drop_shadow_get_color_space(void *data, size_t count,
							  const enum gs_color_space *preferred_spaces)
{
	UNUSED_PARAMETER(count);
	UNUSED_PARAMETER(preferred_spaces);

	struct fx_drop_shadow_filter *filter = data;
	return fx_get_color_space(filter->context);
}

struct obs_source_info fx_drop_shadow_filter = {
	.id = "fx_drop_shadow_filter",
	.type = OBS_SOURCE_TYPE_FILTER,
	.output_flags = OBS_SOURCE_VIDEO | OBS_SOURCE_SRGB,
	.get_name = fx_drop_shadow_get_name,
	.create = fx_drop_shadow_create,
	.destroy = fx_drop_shadow_destroy,
	.update = fx_drop_shadow_update,
	.video_render = fx_drop_shadow_render,
	.get_width = fx_drop_shadow_get_width,
	.get_height = fx_drop_shadow_get_height,
	.get_properties = fx_drop_shadow_properties,
	.get_defaults = fx_drop_shadow_defaults,
	.video_get_color_space = fx_drop_shadow_get_color_space,
};
