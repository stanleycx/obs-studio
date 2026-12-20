#include "http-util.hpp"

#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPointer>

namespace {

void finish(QNetworkReply *reply, QObject *context, Http::Callback cb)
{
	QPointer<QObject> guard(context);
	QObject::connect(reply, &QNetworkReply::finished, context, [reply, guard, cb]() {
		reply->deleteLater();
		if (!guard) {
			return;
		}
		const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
		const QByteArray data = reply->readAll();
		QJsonObject body = QJsonDocument::fromJson(data).object();
		QString error;
		if (reply->error() != QNetworkReply::NoError) {
			error = body.value("message").toString();
			if (error.isEmpty()) {
				error = body.value("error_description").toString();
			}
			if (error.isEmpty()) {
				error = body.value("error").toObject().value("message").toString();
			}
			if (error.isEmpty()) {
				error = reply->errorString();
			}
		}
		cb(status, body, error);
	});
}

QNetworkRequest makeRequest(const QUrl &url, const Http::Headers &headers)
{
	QNetworkRequest request(url);
	request.setRawHeader("User-Agent", "OBS-Stream-Companion");
	request.setTransferTimeout(20000);
	for (const auto &header : headers) {
		request.setRawHeader(header.first, header.second);
	}
	return request;
}

} // namespace

void Http::get(QNetworkAccessManager *nam, const QUrl &url, const Headers &headers, QObject *context, Callback cb)
{
	finish(nam->get(makeRequest(url, headers)), context, std::move(cb));
}

void Http::postForm(QNetworkAccessManager *nam, const QUrl &url, const QUrlQuery &form, const Headers &headers,
		    QObject *context, Callback cb)
{
	QNetworkRequest request = makeRequest(url, headers);
	request.setHeader(QNetworkRequest::ContentTypeHeader, "application/x-www-form-urlencoded");
	/* Encodage strict : QUrlQuery laisse passer « + », que les serveurs
	 * décodent en espace (problème avec certains codes/jetons). */
	QByteArray body;
	for (const auto &item : form.queryItems(QUrl::FullyDecoded)) {
		if (!body.isEmpty()) {
			body += '&';
		}
		body += QUrl::toPercentEncoding(item.first) + '=' + QUrl::toPercentEncoding(item.second);
	}
	finish(nam->post(request, body), context, std::move(cb));
}

void Http::postJson(QNetworkAccessManager *nam, const QUrl &url, const QJsonObject &json, const Headers &headers,
		    QObject *context, Callback cb)
{
	QNetworkRequest request = makeRequest(url, headers);
	request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
	finish(nam->post(request, QJsonDocument(json).toJson(QJsonDocument::Compact)), context, std::move(cb));
}

QByteArray Http::bearer(const QString &token)
{
	return "Bearer " + token.toUtf8();
}
