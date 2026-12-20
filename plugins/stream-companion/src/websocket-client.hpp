#pragma once

#include <QObject>
#include <QSslSocket>
#include <QTimer>
#include <QUrl>

/* Client WebSocket minimal (RFC 6455, frames texte uniquement) sur
 * QSslSocket. Qt WebSockets ne fait pas partie des dépendances d'OBS, et on
 * n'a besoin que de recevoir du JSON (Pusher pour Kick). */
class WebSocketClient : public QObject {
	Q_OBJECT

public:
	explicit WebSocketClient(QObject *parent = nullptr);
	~WebSocketClient() override;

	void open(const QUrl &url);
	void close();
	bool isOpen() const { return handshakeDone; }
	void sendText(const QString &text);

signals:
	void connected();
	void disconnected();
	void textMessageReceived(const QString &message);
	void errorOccurred(const QString &error);

private:
	void onEncrypted();
	void onReadyRead();
	void processFrames();
	void sendFrame(quint8 opcode, const QByteArray &payload);
	void fail(const QString &error);

	QSslSocket *socket = nullptr;
	QUrl url;
	QByteArray key;
	QByteArray buffer;
	QByteArray fragment;
	bool handshakeDone = false;
};
