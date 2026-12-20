#include "chat-commands.hpp"

#include <obs-module.h>

void ChatCommandEngine::setCommands(const QList<ChatCommand> &newCommands, bool isEnabled)
{
	commands = newCommands;
	enabled = isEnabled;
}

std::optional<QString> ChatCommandEngine::handle(const ChatMessage &message, const QString &channel)
{
	if (!enabled || message.isSystem || message.isHistory || !message.text.startsWith(QLatin1Char('!'))) {
		return std::nullopt;
	}

	const QString text = message.text.trimmed();
	const qsizetype sp = text.indexOf(QLatin1Char(' '));
	const QString trigger = (sp < 0 ? text : text.left(sp)).toLower();
	const QString args = sp < 0 ? QString() : text.mid(sp + 1).trimmed();

	for (const ChatCommand &cmd : commands) {
		if (!cmd.enabled || cmd.trigger.toLower() != trigger) {
			continue;
		}
		if (static_cast<int>(message.role) < static_cast<int>(cmd.minRole)) {
			return std::nullopt;
		}

		/* Les modos et le streamer ne sont pas soumis au cooldown. */
		const QDateTime now = QDateTime::currentDateTimeUtc();
		const bool bypassCooldown = message.role >= ChatRole::Moderator || message.isSelf;
		/* Délai compté par plateforme : un !discord sur Twitch ne bloque pas YouTube. */
		const QString cooldownKey = platformKey(message.platform) + QLatin1Char(':') + trigger;
		const QDateTime last = lastUsed.value(cooldownKey);
		if (!bypassCooldown && last.isValid() && last.secsTo(now) < cmd.cooldownSeconds) {
			return std::nullopt;
		}

		lastUsed.insert(cooldownKey, now);
		const int count = usageCount.value(trigger) + 1;
		usageCount.insert(trigger, count);
		return expand(cmd, message, args, channel, count);
	}
	return std::nullopt;
}

QString ChatCommandEngine::expand(const ChatCommand &cmd, const ChatMessage &message, const QString &args,
				  const QString &channel, int count) const
{
	QString out = cmd.response;
	QString cleanArgs = args;
	if (cleanArgs.startsWith(QLatin1Char('@'))) {
		cleanArgs.remove(0, 1);
	}

	if (out.contains(QLatin1String("{commands}"))) {
		QStringList list;
		for (const ChatCommand &c : commands) {
			if (c.enabled && c.minRole == ChatRole::Everyone) {
				list.append(c.trigger);
			}
		}
		out.replace(QLatin1String("{commands}"), list.join(QLatin1String(" ")));
	}
	out.replace(QLatin1String("{user}"), message.displayName);
	out.replace(QLatin1String("{args}"), cleanArgs);
	out.replace(QLatin1String("{channel}"), channel);
	out.replace(QLatin1String("{platform}"), platformName(message.platform));
	out.replace(QLatin1String("{count}"), QString::number(count));
	out.replace(QLatin1String("{uptime}"), uptimeText());
	return out;
}

QString ChatCommandEngine::uptimeText() const
{
	if (!streamStart.isValid()) {
		return QString::fromUtf8(obs_module_text("Command.Offline"));
	}

	const qint64 secs = streamStart.secsTo(QDateTime::currentDateTimeUtc());
	const qint64 hours = secs / 3600;
	const qint64 minutes = (secs % 3600) / 60;
	if (hours > 0) {
		return QStringLiteral("%1 h %2 min").arg(hours).arg(minutes, 2, 10, QLatin1Char('0'));
	}
	return QStringLiteral("%1 min").arg(minutes);
}
