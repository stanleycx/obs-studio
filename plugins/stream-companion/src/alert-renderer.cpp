#include "alert-renderer.hpp"

#include <obs-module.h>

#include <QFont>
#include <QFontMetrics>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>

namespace {

QString text(const char *key)
{
	return QString::fromUtf8(obs_module_text(key));
}

QString glyphFor(AlertType type)
{
	switch (type) {
	case AlertType::Follow:
		return QStringLiteral("♥");
	case AlertType::Subscription:
		return QStringLiteral("★");
	case AlertType::GiftSub:
		return QStringLiteral("✦");
	case AlertType::Raid:
		return QStringLiteral("➜");
	case AlertType::Bits:
		return QStringLiteral("◆");
	case AlertType::Tip:
		return QStringLiteral("$");
	}
	return QStringLiteral("•");
}

QFont makeFont(const QString &family, int pixelSize, QFont::Weight weight)
{
	QFont font;
	if (!family.isEmpty()) {
		font.setFamily(family);
	}
	font.setPixelSize(qMax(1, pixelSize));
	font.setWeight(weight);
	font.setHintingPreference(QFont::PreferNoHinting);
	return font;
}

} // namespace

QString AlertRenderer::titleFor(AlertType type)
{
	switch (type) {
	case AlertType::Follow:
		return text("Alert.Title.Follow");
	case AlertType::Subscription:
		return text("Alert.Title.Sub");
	case AlertType::GiftSub:
		return text("Alert.Title.Gift");
	case AlertType::Raid:
		return text("Alert.Title.Raid");
	case AlertType::Bits:
		return text("Alert.Title.Bits");
	case AlertType::Tip:
		return text("Alert.Title.Tip");
	}
	return QString();
}

StreamAlert AlertRenderer::sampleAlert(AlertType type)
{
	StreamAlert alert;
	alert.type = type;
	alert.user = QStringLiteral("Stan");
	switch (type) {
	case AlertType::Subscription:
		alert.detail = text("Alert.Detail.Months").arg(12);
		alert.message = text("Alert.Sample.Message");
		break;
	case AlertType::GiftSub:
		alert.detail = text("Alert.Detail.GiftCount").arg(5);
		break;
	case AlertType::Raid:
		alert.detail = text("Alert.Detail.Viewers").arg(42);
		break;
	case AlertType::Bits:
		alert.detail = QStringLiteral("500 bits");
		alert.message = text("Alert.Sample.Message");
		break;
	case AlertType::Tip:
		alert.detail = QStringLiteral("5,00 €");
		alert.message = text("Alert.Sample.Message");
		break;
	case AlertType::Follow:
		break;
	}
	return alert;
}

QImage AlertRenderer::render(const StreamAlert &alert, const AlertStyle &style)
{
	const int w = qMax(200, style.width);
	const int h = qMax(80, style.height);
	QImage image(w, h, QImage::Format_ARGB32_Premultiplied);
	image.fill(Qt::transparent);

	QPainter p(&image);
	p.setRenderHint(QPainter::Antialiasing, true);
	p.setRenderHint(QPainter::TextAntialiasing, true);

	const qreal radius = qMin(22.0, h * 0.18);
	const QRectF card(1.0, 1.0, w - 2.0, h - 2.0);

	/* Fond : sombre, légèrement translucide, liseré discret. */
	QPainterPath cardPath;
	cardPath.addRoundedRect(card, radius, radius);
	QColor bg(0x12, 0x13, 0x18);
	bg.setAlpha(qBound(0, style.backgroundOpacity, 100) * 255 / 100);
	p.fillPath(cardPath, bg);

	/* Lueur d'accent en haut à gauche. */
	QRadialGradient glow(card.topLeft() + QPointF(h * 0.5, h * 0.5), h * 1.4);
	QColor glowColor = style.accent;
	glowColor.setAlpha(55);
	glow.setColorAt(0.0, glowColor);
	glow.setColorAt(1.0, Qt::transparent);
	p.fillPath(cardPath, glow);

	p.setPen(QPen(QColor(255, 255, 255, 22), 1.0));
	p.drawPath(cardPath);

	/* Pastille d'icône. */
	const qreal pad = h * 0.18;
	const qreal iconSize = h - pad * 2.0;
	const QRectF iconRect(card.left() + pad, card.top() + pad, iconSize, iconSize);
	QLinearGradient iconGradient(iconRect.topLeft(), iconRect.bottomRight());
	iconGradient.setColorAt(0.0, style.accent.lighter(130));
	iconGradient.setColorAt(1.0, style.accent.darker(120));
	QPainterPath iconPath;
	iconPath.addRoundedRect(iconRect, iconSize * 0.28, iconSize * 0.28);
	p.fillPath(iconPath, iconGradient);

	p.setPen(Qt::white);
	p.setFont(makeFont(style.fontFamily, int(iconSize * 0.46), QFont::Bold));
	p.drawText(iconRect, Qt::AlignCenter, glyphFor(alert.type));

	/* Textes. */
	const qreal textLeft = iconRect.right() + pad * 0.9;
	const qreal textWidth = card.right() - pad - textLeft;
	const bool hasMessage = !alert.message.trimmed().isEmpty();

	QFont titleFont = makeFont(style.fontFamily, int(h * 0.105), QFont::DemiBold);
	titleFont.setLetterSpacing(QFont::AbsoluteSpacing, h * 0.012);
	titleFont.setCapitalization(QFont::AllUppercase);
	const QFont nameFont = makeFont(style.fontFamily, int(h * 0.215), QFont::Bold);
	const QFont detailFont = makeFont(style.fontFamily, int(h * 0.15), QFont::Medium);
	const QFont messageFont = makeFont(style.fontFamily, int(h * 0.12), QFont::Normal);

	const QFontMetricsF titleMetrics(titleFont);
	const QFontMetricsF nameMetrics(nameFont);
	const QFontMetricsF messageMetrics(messageFont);

	const qreal gap = h * 0.04;
	qreal blockHeight = titleMetrics.height() + gap + nameMetrics.height();
	if (hasMessage) {
		blockHeight += gap + messageMetrics.height();
	}
	qreal y = card.top() + (card.height() - blockHeight) / 2.0;

	p.setFont(titleFont);
	p.setPen(style.accent.lighter(150));
	p.drawText(QRectF(textLeft, y, textWidth, titleMetrics.height()), Qt::AlignLeft | Qt::AlignVCenter,
		   titleMetrics.elidedText(titleFor(alert.type), Qt::ElideRight, textWidth));
	y += titleMetrics.height() + gap;

	const QString name = nameMetrics.elidedText(alert.user, Qt::ElideRight, textWidth * 0.7);
	p.setFont(nameFont);
	p.setPen(Qt::white);
	const QRectF nameRect(textLeft, y, textWidth, nameMetrics.height());
	p.drawText(nameRect, Qt::AlignLeft | Qt::AlignVCenter, name);

	if (!alert.detail.isEmpty()) {
		const qreal nameWidth = nameMetrics.horizontalAdvance(name);
		const QFontMetricsF detailMetrics(detailFont);
		const qreal detailLeft = textLeft + nameWidth + h * 0.08;
		const qreal detailWidth = textLeft + textWidth - detailLeft;
		if (detailWidth > h * 0.3) {
			p.setFont(detailFont);
			p.setPen(QColor(255, 255, 255, 150));
			p.drawText(QRectF(detailLeft, y, detailWidth, nameMetrics.height()),
				   Qt::AlignLeft | Qt::AlignVCenter,
				   detailMetrics.elidedText(QStringLiteral("· ") + alert.detail, Qt::ElideRight,
							    detailWidth));
		}
	}
	y += nameMetrics.height() + gap;

	if (hasMessage) {
		p.setFont(messageFont);
		p.setPen(QColor(255, 255, 255, 175));
		p.drawText(QRectF(textLeft, y, textWidth, messageMetrics.height()), Qt::AlignLeft | Qt::AlignVCenter,
			   messageMetrics.elidedText(alert.message.simplified(), Qt::ElideRight, textWidth));
	}

	p.end();
	return image;
}
