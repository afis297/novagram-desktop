/*
This file is part of Novagram Desktop Client.
*/
#include "novagram/novagram_message_details.h"
#include "novagram/novagram_options.h"

#include "base/unixtime.h"
#include "data/data_document.h"
#include "data/data_media_types.h"
#include "data/data_peer.h"
#include "history/history.h"
#include "history/history_item.h"
#include "history/history_item_components.h"
#include "lang/lang_keys.h"
#include "ui/layers/generic_box.h"
#include "ui/toast/toast.h"
#include "ui/widgets/labels.h"
#include "ui/wrap/vertical_layout.h"
#include "window/window_session_controller.h"
#include "window/themes/window_theme.h"
#include "styles/style_boxes.h"
#include "styles/style_layers.h"

#include <QtCore/QDateTime>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QUrl>
#include <QtCore/QUrlQuery>
#include <QtGui/QClipboard>
#include <QtGui/QFontMetrics>
#include <QtGui/QGuiApplication>
#include <QtGui/QImage>
#include <QtGui/QPainter>
#include <QtGui/QPainterPath>
#include <QtNetwork/QNetworkAccessManager>
#include <QtNetwork/QNetworkReply>
#include <QtNetwork/QNetworkRequest>

namespace Novagram {
namespace {

[[nodiscard]] QString BuildDetails(not_null<HistoryItem*> item) {
	auto lines = QStringList();
	lines.append(u"ID: "_q + QString::number(item->id.bare));
	lines.append(u"Чат: "_q + QString::number(item->history()->peer->id.value));
	lines.append(u"Отправлено: "_q + base::unixtime::parse(
		item->date()).toString(u"dd.MM.yyyy HH:mm"_q));
	if (const auto edited = item->Get<HistoryMessageEdited>()) {
		if (edited->date) {
			lines.append(u"Изменено: "_q + base::unixtime::parse(
				edited->date).toString(u"dd.MM.yyyy HH:mm"_q));
		}
	}
	if (const auto from = item->from()) {
		lines.append(u"От: "_q + from->name());
	}
	if (const auto forwarded = item->Get<HistoryMessageForwarded>()) {
		if (const auto sender = forwarded->originalSender) {
			lines.append(u"Переслано от: "_q + sender->name());
		} else if (forwarded->originalHiddenSenderInfo) {
			lines.append(u"Переслано от: "_q
				+ forwarded->originalHiddenSenderInfo->name);
		}
		if (forwarded->originalDate) {
			lines.append(u"Дата оригинала: "_q + base::unixtime::parse(
				forwarded->originalDate).toString(u"dd.MM.yyyy HH:mm"_q));
		}
	}
	if (const auto media = item->media()) {
		if (const auto document = media->document()) {
			lines.append(u"Документ: "_q
				+ document->mimeString()
				+ u", "_q
				+ QString::number(document->size));
		} else if (media->photo()) {
			lines.append(u"Фото"_q);
		} else if (media->poll()) {
			lines.append(u"Опрос"_q);
		}
	}
	if (item->hasFailed()) {
		lines.append(u"Не отправлено"_q);
	}
	return lines.join('\n');
}

class DetailsBox final : public Ui::BoxContent {
public:
	DetailsBox(QWidget *parent, QString text)
	: _text(std::move(text)) {
	}

protected:
	void prepare() override {
		setTitle(rpl::single(u"Детали сообщения"_q));
		const auto content = setInnerWidget(
			object_ptr<Ui::VerticalLayout>(this),
			st::defaultScrollArea);
		content->add(
			object_ptr<Ui::FlatLabel>(
				content,
				_text,
				st::boxLabel),
			st::boxRowPadding);
		addButton(rpl::single(u"Закрыть"_q), [=] { closeBox(); });
		setDimensionsToContent(st::boxWideWidth, content);
	}

private:
	QString _text;
};

} // namespace

void ShowMessageDetails(
		Window::SessionController *controller,
		HistoryItem *item) {
	if (!controller || !item) {
		return;
	}
	controller->uiShow()->showBox(Box<DetailsBox>(BuildDetails(item)));
}

void CopyMessageShot(HistoryItem *item) {
	if (!item) {
		return;
	}
	const auto sender = item->from()
		? item->from()->name()
		: item->history()->peer->name();
	auto body = item->originalText().text.trimmed();
	if (body.isEmpty()) {
		body = u"[Медиа]"_q;
	}
	const auto timeStr = base::unixtime::parse(
		item->date()).toString(u"dd.MM.yyyy HH:mm"_q);

	const auto isDark = Window::Theme::IsNightMode();
	const auto bg = isDark ? QColor(0x16, 0x18, 0x1d) : QColor(0xf0, 0xf2, 0xf5);
	const auto card = isDark ? QColor(0x23, 0x26, 0x2f) : QColor(0xff, 0xff, 0xff);
	const auto accent = isDark ? QColor(0x64, 0xb5, 0xef) : QColor(0x2a, 0x7b, 0xd8);
	const auto fg = isDark ? QColor(0xf5, 0xf7, 0xfa) : QColor(0x18, 0x1a, 0x1f);
	const auto sub = isDark ? QColor(0x8e, 0x95, 0xa5) : QColor(0x6d, 0x75, 0x82);

	const int width = 760;
	const int outerPad = 32;
	const int innerPad = 24;
	const int textWidth = width - 2 * outerPad - 2 * innerPad;

	QFont titleFont(u"Sans"_q, 14, QFont::DemiBold);
	QFont bodyFont(u"Sans"_q, 13);
	QFont metaFont(u"Sans"_q, 10);

	QFontMetrics titleFm(titleFont);
	QFontMetrics bodyFm(bodyFont);
	QFontMetrics metaFm(metaFont);

	const auto textRect = bodyFm.boundingRect(
		QRect(0, 0, textWidth, 4000),
		Qt::TextWordWrap,
		body);
	const int cardHeight = innerPad
		+ titleFm.height() + 10
		+ textRect.height() + 14
		+ metaFm.height()
		+ innerPad;
	const int height = cardHeight + 2 * outerPad;

	QImage img(width, height, QImage::Format_ARGB32_Premultiplied);
	img.fill(bg);

	QPainter p(&img);
	p.setRenderHint(QPainter::Antialiasing, true);
	p.setRenderHint(QPainter::TextAntialiasing, true);

	QPainterPath path;
	path.addRoundedRect(
		QRectF(outerPad, outerPad, width - 2 * outerPad, cardHeight),
		18,
		18);
	p.fillPath(path, card);

	int y = outerPad + innerPad;
	p.setFont(titleFont);
	p.setPen(accent);
	p.drawText(outerPad + innerPad, y + titleFm.ascent(), sender);
	y += titleFm.height() + 10;

	p.setFont(bodyFont);
	p.setPen(fg);
	p.drawText(
		QRect(outerPad + innerPad, y, textWidth, textRect.height() + 4),
		Qt::TextWordWrap,
		body);
	y += textRect.height() + 14;

	p.setFont(metaFont);
	p.setPen(sub);
	p.drawText(
		outerPad + innerPad,
		y + metaFm.ascent(),
		timeStr + u"  •  NovaGram"_q);
	p.end();

	QGuiApplication::clipboard()->setImage(img);
	Ui::Toast::Show(u"Снимок сообщения скопирован"_q);
}

void TranslateMessage(
		Window::SessionController *controller,
		const QString &srcText) {
	if (!controller || srcText.trimmed().isEmpty()) {
		return;
	}
	const auto provider = std::clamp(OptionTranslateProvider.value(), 0, 2);
	auto targetLang = OptionTranslateTargetLang.value().trimmed();
	if (targetLang.isEmpty()) {
		targetLang = u"ru"_q;
	}
	const auto weak = base::make_weak(controller);
	auto *nam = new QNetworkAccessManager();
	QNetworkReply *reply = nullptr;

	if (provider == 1) {
		auto endpoint = OptionTranslateApiUrl.value().trimmed();
		if (endpoint.isEmpty() || endpoint.contains(u"openai.com"_q)) {
			endpoint = u"https://api-free.deepl.com/v2/translate"_q;
		}
		QNetworkRequest req((QUrl(endpoint)));
		req.setTransferTimeout(15000);
		req.setHeader(QNetworkRequest::ContentTypeHeader, u"application/json"_q);
		const auto key = OptionTranslateApiKey.value().trimmed();
		if (!key.isEmpty()) {
			req.setRawHeader("Authorization", "DeepL-Auth-Key " + key.toUtf8());
		}
		QJsonObject body;
		body.insert(u"text"_q, QJsonArray{ srcText });
		body.insert(u"target_lang"_q, targetLang.toUpper());
		reply = nam->post(req, QJsonDocument(body).toJson(QJsonDocument::Compact));
	} else if (provider == 2) {
		auto endpoint = OptionTranslateApiUrl.value().trimmed();
		if (endpoint.isEmpty()) {
			endpoint = u"https://api.openai.com/v1/chat/completions"_q;
		}
		QNetworkRequest req((QUrl(endpoint)));
		req.setTransferTimeout(20000);
		req.setHeader(QNetworkRequest::ContentTypeHeader, u"application/json"_q);
		const auto key = OptionTranslateApiKey.value().trimmed();
		if (!key.isEmpty()) {
			req.setRawHeader("Authorization", "Bearer " + key.toUtf8());
		}
		auto prompt = OptionTranslatePrompt.value().trimmed();
		if (prompt.isEmpty()) {
			prompt = u"Translate the following message into {lang}. Return only the translation."_q;
		}
		prompt.replace(u"{lang}"_q, targetLang);
		QJsonArray msgs;
		msgs.append(QJsonObject{
			{ u"role"_q, u"system"_q },
			{ u"content"_q, prompt },
		});
		msgs.append(QJsonObject{
			{ u"role"_q, u"user"_q },
			{ u"content"_q, srcText },
		});
		QJsonObject body;
		auto model = OptionTranslateModel.value().trimmed();
		body.insert(u"model"_q, model.isEmpty() ? u"gpt-4o-mini"_q : model);
		body.insert(u"messages"_q, msgs);
		reply = nam->post(req, QJsonDocument(body).toJson(QJsonDocument::Compact));
	} else {
		QUrl url(u"https://translate.googleapis.com/translate_a/single"_q);
		QUrlQuery q;
		q.addQueryItem(u"client"_q, u"gtx"_q);
		q.addQueryItem(u"sl"_q, u"auto"_q);
		q.addQueryItem(u"tl"_q, targetLang);
		q.addQueryItem(u"dt"_q, u"t"_q);
		q.addQueryItem(u"q"_q, srcText);
		url.setQuery(q);
		QNetworkRequest req(url);
		req.setTransferTimeout(8000);
		reply = nam->get(req);
	}

	QObject::connect(reply, &QNetworkReply::finished, [=] {
		const auto raw = reply->readAll();
		const auto err = reply->error();
		reply->deleteLater();
		nam->deleteLater();
		if (!weak) {
			return;
		}
		QString out;
		if (provider == 1) {
			const auto doc = QJsonDocument::fromJson(raw);
			const auto arr = doc.object().value(u"translations"_q).toArray();
			if (!arr.isEmpty()) {
				out = arr.at(0).toObject().value(u"text"_q).toString().trimmed();
			} else if (err != QNetworkReply::NoError) {
				out = doc.object().value(u"message"_q).toString();
			}
		} else if (provider == 2) {
			const auto doc = QJsonDocument::fromJson(raw);
			const auto choices = doc.object().value(u"choices"_q).toArray();
			if (!choices.isEmpty()) {
				out = choices.at(0).toObject().value(u"message"_q).toObject().value(u"content"_q).toString().trimmed();
			} else if (doc.object().contains(u"error"_q)) {
				out = doc.object().value(u"error"_q).toObject().value(u"message"_q).toString();
			}
		} else if (err == QNetworkReply::NoError) {
			const auto doc = QJsonDocument::fromJson(raw);
			if (doc.isArray() && !doc.array().isEmpty()) {
				for (const auto &seg : doc.array().at(0).toArray()) {
					if (seg.isArray() && !seg.toArray().isEmpty()) {
						out += seg.toArray().at(0).toString();
					}
				}
			}
		}
		if (out.isEmpty()) {
			Ui::Toast::Show(u"Не удалось перевести"_q);
			return;
		}
		weak->show(Box([=](not_null<Ui::GenericBox*> box) {
			box->setTitle(rpl::single(u"Перевод"_q));
			const auto lbl = box->addRow(
				object_ptr<Ui::FlatLabel>(box, out, st::boxLabel));
			lbl->setSelectable(true);
			box->addButton(rpl::single(u"Копировать"_q), [=] {
				QGuiApplication::clipboard()->setText(out);
				Ui::Toast::Show(u"Перевод скопирован"_q);
			});
			box->addButton(tr::lng_close(), [=] { box->closeBox(); });
		}));
	});
}

} // namespace Novagram
