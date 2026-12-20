#include "alerts-source.hpp"
#include "alert-renderer.hpp"

#include <obs-module.h>
#include <graphics/matrix4.h>

#include <QImage>

#include <algorithm>
#include <cmath>
#include <deque>
#include <mutex>
#include <vector>

namespace {

constexpr float kInDuration = 0.55f;
constexpr float kOutDuration = 0.40f;
constexpr size_t kMaxQueue = 20;

struct AlertsSource {
	obs_source_t *source = nullptr;

	/* Partagé entre le thread UI (file d'attente, style) et le thread
	 * graphique (tick/render) : protégé par mutex. */
	std::mutex mutex;
	AlertStyle style;
	float holdSeconds = 6.0f;
	bool showFollow = true;
	bool showSub = true;
	bool showGift = true;
	bool showRaid = true;
	bool showBits = true;
	bool showTip = true;
	std::deque<QImage> queue;

	/* Thread graphique uniquement. */
	gs_effect_t *effect = nullptr;
	gs_texture_t *texture = nullptr;
	QImage pending;
	bool hasPending = false;
	bool active = false;
	float elapsed = 0.0f;
	float currentHold = 6.0f;
	uint32_t width = 560;
	uint32_t height = 132;
};

std::mutex registryMutex;
std::vector<AlertsSource *> registry;

bool acceptsType(const AlertsSource *s, AlertType type)
{
	switch (type) {
	case AlertType::Follow:
		return s->showFollow;
	case AlertType::Subscription:
		return s->showSub;
	case AlertType::GiftSub:
		return s->showGift;
	case AlertType::Raid:
		return s->showRaid;
	case AlertType::Bits:
		return s->showBits;
	case AlertType::Tip:
		return s->showTip;
	}
	return false;
}

void enqueue(AlertsSource *s, const StreamAlert &alert, bool force)
{
	AlertStyle style;
	{
		std::lock_guard<std::mutex> lock(s->mutex);
		if (!force && !acceptsType(s, alert.type)) {
			return;
		}
		style = s->style;
	}

	/* Rendu hors verrou : QPainter peut prendre quelques millisecondes. */
	QImage image = AlertRenderer::render(alert, style);

	std::lock_guard<std::mutex> lock(s->mutex);
	if (s->queue.size() >= kMaxQueue) {
		s->queue.pop_front();
	}
	s->queue.push_back(std::move(image));
}

float easeOutBack(float t)
{
	const float c1 = 1.70158f;
	const float c3 = c1 + 1.0f;
	const float u = t - 1.0f;
	return 1.0f + c3 * u * u * u + c1 * u * u;
}

float easeOutCubic(float t)
{
	const float u = 1.0f - t;
	return 1.0f - u * u * u;
}

uint32_t colorFromQColor(const QColor &c)
{
	/* Format OBS : 0xAABBGGRR. */
	return (uint32_t(c.alpha()) << 24) | (uint32_t(c.blue()) << 16) | (uint32_t(c.green()) << 8) |
	       uint32_t(c.red());
}

QColor qcolorFromObs(long long value)
{
	const uint32_t v = uint32_t(value);
	return QColor(int(v & 0xff), int((v >> 8) & 0xff), int((v >> 16) & 0xff));
}

/* --- obs_source_info --------------------------------------------------- */

const char *alerts_get_name(void *)
{
	return obs_module_text("AlertsSource.Name");
}

void alerts_update(void *data, obs_data_t *settings)
{
	auto *s = static_cast<AlertsSource *>(data);
	std::lock_guard<std::mutex> lock(s->mutex);
	s->style.width = int(obs_data_get_int(settings, "width"));
	s->style.height = int(obs_data_get_int(settings, "height"));
	s->style.accent = qcolorFromObs(obs_data_get_int(settings, "accent_color"));
	s->style.backgroundOpacity = int(obs_data_get_int(settings, "background_opacity"));
	s->holdSeconds = float(obs_data_get_double(settings, "duration"));
	s->showFollow = obs_data_get_bool(settings, "show_follow");
	s->showSub = obs_data_get_bool(settings, "show_sub");
	s->showGift = obs_data_get_bool(settings, "show_gift");
	s->showRaid = obs_data_get_bool(settings, "show_raid");
	s->showBits = obs_data_get_bool(settings, "show_bits");
	s->showTip = obs_data_get_bool(settings, "show_tip");

	obs_data_t *font = obs_data_get_obj(settings, "font");
	s->style.fontFamily = font ? QString::fromUtf8(obs_data_get_string(font, "face")) : QString();
	obs_data_release(font);
}

void *alerts_create(obs_data_t *settings, obs_source_t *source)
{
	auto *s = new AlertsSource();
	s->source = source;

	char *path = obs_module_file("alerts.effect");
	obs_enter_graphics();
	s->effect = gs_effect_create_from_file(path, nullptr);
	obs_leave_graphics();
	bfree(path);
	if (!s->effect) {
		blog(LOG_WARNING, "[stream-companion] alerts.effect introuvable ou invalide");
	}

	alerts_update(s, settings);

	std::lock_guard<std::mutex> lock(registryMutex);
	registry.push_back(s);
	return s;
}

void alerts_destroy(void *data)
{
	auto *s = static_cast<AlertsSource *>(data);
	{
		std::lock_guard<std::mutex> lock(registryMutex);
		registry.erase(std::remove(registry.begin(), registry.end(), s), registry.end());
	}
	obs_enter_graphics();
	gs_texture_destroy(s->texture);
	gs_effect_destroy(s->effect);
	obs_leave_graphics();
	delete s;
}

void alerts_defaults(obs_data_t *settings)
{
	obs_data_set_default_int(settings, "width", 560);
	obs_data_set_default_int(settings, "height", 132);
	obs_data_set_default_int(settings, "accent_color", colorFromQColor(QColor(0x8b, 0x5c, 0xf6)));
	obs_data_set_default_int(settings, "background_opacity", 92);
	obs_data_set_default_double(settings, "duration", 6.0);
	obs_data_set_default_bool(settings, "show_follow", true);
	obs_data_set_default_bool(settings, "show_sub", true);
	obs_data_set_default_bool(settings, "show_gift", true);
	obs_data_set_default_bool(settings, "show_raid", true);
	obs_data_set_default_bool(settings, "show_bits", true);
	obs_data_set_default_bool(settings, "show_tip", true);
}

bool alerts_test_clicked(obs_properties_t *, obs_property_t *, void *data)
{
	if (!data) {
		return false;
	}
	static int next = 0;
	const AlertType types[] = {AlertType::Follow, AlertType::Subscription, AlertType::GiftSub,
				   AlertType::Raid,   AlertType::Bits,         AlertType::Tip};
	enqueue(static_cast<AlertsSource *>(data), AlertRenderer::sampleAlert(types[next % 6]), true);
	++next;
	return false;
}

obs_properties_t *alerts_properties(void *data)
{
	obs_properties_t *props = obs_properties_create();

	obs_properties_add_button2(props, "test", obs_module_text("AlertsSource.Test"), alerts_test_clicked, data);

	obs_property_t *p =
		obs_properties_add_int(props, "width", obs_module_text("AlertsSource.Width"), 240, 1920, 10);
	obs_property_int_set_suffix(p, " px");
	p = obs_properties_add_int(props, "height", obs_module_text("AlertsSource.Height"), 80, 400, 2);
	obs_property_int_set_suffix(p, " px");
	obs_properties_add_color(props, "accent_color", obs_module_text("AlertsSource.Accent"));
	p = obs_properties_add_int_slider(props, "background_opacity", obs_module_text("AlertsSource.Opacity"), 0, 100,
					  1);
	obs_property_int_set_suffix(p, " %");
	p = obs_properties_add_float_slider(props, "duration", obs_module_text("AlertsSource.Duration"), 2.0, 20.0,
					    0.5);
	obs_property_float_set_suffix(p, " s");
	obs_properties_add_font(props, "font", obs_module_text("AlertsSource.Font"));

	obs_properties_t *types = obs_properties_create();
	obs_properties_add_bool(types, "show_follow", obs_module_text("Alert.Title.Follow"));
	obs_properties_add_bool(types, "show_sub", obs_module_text("Alert.Title.Sub"));
	obs_properties_add_bool(types, "show_gift", obs_module_text("Alert.Title.Gift"));
	obs_properties_add_bool(types, "show_raid", obs_module_text("Alert.Title.Raid"));
	obs_properties_add_bool(types, "show_bits", obs_module_text("Alert.Title.Bits"));
	obs_properties_add_bool(types, "show_tip", obs_module_text("Alert.Title.Tip"));
	obs_properties_add_group(props, "types", obs_module_text("AlertsSource.Types"), OBS_GROUP_NORMAL, types);

	return props;
}

void alerts_tick(void *data, float seconds)
{
	auto *s = static_cast<AlertsSource *>(data);
	std::lock_guard<std::mutex> lock(s->mutex);
	s->width = uint32_t(std::max(200, s->style.width));
	s->height = uint32_t(std::max(80, s->style.height));

	if (s->active) {
		s->elapsed += seconds;
		if (s->elapsed >= kInDuration + s->currentHold + kOutDuration) {
			s->active = false;
		}
	}
	if (!s->active && !s->queue.empty()) {
		s->pending = std::move(s->queue.front());
		s->queue.pop_front();
		s->hasPending = true;
		s->active = true;
		s->elapsed = 0.0f;
		s->currentHold = s->holdSeconds;
	}
}

void alerts_render(void *data, gs_effect_t *)
{
	auto *s = static_cast<AlertsSource *>(data);
	if (!s->effect) {
		return;
	}

	float elapsed = 0.0f;
	float hold = 0.0f;
	{
		std::lock_guard<std::mutex> lock(s->mutex);
		if (s->hasPending) {
			gs_texture_destroy(s->texture);
			const uint8_t *bits = s->pending.constBits();
			s->texture = gs_texture_create(uint32_t(s->pending.width()), uint32_t(s->pending.height()),
						       GS_BGRA, 1, &bits, 0);
			s->pending = QImage();
			s->hasPending = false;
		}
		if (!s->active || !s->texture) {
			return;
		}
		elapsed = s->elapsed;
		hold = s->currentHold;
	}

	/* Courbe d'animation : entrée (glisse + zoom + fondu), maintien, sortie. */
	float opacity = 1.0f;
	float offsetY = 0.0f;
	float scale = 1.0f;
	float progress = 1.0f; /* barre de temps restant */
	if (elapsed < kInDuration) {
		const float t = elapsed / kInDuration;
		opacity = easeOutCubic(std::min(1.0f, t * 1.6f));
		offsetY = (1.0f - easeOutBack(t)) * 28.0f;
		scale = 0.94f + 0.06f * easeOutBack(t);
	} else if (elapsed < kInDuration + hold) {
		progress = 1.0f - (elapsed - kInDuration) / hold;
	} else {
		const float t = std::min(1.0f, (elapsed - kInDuration - hold) / kOutDuration);
		opacity = 1.0f - easeOutCubic(t);
		offsetY = -10.0f * t;
		scale = 1.0f - 0.03f * t;
		progress = 0.0f;
	}

	const float w = float(gs_texture_get_width(s->texture));
	const float h = float(gs_texture_get_height(s->texture));

	gs_matrix_push();
	gs_matrix_translate3f(w * 0.5f, h * 0.5f + offsetY, 0.0f);
	gs_matrix_scale3f(scale, scale, 1.0f);
	gs_matrix_translate3f(-w * 0.5f, -h * 0.5f, 0.0f);

	gs_blend_state_push();
	gs_blend_function(GS_BLEND_ONE, GS_BLEND_INVSRCALPHA);

	gs_effect_set_texture(gs_effect_get_param_by_name(s->effect, "image"), s->texture);
	gs_effect_set_float(gs_effect_get_param_by_name(s->effect, "opacity"), opacity);
	while (gs_effect_loop(s->effect, "Draw")) {
		gs_draw_sprite(s->texture, 0, 0, 0);
	}

	/* Fine barre de progression sous la carte. */
	if (progress > 0.0f && progress < 1.0f) {
		const float inset = h * 0.18f;
		const float barWidth = (w - inset * 2.0f) * progress;
		QColor accent;
		{
			std::lock_guard<std::mutex> lock(s->mutex);
			accent = s->style.accent;
		}
		gs_effect_t *solid = obs_get_base_effect(OBS_EFFECT_SOLID);
		struct vec4 color;
		vec4_set(&color, accent.redF() * opacity, accent.greenF() * opacity, accent.blueF() * opacity, opacity);
		gs_effect_set_vec4(gs_effect_get_param_by_name(solid, "color"), &color);
		gs_matrix_push();
		gs_matrix_translate3f(inset, h - 5.0f, 0.0f);
		while (gs_effect_loop(solid, "Solid")) {
			gs_draw_sprite(nullptr, 0, uint32_t(std::max(1.0f, barWidth)), 2);
		}
		gs_matrix_pop();
	}

	gs_blend_state_pop();
	gs_matrix_pop();
}

uint32_t alerts_width(void *data)
{
	return static_cast<AlertsSource *>(data)->width;
}

uint32_t alerts_height(void *data)
{
	return static_cast<AlertsSource *>(data)->height;
}

} // namespace

void BroadcastAlert(const StreamAlert &alert)
{
	std::lock_guard<std::mutex> lock(registryMutex);
	for (AlertsSource *s : registry) {
		enqueue(s, alert, false);
	}
}

void RegisterAlertsSource()
{
	obs_source_info info = {};
	info.id = "stream_companion_alerts";
	info.type = OBS_SOURCE_TYPE_INPUT;
	info.output_flags = OBS_SOURCE_VIDEO | OBS_SOURCE_CUSTOM_DRAW;
	info.icon_type = OBS_ICON_TYPE_TEXT;
	info.get_name = alerts_get_name;
	info.create = alerts_create;
	info.destroy = alerts_destroy;
	info.update = alerts_update;
	info.get_defaults = alerts_defaults;
	info.get_properties = alerts_properties;
	info.video_tick = alerts_tick;
	info.video_render = alerts_render;
	info.get_width = alerts_width;
	info.get_height = alerts_height;
	obs_register_source(&info);
}
