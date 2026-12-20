#include "multistream-manager.hpp"

#include <obs-frontend-api.h>
#include <obs-module.h>
#include <obs.hpp>
#include <util/platform.h>

#include <QMetaObject>
#include <QPointer>

#include <algorithm>

namespace {
QPointer<MultistreamManager> managerInstance;

QString text(const char *key)
{
	return QString::fromUtf8(obs_module_text(key));
}

QString stopCodeMessage(int code, const QString &lastError)
{
	if (!lastError.isEmpty()) {
		return lastError;
	}
	switch (code) {
	case OBS_OUTPUT_BAD_PATH:
		return text("Multistream.Error.BadPath");
	case OBS_OUTPUT_CONNECT_FAILED:
		return text("Multistream.Error.ConnectFailed");
	case OBS_OUTPUT_INVALID_STREAM:
		return text("Multistream.Error.InvalidKey");
	case OBS_OUTPUT_DISCONNECTED:
		return text("Multistream.Error.Disconnected");
	default:
		return text("Multistream.Error.Generic");
	}
}
} // namespace

MultistreamManager::MultistreamManager(QObject *parent) : QObject(parent)
{
	managerInstance = this;
	currentConfig = MultistreamConfigStore::load();

	statsTimer.setInterval(2000);
	connect(&statsTimer, &QTimer::timeout, this, &MultistreamManager::updateStats);
}

MultistreamManager::~MultistreamManager()
{
	shutdown();
}

MultistreamManager *MultistreamManager::instance()
{
	return managerInstance;
}

void MultistreamManager::setConfig(const MultistreamConfig &config)
{
	currentConfig = config;
	MultistreamConfigStore::save(currentConfig);
	reconcile();
	emit configChanged();
}

void MultistreamManager::setEnabled(bool enabled)
{
	if (currentConfig.enabled == enabled) {
		return;
	}
	MultistreamConfig config = currentConfig;
	config.enabled = enabled;
	setConfig(config);
}

DestinationStatus MultistreamManager::status(const QString &uid) const
{
	for (const auto &running : active) {
		if (running->destination.uid == uid) {
			return running->status;
		}
	}
	return idleStatus.value(uid);
}

QString MultistreamManager::mainDestinationName() const
{
	obs_service_t *service = obs_frontend_get_streaming_service();
	if (!service) {
		return QString();
	}
	OBSDataAutoRelease settings = obs_service_get_settings(service);
	QString name = QString::fromUtf8(obs_data_get_string(settings, "service"));
	if (name.isEmpty()) {
		name = QString::fromUtf8(obs_service_get_connect_info(service, OBS_SERVICE_CONNECT_INFO_SERVER_URL));
	}
	return name;
}

void MultistreamManager::onStreamingStarted()
{
	streaming = true;
	reconcile();
}

void MultistreamManager::onStreamingStopping()
{
	streaming = false;
	reconcile();
}

void MultistreamManager::shutdown()
{
	streaming = false;
	statsTimer.stop();
	for (auto &running : active) {
		destroyRunning(running.get());
	}
	active.clear();
	for (auto &running : stopping) {
		destroyRunning(running.get());
	}
	stopping.clear();
}

bool MultistreamManager::isMainStreamKey(const Destination &dest) const
{
	obs_service_t *service = obs_frontend_get_streaming_service();
	if (!service) {
		return false;
	}
	const char *key = obs_service_get_connect_info(service, OBS_SERVICE_CONNECT_INFO_STREAM_KEY);
	return key && *key && dest.key.trimmed() == QString::fromUtf8(key).trimmed();
}

/*
 * Aligne les sorties actives sur ce que la config demande : coupe celles qui
 * ne sont plus voulues (ou dont l'URL/la clé a changé), démarre les nouvelles.
 * Appelé à chaque changement de config et à chaque début/fin de live.
 */
void MultistreamManager::reconcile()
{
	const bool wanted = currentConfig.enabled && streaming;

	/* 1. Couper ce qui ne doit plus tourner. */
	for (auto it = active.begin(); it != active.end();) {
		const Destination &running = (*it)->destination;
		auto match = std::find_if(currentConfig.destinations.cbegin(), currentConfig.destinations.cend(),
					  [&](const Destination &d) { return d.uid == running.uid; });
		const bool keep = wanted && match != currentConfig.destinations.cend() && match->enabled &&
				  match->sameConnection(running);
		if (keep) {
			(*it)->destination = *match; /* le nom affiché a pu changer */
			++it;
		} else {
			std::unique_ptr<Running> owned = std::move(*it);
			it = active.erase(it);
			stopRunning(std::move(owned), false);
		}
	}

	/* 2. Calculer l'état des destinations qui ne tournent pas. */
	idleStatus.clear();
	std::vector<const Destination *> toStart;
	for (const Destination &dest : currentConfig.destinations) {
		const bool running = std::any_of(active.cbegin(), active.cend(),
						 [&](const auto &r) { return r->destination.uid == dest.uid; });
		if (running) {
			continue;
		}
		DestinationStatus st;
		if (!dest.isComplete()) {
			st.state = DestinationState::Incomplete;
			st.message = text("Multistream.Status.Incomplete");
		} else if (wanted && dest.enabled && isMainStreamKey(dest)) {
			st.state = DestinationState::Duplicate;
			st.message = text("Multistream.Status.Duplicate");
		} else if (wanted && dest.enabled) {
			toStart.push_back(&dest);
		}
		idleStatus.insert(dest.uid, st);
	}

	/* 3. Démarrer les nouvelles sorties avec les encodeurs du stream principal. */
	if (!toStart.empty()) {
		OBSOutputAutoRelease mainOutput = obs_frontend_get_streaming_output();
		obs_encoder_t *videoEncoder = mainOutput ? obs_output_get_video_encoder2(mainOutput, 0) : nullptr;
		obs_encoder_t *audioEncoder = mainOutput ? obs_output_get_audio_encoder(mainOutput, 0) : nullptr;

		for (const Destination *dest : toStart) {
			if (!videoEncoder || !audioEncoder) {
				DestinationStatus st;
				st.state = DestinationState::Error;
				st.message = text("Multistream.Error.NoEncoder");
				idleStatus.insert(dest->uid, st);
				continue;
			}
			startDestination(*dest, videoEncoder, audioEncoder);
		}
	}

	if (active.empty()) {
		statsTimer.stop();
	} else if (!statsTimer.isActive()) {
		statsTimer.start();
	}
	emit statusChanged();
}

bool MultistreamManager::startDestination(const Destination &dest, obs_encoder_t *videoEncoder,
					  obs_encoder_t *audioEncoder)
{
	const PlatformInfo &info = platformInfo(dest.platform);
	const QByteArray baseName = QStringLiteral("multistream-%1").arg(dest.uid).toUtf8();

	OBSDataAutoRelease serviceSettings = obs_data_create();
	if (QLatin1String(info.serviceId) == QLatin1String("rtmp_common")) {
		obs_data_set_string(serviceSettings, "service", info.commonServiceName);
	}
	obs_data_set_string(serviceSettings, "server", dest.server.trimmed().toUtf8().constData());
	obs_data_set_string(serviceSettings, "key", dest.key.trimmed().toUtf8().constData());

	auto running = std::make_unique<Running>();
	running->destination = dest;
	running->serial = nextSerial++;
	running->service = obs_service_create_private(info.serviceId, baseName.constData(), serviceSettings);
	running->output = obs_output_create("rtmp_output", baseName.constData(), nullptr, nullptr);
	running->context = std::make_unique<SignalContext>(SignalContext{this, running->serial});

	if (!running->service || !running->output) {
		DestinationStatus st;
		st.state = DestinationState::Error;
		st.message = text("Multistream.Error.Generic");
		idleStatus.insert(dest.uid, st);
		destroyRunning(running.get());
		return false;
	}

	/* Réglages conseillés par la plateforme (débit max, intervalle d'images clés) :
	 * on ne les applique pas aux encodeurs partagés, on se contente de les journaliser. */
	obs_output_set_video_encoder(running->output, videoEncoder);
	obs_output_set_audio_encoder(running->output, audioEncoder, 0);
	obs_output_set_service(running->output, running->service);
	obs_output_set_reconnect_settings(running->output, 20, 10);

	signal_handler_t *sh = obs_output_get_signal_handler(running->output);
	signal_handler_connect(sh, "start", onOutputStart, running->context.get());
	signal_handler_connect(sh, "stop", onOutputStop, running->context.get());
	signal_handler_connect(sh, "reconnect", onOutputReconnect, running->context.get());
	signal_handler_connect(sh, "reconnect_success", onOutputReconnectSuccess, running->context.get());

	running->status.state = DestinationState::Connecting;
	running->status.message = text("Multistream.Status.Connecting");

	blog(LOG_INFO, "[multistream] Démarrage vers %s (%s)", dest.displayName().toUtf8().constData(),
	     info.displayName);

	if (!obs_output_start(running->output)) {
		const char *err = obs_output_get_last_error(running->output);
		DestinationStatus st;
		st.state = DestinationState::Error;
		st.message = stopCodeMessage(OBS_OUTPUT_ERROR, QString::fromUtf8(err ? err : ""));
		idleStatus.insert(dest.uid, st);
		blog(LOG_WARNING, "[multistream] Échec du démarrage vers %s : %s",
		     dest.displayName().toUtf8().constData(), st.message.toUtf8().constData());
		destroyRunning(running.get());
		return false;
	}

	idleStatus.remove(dest.uid);
	active.push_back(std::move(running));
	return true;
}

void MultistreamManager::stopRunning(std::unique_ptr<Running> running, bool force)
{
	DestinationStatus st;
	idleStatus.insert(running->destination.uid, st);

	if (!running->output || !obs_output_active(running->output)) {
		destroyRunning(running.get());
		return;
	}
	blog(LOG_INFO, "[multistream] Arrêt de %s", running->destination.displayName().toUtf8().constData());
	/* La sortie est libérée quand son signal "stop" arrive. */
	Running *raw = running.get();
	stopping.push_back(std::move(running));
	if (force) {
		obs_output_force_stop(raw->output);
	} else {
		obs_output_stop(raw->output);
	}
}

void MultistreamManager::destroyRunning(Running *running)
{
	if (running->output) {
		signal_handler_t *sh = obs_output_get_signal_handler(running->output);
		signal_handler_disconnect(sh, "start", onOutputStart, running->context.get());
		signal_handler_disconnect(sh, "stop", onOutputStop, running->context.get());
		signal_handler_disconnect(sh, "reconnect", onOutputReconnect, running->context.get());
		signal_handler_disconnect(sh, "reconnect_success", onOutputReconnectSuccess, running->context.get());
		if (obs_output_active(running->output)) {
			obs_output_force_stop(running->output);
		}
		obs_output_release(running->output);
		running->output = nullptr;
	}
	if (running->service) {
		obs_service_release(running->service);
		running->service = nullptr;
	}
}

void MultistreamManager::handleOutputSignal(quint64 serial, const QString &signal, int code, const QString &error)
{
	/* Sortie en cours d'arrêt : on attend juste son "stop" pour la libérer. */
	auto stoppingIt =
		std::find_if(stopping.begin(), stopping.end(), [&](const auto &r) { return r->serial == serial; });
	if (stoppingIt != stopping.end()) {
		if (signal == QLatin1String("stop")) {
			destroyRunning(stoppingIt->get());
			stopping.erase(stoppingIt);
		}
		return;
	}

	auto activeIt = std::find_if(active.begin(), active.end(), [&](const auto &r) { return r->serial == serial; });
	if (activeIt == active.end()) {
		return;
	}
	Running *running = activeIt->get();

	DestinationStatus &st = running->status;
	if (signal == QLatin1String("start") || signal == QLatin1String("reconnect_success")) {
		st.state = DestinationState::Live;
		st.message = text("Multistream.Status.Live");
		running->lastBytes = obs_output_get_total_bytes(running->output);
		running->lastSampleNs = os_gettime_ns();
	} else if (signal == QLatin1String("reconnect")) {
		st.state = DestinationState::Reconnecting;
		st.message = text("Multistream.Status.Reconnecting");
		st.kbps = 0.0;
	} else if (signal == QLatin1String("stop")) {
		/* Arrêt imprévu (erreur réseau, clé refusée…). */
		const Destination dest = running->destination;
		DestinationStatus failed;
		if (code == OBS_OUTPUT_SUCCESS) {
			failed.state = DestinationState::Off;
		} else {
			failed.state = DestinationState::Error;
			failed.message = stopCodeMessage(code, error);
			blog(LOG_WARNING, "[multistream] %s s'est arrêté : %s", dest.displayName().toUtf8().constData(),
			     failed.message.toUtf8().constData());
		}
		destroyRunning(running);
		active.erase(activeIt);
		idleStatus.insert(dest.uid, failed);
	}
	emit statusChanged();
}

void MultistreamManager::updateStats()
{
	const uint64_t now = os_gettime_ns();
	for (auto &running : active) {
		if (running->status.state != DestinationState::Live) {
			continue;
		}
		const uint64_t bytes = obs_output_get_total_bytes(running->output);
		const uint64_t elapsed = now - running->lastSampleNs;
		if (elapsed > 0 && bytes >= running->lastBytes) {
			running->status.kbps =
				double(bytes - running->lastBytes) * 8.0 / 1000.0 / (double(elapsed) / 1000000000.0);
		}
		running->status.droppedFrames = obs_output_get_frames_dropped(running->output);
		running->lastBytes = bytes;
		running->lastSampleNs = now;
	}
	emit statusChanged();
}

/* Les signaux de sortie arrivent sur des threads de libobs : on repasse sur le thread Qt. */
#define FORWARD_SIGNAL(fn, name, withCode)                                                                      \
	void MultistreamManager::fn(void *data, calldata_t *cd)                                                 \
	{                                                                                                       \
		auto *ctx = static_cast<SignalContext *>(data);                                                 \
		int code = withCode ? (int)calldata_int(cd, "code") : 0;                                        \
		const char *err = nullptr;                                                                      \
		if (withCode) {                                                                                 \
			obs_output_t *output = (obs_output_t *)calldata_ptr(cd, "output");                      \
			err = output ? obs_output_get_last_error(output) : nullptr;                             \
		}                                                                                               \
		QString error = QString::fromUtf8(err ? err : "");                                              \
		QPointer<MultistreamManager> manager = ctx->manager;                                            \
		quint64 serial = ctx->serial;                                                                   \
		QMetaObject::invokeMethod(                                                                      \
			ctx->manager,                                                                           \
			[manager, serial, code, error]() {                                                     \
				if (manager)                                                                    \
					manager->handleOutputSignal(serial, QStringLiteral(name), code, error); \
			},                                                                                      \
			Qt::QueuedConnection);                                                                  \
	}

FORWARD_SIGNAL(onOutputStart, "start", false)
FORWARD_SIGNAL(onOutputStop, "stop", true)
FORWARD_SIGNAL(onOutputReconnect, "reconnect", false)
FORWARD_SIGNAL(onOutputReconnectSuccess, "reconnect_success", false)

#undef FORWARD_SIGNAL
