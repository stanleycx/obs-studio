#pragma once

#include <QJsonDocument>
#include <QJsonObject>
#include <QList>
#include <QNetworkAccessManager>
#include <QPair>
#include <QUrl>
#include <QUrlQuery>

#include <functional>

/* Petites aides autour de QNetworkAccessManager (thread de l'interface). */
namespace Http {

using Headers = QList<QPair<QByteArray, QByteArray>>;
/* status = code HTTP (0 si erreur réseau), body = JSON (objet vide sinon). */
using Callback = std::function<void(int status, const QJsonObject &body, const QString &error)>;

void get(QNetworkAccessManager *nam, const QUrl &url, const Headers &headers, QObject *context, Callback cb);
void postForm(QNetworkAccessManager *nam, const QUrl &url, const QUrlQuery &form, const Headers &headers,
	      QObject *context, Callback cb);
void postJson(QNetworkAccessManager *nam, const QUrl &url, const QJsonObject &json, const Headers &headers,
	      QObject *context, Callback cb);

QByteArray bearer(const QString &token);

} // namespace Http
