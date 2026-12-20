/*
 * Shared helpers for the native "FX" video filters (blur, glow, drop shadow,
 * vignette, rounded corners).
 *
 * All the multi-pass filters follow the same pipeline:
 *   1. render the filter target into an internal texture (optionally padded,
 *      so effects such as glow or shadows can bleed outside of the source),
 *   2. run one or more passes through internal texrenders,
 *   3. composite the result into the current render target.
 *
 * Every intermediate pass is done in linear light (sRGB textures sampled
 * through their sRGB views, framebuffer sRGB enabled), like the rest of the
 * modern OBS filters.
 */

#pragma once

#include <obs-module.h>
#include <graphics/vec4.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Maximum number of taps on each side of the gaussian kernel, must match
 * FX_MAX_TAPS in fx_blur.effect. */
#define FX_MAX_TAPS 32

struct fx_blur_state {
	gs_effect_t *effect;
	gs_eparam_t *param_image;
	gs_eparam_t *param_texel_step;
	gs_eparam_t *param_taps;
	gs_eparam_t *param_sigma;

	gs_texrender_t *down[3];
	gs_texrender_t *ping;
	gs_texrender_t *pong;
};

/* Returns the color space the target will be rendered in: GS_CS_SRGB,
 * GS_CS_SRGB_16F or GS_CS_709_EXTENDED. */
enum gs_color_space fx_get_source_space(obs_source_t *filter);

/* Shared implementation of obs_source_info.video_get_color_space. */
enum gs_color_space fx_get_color_space(obs_source_t *filter);

/* Renders the filter target into *texrender. The target is drawn centered in
 * a (cx + 2 * pad_x) x (cy + 2 * pad_y) texture with a transparent border. */
gs_texture_t *fx_render_target(obs_source_t *filter, gs_texrender_t **texrender, uint32_t cx, uint32_t cy,
			       uint32_t pad_x, uint32_t pad_y, enum gs_color_space space);

/* Draws `input` stretched to cx x cy into *texrender with the given effect
 * technique. Any extra effect parameter must be set by the caller before. */
gs_texture_t *fx_render_pass(gs_texrender_t **texrender, gs_effect_t *effect, const char *technique,
			     gs_texture_t *input, uint32_t cx, uint32_t cy, enum gs_color_space space);

/* Sets a texture parameter, sampling it in linear light. */
void fx_set_texture(gs_eparam_t *param, gs_texture_t *texture);

/* Draws `texture` stretched to cx x cy into the current render target
 * (premultiplied alpha blending). Sets the "multiplier" parameter if the
 * effect has one. */
void fx_draw_output(gs_effect_t *effect, const char *technique, gs_texture_t *texture, uint32_t cx, uint32_t cy);

/* Multiplier to apply to SDR output when the current render target is
 * scRGB (HDR canvas), 1.0 otherwise. */
float fx_output_multiplier(void);

/* Converts an OBS color setting (0xAABBGGRR, sRGB) to a linear premultiplied
 * color with the given extra opacity. */
void fx_color_to_linear_premultiplied(struct vec4 *dst, uint32_t abgr, float opacity);

bool fx_blur_init(struct fx_blur_state *blur);
void fx_blur_free(struct fx_blur_state *blur);

/* Gaussian blur of `input` (cx x cy) with the given radius in pixels.
 * Large radii are processed on a downscaled copy for performance, so the
 * returned texture may be smaller than the input: always sample it with
 * normalized coordinates and linear filtering. Returns `input` when the
 * radius is too small to have a visible effect. */
gs_texture_t *fx_blur_apply(struct fx_blur_state *blur, gs_texture_t *input, uint32_t cx, uint32_t cy, float radius,
			    enum gs_color_space space);

#ifdef __cplusplus
}
#endif
