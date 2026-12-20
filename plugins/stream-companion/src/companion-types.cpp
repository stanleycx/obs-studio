#include "companion-types.hpp"

QString platformKey(Platform platform)
{
	switch (platform) {
	case Platform::Twitch:
		return QStringLiteral("twitch");
	case Platform::YouTube:
		return QStringLiteral("youtube");
	case Platform::Kick:
		return QStringLiteral("kick");
	}
	return QString();
}

QString platformName(Platform platform)
{
	switch (platform) {
	case Platform::Twitch:
		return QStringLiteral("Twitch");
	case Platform::YouTube:
		return QStringLiteral("YouTube");
	case Platform::Kick:
		return QStringLiteral("Kick");
	}
	return QString();
}

bool platformFromKey(const QString &key, Platform *out)
{
	for (Platform p : kAllPlatforms) {
		if (platformKey(p) == key) {
			*out = p;
			return true;
		}
	}
	return false;
}
