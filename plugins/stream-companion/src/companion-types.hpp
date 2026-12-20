#pragma once

#include <QColor>
#include <QString>
#include <QStringList>

/* Rôle de l'auteur d'un message, du plus faible au plus fort.
 * 0 n'est pas une valeur valide (cf. CODESTYLE.md). */
enum class ChatRole {
	Everyone = 1,
	Subscriber = 2,
	Vip = 3,
	Moderator = 4,
	Broadcaster = 5,
};

/* Plateformes de chat gérées. 0 n'est pas valide (cf. CODESTYLE.md). */
enum class Platform {
	Twitch = 1,
	YouTube = 2,
	Kick = 3,
};

constexpr Platform kAllPlatforms[] = {Platform::Twitch, Platform::YouTube, Platform::Kick};

QString platformKey(Platform platform);  /* "twitch", "youtube", "kick" */
QString platformName(Platform platform); /* "Twitch", "YouTube", "Kick" */
bool platformFromKey(const QString &key, Platform *out);

struct ChatMessage {
	Platform platform = Platform::Twitch;
	QString login;
	QString displayName;
	QColor color;
	QString text;
	ChatRole role = ChatRole::Everyone;
	QStringList badges;
	bool isAction = false;     /* /me */
	bool isSystem = false;     /* message généré localement (statut, réponse du bot…) */
	bool isSelf = false;       /* envoyé depuis le dock */
	bool isHistory = false;    /* historique chargé à la connexion : pas de commandes */
	bool allPlatforms = false; /* envoyé sur toutes les plateformes depuis le dock */
};

enum class AlertType {
	Follow = 1,
	Subscription = 2,
	GiftSub = 3,
	Raid = 4,
	Bits = 5,
	Tip = 6, /* Super Chat YouTube, Kicks… */
};

struct StreamAlert {
	Platform platform = Platform::Twitch;
	AlertType type = AlertType::Follow;
	QString user;    /* nom affiché de la personne */
	QString detail;  /* ex. "12 mois", "42 viewers", "500 bits" */
	QString message; /* message éventuel laissé avec le sub/les bits */
};
