#include "websocket-client.hpp"

#include <QCryptographicHash>
#include <QRandomGenerator>
#include <QtEndian>

namespace {
constexpr quint8 kOpContinuation = 0x0;
constexpr quint8 kOpText = 0x1;
constexpr quint8 kOpBinary = 0x2;
constexpr quint8 kOpClose = 0x8;
constexpr quint8 kOpPing = 0x9;
constexpr quint8 kOpPong = 0xA;
constexpr qint64 kMaxMessage = 4 * 1024 * 1024;
} // namespace

WebSocketClient::WebSocketClient(QObject *parent) : QObject(parent) {}

WebSocketClient::~WebSocketClient()
{
	if (socket) {
		socket->disconnect(this);
		socket->abort();
	}
}

void WebSocketClient::open(const QUrl &target)
{
	close();
	url = target;
	handshakeDone = false;
	buffer.clear();
	fragment.clear();

	QByteArray raw(16, Qt::Uninitialized);
	for (char &c : raw) {
		c = char(QRandomGenerator::global()->bounded(256));
	}
	key = raw.toBase64();

	socket = new QSslSocket(this);
	connect(socket, &QSslSocket::encrypted, this, &WebSocketClient::onEncrypted);
	connect(socket, &QSslSocket::readyRead, this, &WebSocketClient::onReadyRead);
	connect(socket, &QSslSocket::disconnected, this, [this]() {
		handshakeDone = false;
		emit disconnected();
	});
	connect(socket, &QSslSocket::errorOccurred, this, [this]() { fail(socket->errorString()); });
	socket->connectToHostEncrypted(url.host(), quint16(url.port(443)));
}

void WebSocketClient::close()
{
	if (!socket) {
		return;
	}
	if (handshakeDone) {
		sendFrame(kOpClose, QByteArray());
	}
	socket->disconnect(this);
	socket->abort();
	socket->deleteLater();
	socket = nullptr;
	handshakeDone = false;
}

void WebSocketClient::fail(const QString &error)
{
	emit errorOccurred(error);
	if (socket) {
		socket->abort();
	}
}

void WebSocketClient::onEncrypted()
{
	QString path = url.path(QUrl::FullyEncoded);
	if (path.isEmpty()) {
		path = QStringLiteral("/");
	}
	if (url.hasQuery()) {
		path += QLatin1Char('?') + url.query(QUrl::FullyEncoded);
	}

	QByteArray request;
	request += "GET " + path.toUtf8() + " HTTP/1.1\r\n";
	request += "Host: " + url.host().toUtf8() + "\r\n";
	request += "Upgrade: websocket\r\n";
	request += "Connection: Upgrade\r\n";
	request += "Sec-WebSocket-Key: " + key + "\r\n";
	request += "Sec-WebSocket-Version: 13\r\n";
	request += "User-Agent: OBS-Stream-Companion\r\n\r\n";
	socket->write(request);
}

void WebSocketClient::onReadyRead()
{
	buffer.append(socket->readAll());

	if (!handshakeDone) {
		const qsizetype end = buffer.indexOf("\r\n\r\n");
		if (end < 0) {
			return;
		}
		const QByteArray header = buffer.left(end);
		buffer.remove(0, end + 4);

		const QByteArray expected =
			QCryptographicHash::hash(key + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11", QCryptographicHash::Sha1)
				.toBase64();
		if (!header.startsWith("HTTP/1.1 101") || !header.contains(expected)) {
			fail(QStringLiteral("WebSocket handshake refusé"));
			return;
		}
		handshakeDone = true;
		emit connected();
	}
	processFrames();
}

void WebSocketClient::processFrames()
{
	while (buffer.size() >= 2) {
		const quint8 b0 = quint8(buffer[0]);
		const quint8 b1 = quint8(buffer[1]);
		const bool fin = b0 & 0x80;
		const quint8 opcode = b0 & 0x0F;
		const bool masked = b1 & 0x80;
		qint64 length = b1 & 0x7F;
		qsizetype offset = 2;

		if (length == 126) {
			if (buffer.size() < 4) {
				return;
			}
			length = qFromBigEndian<quint16>(buffer.constData() + 2);
			offset = 4;
		} else if (length == 127) {
			if (buffer.size() < 10) {
				return;
			}
			length = qint64(qFromBigEndian<quint64>(buffer.constData() + 2));
			offset = 10;
		}
		if (length < 0 || length > kMaxMessage) {
			fail(QStringLiteral("Message WebSocket trop grand"));
			return;
		}
		QByteArray mask;
		if (masked) {
			if (buffer.size() < offset + 4) {
				return;
			}
			mask = buffer.mid(offset, 4);
			offset += 4;
		}
		if (buffer.size() < offset + length) {
			return;
		}

		QByteArray payload = buffer.mid(offset, length);
		buffer.remove(0, offset + length);
		if (masked) {
			for (qsizetype i = 0; i < payload.size(); ++i) {
				payload[i] = char(payload[i] ^ mask[i % 4]);
			}
		}

		switch (opcode) {
		case kOpText:
		case kOpBinary:
		case kOpContinuation:
			fragment.append(payload);
			if (fragment.size() > kMaxMessage) {
				fail(QStringLiteral("Message WebSocket trop grand"));
				return;
			}
			if (fin) {
				const QByteArray message = fragment;
				fragment.clear();
				emit textMessageReceived(QString::fromUtf8(message));
			}
			break;
		case kOpPing:
			sendFrame(kOpPong, payload);
			break;
		case kOpClose:
			sendFrame(kOpClose, QByteArray());
			if (socket) {
				socket->disconnectFromHost();
			}
			return;
		default:
			break;
		}
	}
}

void WebSocketClient::sendText(const QString &text)
{
	sendFrame(kOpText, text.toUtf8());
}

void WebSocketClient::sendFrame(quint8 opcode, const QByteArray &payload)
{
	if (!socket || !handshakeDone) {
		return;
	}

	QByteArray frame;
	frame.append(char(0x80 | opcode));
	const qint64 len = payload.size();
	if (len < 126) {
		frame.append(char(0x80 | len));
	} else if (len < 65536) {
		frame.append(char(0x80 | 126));
		frame.append(char((len >> 8) & 0xFF));
		frame.append(char(len & 0xFF));
	} else {
		frame.append(char(0x80 | 127));
		for (int i = 7; i >= 0; --i) {
			frame.append(char((len >> (8 * i)) & 0xFF));
		}
	}

	/* Les frames client doivent être masquées (RFC 6455 §5.3). */
	const quint32 maskValue = QRandomGenerator::global()->generate();
	char mask[4];
	qToBigEndian(maskValue, mask);
	frame.append(mask, 4);
	for (qint64 i = 0; i < len; ++i) {
		frame.append(char(payload[i] ^ mask[i % 4]));
	}
	socket->write(frame);
}
