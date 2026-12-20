#pragma once

#include "companion-types.hpp"

#include <QDateTime>
#include <QList>
#include <QObject>
#include <QPair>

/* Interface commune des clients de chat (Twitch, YouTube, Kick). */
class ChatPlatformClient : public QObject {
	Q_OBJECT

public:
	enum class State {
		Disconnected = 1,
		Connecting = 2,
		Connected = 3,
	};
	Q_ENUM(State)

	explicit ChatPlatformClient(QObject *parent = nullptr) : QObject(parent) {}

	virtual Platform platform() const = 0;
	virtual void stop() = 0;
	virtual bool canSend() const = 0;
	virtual bool sendMessage(const QString &text) = 0;

	State state() const { return currentState; }
	/* Libellé court affiché dans le dock (ex. "#stan", "Mon live"). */
	QString channelLabel() const { return label; }

signals:
	void stateChanged(Platform platform, ChatPlatformClient::State state, const QString &detail);
	void messageReceived(const ChatMessage &message);
	void alertReceived(const StreamAlert &alert);

protected:
	void setState(State state, const QString &detail = QString())
	{
		if (state == currentState && detail.isEmpty()) {
			return;
		}
		currentState = state;
		emit stateChanged(platform(), state, detail);
	}

	/* Certaines plateformes renvoient nos propres messages : on les retient
	 * pour ne pas les afficher deux fois (ils sont déjà affichés localement). */
	void rememberSent(const QString &text)
	{
		sent.append({text.trimmed(), QDateTime::currentDateTimeUtc()});
		while (sent.size() > 20) {
			sent.removeFirst();
		}
	}
	bool consumeEcho(const QString &text)
	{
		const QString clean = text.trimmed();
		const QDateTime now = QDateTime::currentDateTimeUtc();
		for (qsizetype i = 0; i < sent.size(); ++i) {
			if (sent[i].first == clean && sent[i].second.secsTo(now) < 120) {
				sent.removeAt(i);
				return true;
			}
		}
		return false;
	}

	QString label;

private:
	State currentState = State::Disconnected;
	QList<QPair<QString, QDateTime>> sent;
};
