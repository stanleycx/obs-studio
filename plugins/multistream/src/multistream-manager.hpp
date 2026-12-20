#pragma once

#include "multistream-config.hpp"

#include <obs.h>

#include <QHash>
#include <QObject>
#include <QTimer>

#include <memory>
#include <vector>

enum class DestinationState {
	Off,        /* multistream coupé, destination désactivée ou pas de live */
	Incomplete, /* URL ou clé manquante */
	Duplicate,  /* même clé que le stream principal : ignorée */
	Connecting,
	Live,
	Reconnecting,
	Error,
};

struct DestinationStatus {
	DestinationState state = DestinationState::Off;
	QString message;
	double kbps = 0.0;
	int droppedFrames = 0;
};

/*
 * Gère une sortie RTMP par destination. Les sorties réutilisent les encodeurs
 * vidéo et audio du stream principal : pas d'encodage supplémentaire, seulement
 * de la bande passante montante en plus.
 */
class MultistreamManager : public QObject {
	Q_OBJECT

public:
	explicit MultistreamManager(QObject *parent = nullptr);
	~MultistreamManager() override;

	static MultistreamManager *instance();

	const MultistreamConfig &config() const { return currentConfig; }
	void setConfig(const MultistreamConfig &config);
	void setEnabled(bool enabled);

	DestinationStatus status(const QString &uid) const;
	QString mainDestinationName() const;
	bool streamingActive() const { return streaming; }

	void onStreamingStarted();
	void onStreamingStopping();
	void shutdown();

signals:
	void configChanged();
	void statusChanged();

private:
	struct Running;
	struct SignalContext {
		MultistreamManager *manager;
		quint64 serial;
	};
	struct Running {
		Destination destination;
		/* Numéro unique : un signal en retard ne peut pas viser une autre sortie. */
		quint64 serial = 0;
		obs_output_t *output = nullptr;
		obs_service_t *service = nullptr;
		std::unique_ptr<SignalContext> context;
		DestinationStatus status;
		uint64_t lastBytes = 0;
		uint64_t lastSampleNs = 0;
	};

	void reconcile();
	bool startDestination(const Destination &dest, obs_encoder_t *videoEncoder, obs_encoder_t *audioEncoder);
	void stopRunning(std::unique_ptr<Running> running, bool force);
	void destroyRunning(Running *running);
	void handleOutputSignal(quint64 serial, const QString &signal, int code, const QString &error);
	void updateStats();
	bool isMainStreamKey(const Destination &dest) const;

	static void onOutputStart(void *data, calldata_t *cd);
	static void onOutputStop(void *data, calldata_t *cd);
	static void onOutputReconnect(void *data, calldata_t *cd);
	static void onOutputReconnectSuccess(void *data, calldata_t *cd);

	MultistreamConfig currentConfig;
	bool streaming = false;
	QHash<QString, DestinationStatus> idleStatus;
	std::vector<std::unique_ptr<Running>> active;
	std::vector<std::unique_ptr<Running>> stopping;
	QTimer statsTimer;
	quint64 nextSerial = 1;
};
