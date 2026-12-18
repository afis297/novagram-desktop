/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "api/api_transcribes.h"

#include "api/api_text_entities.h"
#include "apiwrap.h"
#include "data/data_channel.h"
#include "data/data_document.h"
#include "data/data_document_media.h"
#include "data/data_file_origin.h"
#include "data/data_peer.h"
#include "data/data_session.h"
#include "history/history.h"
#include "history/history_item.h"
#include "history/history_item_helpers.h"
#include "lang/lang_keys.h"
#include "main/main_account.h"
#include "main/main_app_config.h"
#include "main/main_session.h"
#include "main/main_session_settings.h"
#include "novagram/novagram_options.h"
#include "settings/sections/settings_dictation.h"
#include "speech/speech_settings.h"
#include "speech/speech_transcriber.h"
#include "spellcheck/spellcheck_types.h"
#include "ui/layers/generic_box.h"
#include "ui/toast/toast.h"
#include "window/window_session_controller.h"

#include <QtCore/QFile>
#include <memory>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QJsonValue>
#include <QtCore/QRegularExpression>
#include <QtCore/QUrl>
#include <QtNetwork/QHttpMultiPart>
#include <QtNetwork/QNetworkAccessManager>
#include <QtNetwork/QNetworkReply>
#include <QtNetwork/QNetworkRequest>

namespace Api {
namespace {

constexpr auto kShownTextLimit = 0x8000; // Ui::Text::String parses no more

[[nodiscard]] DocumentData *ItemDocument(not_null<HistoryItem*> item) {
	const auto media = item->media();
	return media ? media->document() : nullptr;
}

[[nodiscard]] int Milliseconds(float64 seconds) {
	return int(base::SafeRound(seconds * 1000.));
}

[[nodiscard]] QString FormatSttError(
		int status,
		QNetworkReply::NetworkError netErr,
		const QString &errStr,
		const QByteArray &raw,
		const QString &endpoint) {
	QString msg, errCode, errType;
	const auto doc = QJsonDocument::fromJson(raw);
	if (doc.isObject()) {
		const auto obj = doc.object();
		const auto err = obj.value(u"error"_q);
		if (err.isObject()) {
			const auto eo = err.toObject();
			msg = eo.value(u"message"_q).toString();
			errCode = eo.value(u"code"_q).toString();
			errType = eo.value(u"type"_q).toString();
		} else if (err.isString()) {
			msg = err.toString();
		}
		if (msg.isEmpty()) {
			msg = obj.value(u"message"_q).toString();
		}
	}
	if (msg.isEmpty()) {
		msg = QString::fromUtf8(raw);
		msg.remove(QRegularExpression(u"<[^>]*>"_q));
		msg = msg.simplified();
	}
	if (msg.size() > 260) {
		msg = msg.left(260) + u"…"_q;
	}
	const auto lower = (msg + u" "_q + errCode + u" "_q + errType).toLower();
	const auto groq = endpoint.contains(u"api.groq.com"_q, Qt::CaseInsensitive);
	const auto geoBlock = lower.contains(u"unsupported_country"_q)
		|| lower.contains(u"country"_q)
		|| lower.contains(u"region"_q)
		|| lower.contains(u"territory"_q)
		|| lower.contains(u"location"_q)
		|| lower.contains(u"not available in your"_q)
		|| lower.contains(u"not supported in your"_q)
		|| lower.contains(u"geo"_q);
	const auto statusText = (status > 0)
		? u"HTTP %1"_q.arg(status)
		: u"сеть"_q;
	auto detail = QString();
	if (!msg.isEmpty()) {
		detail = u" Детали: "_q + msg;
		if (!errCode.isEmpty()) {
			detail += u" [код: "_q + errCode + u"]"_q;
		}
	} else if (!errCode.isEmpty()) {
		detail = u" [код: "_q + errCode + u"]"_q;
	}
	if (status == 401
		|| lower.contains(u"invalid_api_key"_q)
		|| lower.contains(u"authentication"_q)) {
		return u"STT: неверный или отсутствующий API-ключ (%1)."_q.arg(statusText) + detail;
	}
	if (geoBlock) {
		return u"STT: запрос заблокирован по стране/региону (%1)."_q.arg(statusText) + detail;
	}
	if (groq && (status == 403 || status == 451)) {
		return u"STT: Groq отклонил запрос (HTTP %1), возможно ограничение по стране/региону."_q.arg(status) + detail;
	}
	if (status == 429 || lower.contains(u"rate_limit"_q)) {
		return u"STT: превышен лимит запросов (%1)."_q.arg(statusText) + detail;
	}
	if (status >= 400) {
		return u"STT: ошибка API (%1)."_q.arg(statusText) + detail;
	}
	if (netErr != QNetworkReply::NoError) {
		return u"STT: ошибка сети (%1)."_q.arg(errStr) + detail;
	}
	return u"STT: ошибка запроса (%1)."_q.arg(statusText) + detail;
}

void AppendUnits(
		Transcribes::Entry &entry,
		const std::vector<Speech::Transcriber::Unit> &units) {
	for (const auto &unit : units) {
		if (!entry.result.isEmpty() && !unit.join) {
			entry.result.append(QChar(' '));
		}
		const auto from = int(entry.result.size());
		entry.result.append(unit.text);
		entry.units.push_back({
			.from = from,
			.till = int(entry.result.size()),
			.startMs = Milliseconds(unit.start),
			.endMs = Milliseconds(unit.end),
		});
	}
}

void ShowDictationSettings(not_null<HistoryItem*> item) {
	const auto peer = item->history()->peer;
	if (const auto window = peer->session().tryResolveWindow(peer)) {
		window->show(Box(Settings::DictationBox, window->uiShow()));
	}
}

} // namespace

Transcribes::Transcribes(not_null<ApiWrap*> api)
: _session(&api->session())
, _api(&api->instance()) {
	crl::on_main(_session, [=] {
		Speech::VoiceOnDeviceValue(
			_session
		) | rpl::on_next([=](bool onDevice) {
			setOnDevice(onDevice);
		}, _session->lifetime());

		_session->account().sessionChanges(
		) | rpl::on_next([=] {
			_localId = FullMsgId();
			_local = nullptr;
		}, _session->lifetime());
	});
}

Transcribes::~Transcribes() = default;

bool Transcribes::isRated(not_null<HistoryItem*> item) const {
	const auto transcriptionId = entry(item).transcriptionId;
	return transcriptionId
		&& _session->settings().isTranscriptionRated(transcriptionId);
}

void Transcribes::rate(not_null<HistoryItem*> item, bool isGood) {
	const auto transcriptionId = entry(item).transcriptionId;
	if (!transcriptionId) {
		return;
	}
	_api.request(MTPmessages_RateTranscribedAudio(
		item->history()->peer->input(),
		MTP_int(item->id),
		MTP_long(transcriptionId),
		MTP_bool(isGood))).send();
	_session->settings().markTranscriptionAsRated(transcriptionId);
	_session->saveSettings();
}

bool Transcribes::freeFor(not_null<HistoryItem*> item) const {
	if (Novagram::OptionVoiceTranscribeMode.value() != 0) {
		return true;
	}
	if (const auto channel = item->history()->peer->asMegagroup()) {
		const auto owner = &channel->owner();
		return channel->levelHint() >= owner->groupFreeTranscribeLevel();
	}
	return false;
}

bool Transcribes::trialsSupport() {
	if (!_trialsSupport) {
		const auto count = _session->appConfig().get<int>(
			u"transcribe_audio_trial_weekly_number"_q,
			0);
		const auto until = _session->appConfig().get<int>(
			u"transcribe_audio_trial_cooldown_until"_q,
			0);
		_trialsSupport = (count > 0) || (until > 0);
	}
	return *_trialsSupport;
}

TimeId Transcribes::trialsRefreshAt() {
	if (_trialsRefreshAt < 0) {
		_trialsRefreshAt = _session->appConfig().get<int>(
			u"transcribe_audio_trial_cooldown_until"_q,
			0);
	}
	return _trialsRefreshAt;
}

int Transcribes::trialsCount() {
	if (_trialsCount < 0) {
		_trialsCount = _session->appConfig().get<int>(
			u"transcribe_audio_trial_weekly_number"_q,
			-1);
		return std::max(_trialsCount, 0);
	}
	return _trialsCount;
}

crl::time Transcribes::trialsMaxLengthMs() const {
	return 1000 * _session->appConfig().get<int>(
		u"transcribe_audio_trial_duration_max"_q,
		300);
}

void Transcribes::toggle(not_null<HistoryItem*> item) {
	const auto id = item->fullId();
	auto i = _map.find(id);
	if (i == _map.end()) {
		const auto mode = Novagram::OptionVoiceTranscribeMode.value();
		if (mode == 1) {
			transcribeOffline(item);
		} else if (mode == 2
			&& !Novagram::OptionSttApiUrl.value().trimmed().isEmpty()) {
			transcribeOnline(item);
		} else if (onDevice(item)) {
			transcribeLocally(item);
		} else {
			load(item);
		}
		_session->data().requestItemResize(item);
	} else if (i->second.local
		&& (i->second.pending || i->second.result.isEmpty())) {
		forget(id);
		_session->data().requestItemResize(item);
	} else if (!i->second.requestId) {
		i->second.shown = !i->second.shown;
		if (i->second.roundview) {
			_session->data().requestItemViewRefresh(item);
		}
		_session->data().requestItemResize(item);
	}
}

void Transcribes::toggleSummary(not_null<HistoryItem*> item) {
	const auto id = item->fullId();
	auto i = _summaries.find(id);
	if (i == _summaries.end()) {
		summarize(item);
	} else if (!i->second.loading) {
		auto &entry = i->second;
		if (entry.result.empty()) {
			summarize(item);
		} else {
			entry.shown = entry.premiumRequired ? false : !entry.shown;
			_session->data().requestItemResize(item);
			if (entry.shown) {
				_session->data().requestItemShowHighlight(item);
			}
		}
	}
}

const Transcribes::Entry &Transcribes::entry(
		not_null<HistoryItem*> item) const {
	static auto empty = Entry();
	const auto i = _map.find(item->fullId());
	return (i != _map.end()) ? i->second : empty;
}

bool Transcribes::onDevice(not_null<HistoryItem*> item) const {
	if (!_onDevice) {
		return false;
	}
	const auto document = ItemDocument(item);
	return document && document->isVoiceMessage();
}

const SummaryEntry &Transcribes::summary(
		not_null<const HistoryItem*> item) const {
	static const auto empty = SummaryEntry();
	const auto i = _summaries.find(item->fullId());
	return (i != _summaries.end()) ? i->second : empty;
}

void Transcribes::apply(const MTPDupdateTranscribedAudio &update) {
	const auto id = update.vtranscription_id().v;
	const auto i = _ids.find(id);
	if (i == _ids.end()) {
		return;
	}
	const auto j = _map.find(i->second);
	if (j == _map.end()) {
		return;
	}
	const auto text = qs(update.vtext());
	j->second.result = text;
	j->second.pending = update.is_pending();
	if (const auto item = _session->data().message(i->second)) {
		if (j->second.roundview) {
			_session->data().requestItemViewRefresh(item);
		}
		_session->data().requestItemResize(item);
	}
}

void Transcribes::load(not_null<HistoryItem*> item) {
	if (!item->isHistoryEntry() || item->isLocal()) {
		return;
	}
	const auto toggleRound = [](not_null<HistoryItem*> item, Entry &entry) {
		if (const auto media = item->media()) {
			if (const auto document = media->document()) {
				if (document->isVideoMessage()) {
					entry.roundview = true;
					document->owner().requestItemViewRefresh(item);
				}
			}
		}
	};
	const auto id = item->fullId();
	const auto requestId = _api.request(MTPmessages_TranscribeAudio(
		item->history()->peer->input(),
		MTP_int(item->id)
	)).done([=](const MTPmessages_TranscribedAudio &result) {
		const auto &data = result.data();

		{
			const auto trialsCountChanged = data.vtrial_remains_num()
				&& (_trialsCount != data.vtrial_remains_num()->v);
			if (trialsCountChanged) {
				_trialsCount = data.vtrial_remains_num()->v;
			}
			const auto refreshAtChanged = data.vtrial_remains_until_date()
				&& (_trialsRefreshAt != data.vtrial_remains_until_date()->v);
			if (refreshAtChanged) {
				_trialsRefreshAt = data.vtrial_remains_until_date()->v;
			}
			if (trialsCountChanged) {
				ShowTrialTranscribesToast(_trialsCount, _trialsRefreshAt);
			}
		}

		auto &entry = _map[id];
		entry.requestId = 0;
		entry.pending = data.is_pending();
		entry.result = qs(data.vtext());
		entry.transcriptionId = data.vtranscription_id().v;
		_ids.emplace(entry.transcriptionId, id);
		if (const auto item = _session->data().message(id)) {
			toggleRound(item, entry);
			_session->data().requestItemResize(item);
		}
	}).fail([=](const MTP::Error &error) {
		auto &entry = _map[id];
		entry.requestId = 0;
		entry.pending = false;
		entry.failed = true;
		if (error.type() == u"MSG_VOICE_TOO_LONG"_q) {
			entry.toolong = true;
		}
		if (const auto item = _session->data().message(id)) {
			toggleRound(item, entry);
			_session->data().requestItemResize(item);
		}
	}).send();
	const auto document = ItemDocument(item);
	auto &entry = _map.emplace(id).first->second;
	entry.requestId = requestId;
	entry.shown = true;
	entry.failed = false;
	entry.pending = false;
	entry.round = document && document->isVideoMessage();
}

void Transcribes::transcribeLocally(not_null<HistoryItem*> item) {
	if (!item->isHistoryEntry() || item->isLocal()) {
		return;
	} else if (const auto previous = _localId) {
		forget(previous);
		requestResize(previous);
	}
	const auto id = item->fullId();
	auto &entry = _map.emplace(id).first->second;
	entry.shown = true;
	entry.pending = true;
	entry.local = true;
	_localId = id;
	_local = std::make_unique<Speech::Transcriber>(
		ItemDocument(item),
		id,
		[=](std::vector<Speech::Transcriber::Unit> units) {
			auto &entry = _map[id];
			const auto shown = (entry.result.size() < kShownTextLimit);
			AppendUnits(entry, units);
			if (shown) {
				requestResize(id);
			}
		},
		[=](Speech::TranscriptionResult result) {
			localFinished(id, result);
		});
	_local->start();
}

void Transcribes::transcribeOffline(not_null<HistoryItem*> item) {
	if (!item->isHistoryEntry() || item->isLocal()) {
		return;
	}
	forget(item->fullId());
	transcribeLocally(item);
	requestResize(item->fullId());
}

void Transcribes::transcribeOnline(not_null<HistoryItem*> item) {
	if (!item->isHistoryEntry() || item->isLocal()) {
		return;
	}
	const auto rawDocument = ItemDocument(item);
	if (!rawDocument) {
		return;
	}
	const auto document = not_null(rawDocument);
	const auto endpoint = Novagram::OptionSttApiUrl.value().trimmed();
	if (endpoint.isEmpty()) {
		Ui::Toast::Show(u"Укажите STT API URL в настройках NovaGram"_q);
		return;
	}
	const auto id = item->fullId();
	const auto media = document->createMediaView();
	const auto readAudio = [=]() -> QByteArray {
		if (media) {
			const auto bytes = media->bytes();
			if (!bytes.isEmpty()) {
				return bytes;
			}
		}
		const auto path = document->filepath(true);
		if (!path.isEmpty()) {
			auto f = QFile(path);
			if (f.open(QIODevice::ReadOnly)) {
				return f.readAll();
			}
		}
		return {};
	};
	if (const auto bytes = readAudio(); !bytes.isEmpty()) {
		forget(id);
		sendOnlineTranscription(id, document, bytes);
		return;
	}

	// Download the voice message first, then send it to the online STT API.
	forget(id);
	auto &entry = _map.emplace(id).first->second;
	entry.shown = true;
	entry.pending = true;
	entry.failed = false;
	entry.round = document->isVideoMessage();
	requestResize(id);

	auto &life = _onlineLoads[id];
	life.destroy();
	const auto done = std::make_shared<bool>(false);
	const auto weak = base::make_weak(this);
	_session->data().documentLoadProgress(
	) | rpl::filter([=](not_null<DocumentData*> changed) {
		return changed == document;
	}) | rpl::on_next([=, weak] {
		if (*done || !weak) {
			return;
		}
		const auto it = _map.find(id);
		if (it == _map.end() || !it->second.pending) {
			return;
		}
		const auto bytes = readAudio();
		if (bytes.isEmpty()) {
			if (document->loading()) {
				return;
			}
			*done = true;
			it->second.pending = false;
			it->second.failed = true;
			it->second.result = u"Не удалось скачать аудио"_q;
			Ui::Toast::Show(u"Не удалось скачать голосовое сообщение"_q);
			requestResize(id);
			return;
		}
		*done = true;
		sendOnlineTranscription(id, document, bytes);
	}, life);

	if (!document->loading()) {
		document->resetCancelled();
		document->save(id, QString());
	}
	if (!document->loading() && !*done) {
		const auto bytes = readAudio();
		if (!bytes.isEmpty()) {
			*done = true;
			forget(id);
			sendOnlineTranscription(id, document, bytes);
		} else {
			*done = true;
			auto &current = _map[id];
			current.pending = false;
			current.failed = true;
			current.result = u"Не удалось скачать аудио"_q;
			Ui::Toast::Show(u"Не удалось скачать голосовое сообщение"_q);
			requestResize(id);
		}
	}
}

void Transcribes::sendOnlineTranscription(
		FullMsgId id,
		not_null<DocumentData*> document,
		const QByteArray &audioBytes) {
	const auto endpoint = Novagram::OptionSttApiUrl.value().trimmed();
	if (endpoint.isEmpty()) {
		Ui::Toast::Show(u"Укажите STT API URL в настройках NovaGram"_q);
		return;
	}
	auto &entry = _map[id];
	entry.shown = true;
	entry.pending = true;
	entry.failed = false;
	entry.toolong = false;
	entry.unrecognized = false;
	entry.local = false;
	entry.round = document->isVideoMessage();
	entry.result.clear();
	entry.requestId = 0;
	requestResize(id);

	auto *nam = new QNetworkAccessManager();
	auto *multiPart = new QHttpMultiPart(QHttpMultiPart::FormDataType);

	QHttpPart filePart;
	const auto isVideo = document->isVideoMessage();
	filePart.setHeader(
		QNetworkRequest::ContentDispositionHeader,
		QVariant(isVideo
			? u"form-data; name=\"file\"; filename=\"round.mp4\""_q
			: u"form-data; name=\"file\"; filename=\"voice.ogg\""_q));
	filePart.setHeader(
		QNetworkRequest::ContentTypeHeader,
		QVariant(isVideo ? u"video/mp4"_q : u"audio/ogg"_q));
	filePart.setBody(audioBytes);
	multiPart->append(filePart);

	const auto model = Novagram::OptionSttModel.value().trimmed();
	if (!model.isEmpty()) {
		QHttpPart modelPart;
		modelPart.setHeader(
			QNetworkRequest::ContentDispositionHeader,
			QVariant(u"form-data; name=\"model\""_q));
		modelPart.setBody(model.toUtf8());
		multiPart->append(modelPart);
	}

	QNetworkRequest req((QUrl(endpoint)));
	req.setTransferTimeout(25000);
	const auto apiKey = Novagram::OptionSttApiKey.value().trimmed();
	if (!apiKey.isEmpty()) {
		req.setRawHeader("Authorization", "Bearer " + apiKey.toUtf8());
	}

	auto *reply = nam->post(req, multiPart);
	multiPart->setParent(reply);
	const auto session = _session;
	QObject::connect(
			reply,
			&QNetworkReply::finished,
			[=, guard = base::make_weak(this)] {
		const auto raw = reply->readAll();
		const auto err = reply->error();
		const auto errStr = reply->errorString();
		const auto status = reply->attribute(
			QNetworkRequest::HttpStatusCodeAttribute).toInt();
		reply->deleteLater();
		nam->deleteLater();
		if (!guard) {
			return;
		}
		const auto it = _map.find(id);
		if (it == _map.end()) {
			return;
		}
		it->second.pending = false;
		const auto ok = (err == QNetworkReply::NoError)
			&& (status >= 200 && status < 300);
		if (!ok) {
			it->second.failed = true;
			it->second.result = FormatSttError(
				status, err, errStr, raw, endpoint);
			Ui::Toast::Show(it->second.result);
		} else {
			const auto doc = QJsonDocument::fromJson(raw);
			QString text;
			if (doc.isObject()) {
				text = doc.object().value(u"text"_q).toString().trimmed();
				if (doc.object().contains(u"error"_q)) {
					it->second.failed = true;
					it->second.result = FormatSttError(
						status, err, errStr, raw, endpoint);
					Ui::Toast::Show(it->second.result);
				} else {
					it->second.result = text.isEmpty()
						? u"[Пусто]"_q
						: text;
				}
			} else {
				it->second.failed = true;
				it->second.result = FormatSttError(
					status, err, errStr, raw, endpoint);
				Ui::Toast::Show(it->second.result);
			}
		}
		if (const auto msg = session->data().message(id)) {
			if (it->second.roundview) {
				session->data().requestItemViewRefresh(msg);
			}
			session->data().requestItemResize(msg);
		}
	});
}

void Transcribes::localFinished(
		FullMsgId id,
		Speech::TranscriptionResult result) {
	using Result = Speech::TranscriptionResult;
	_localId = FullMsgId();
	_local = nullptr;
	auto &entry = _map[id];
	entry.pending = false;
	if (result == Result::Done) {
		entry.unrecognized = entry.result.isEmpty();
	} else if (result == Result::TooLong) {
		entry.failed = true;
		entry.toolong = true;
	} else {
		_map.remove(id);
	}
	if (const auto item = _session->data().message(id)) {
		_session->data().requestItemResize(item);
		if (result == Result::Unavailable) {
			ShowDictationSettings(item);
		}
	}
}

void Transcribes::setOnDevice(bool onDevice) {
	if (_onDevice == onDevice) {
		return;
	}
	_onDevice = onDevice;
	auto forgotten = std::vector<FullMsgId>();
	for (const auto &[id, entry] : _map) {
		if (!entry.round && entry.local != onDevice) {
			forgotten.push_back(id);
		}
	}
	for (const auto &id : forgotten) {
		forget(id);
	}
	if (_session->premium()) {
		for (const auto &id : forgotten) {
			requestResize(id);
		}
	} else {
		_session->data().requestVoiceMessagesResize();
	}
}

void Transcribes::forget(FullMsgId id) {
	const auto load = _onlineLoads.find(id);
	if (load != _onlineLoads.end()) {
		load->second.destroy();
		_onlineLoads.erase(load);
	}
	const auto entry = _map.take(id);
	if (!entry) {
		return;
	} else if (entry->requestId) {
		_api.request(entry->requestId).cancel();
	}
	if (entry->transcriptionId) {
		_ids.remove(entry->transcriptionId);
	}
	if (_localId == id) {
		_localId = FullMsgId();
		_local = nullptr;
	}
}

void Transcribes::requestResize(FullMsgId id) {
	if (const auto item = _session->data().message(id)) {
		_session->data().requestItemResize(item);
	}
}

void Transcribes::summarize(not_null<HistoryItem*> item) {
	if (!item->isHistoryEntry() || item->isLocal()) {
		return;
	}

	const auto id = item->fullId();
	const auto translatedTo = item->history()->translatedTo();
	const auto langCode = translatedTo
		? translatedTo.twoLetterCode()
		: QString();
	const auto requestId = _api.request(MTPmessages_SummarizeText(
		langCode.isEmpty()
			? MTP_flags(0)
			: MTP_flags(MTPmessages_summarizeText::Flag::f_to_lang),
		item->history()->peer->input(),
		MTP_int(item->id),
		langCode.isEmpty() ? MTPstring() : MTP_string(langCode),
		MTPstring() // tone
	)).done([=](const MTPTextWithEntities &result) {
		const auto &data = result.data();
		auto &entry = _summaries[id];
		entry.requestId = 0;
		entry.loading = false;
		entry.premiumRequired = false;
		entry.languageId = translatedTo;
		entry.result = TextWithEntities(
			qs(data.vtext()),
			Api::EntitiesFromMTP(_session, data.ventities().v));
		if (const auto item = _session->data().message(id)) {
			_session->data().requestItemTextRefresh(item);
			_session->data().requestItemShowHighlight(item);
		}
	}).fail([=](const MTP::Error &error) {
		auto &entry = _summaries[id];
		if (error.type() == u"SUMMARY_FLOOD_PREMIUM"_q) {
			entry.premiumRequired = true;
		}
		entry.requestId = 0;
		entry.shown = false;
		entry.loading = false;
		if (const auto item = _session->data().message(id)) {
			_session->data().requestItemTextRefresh(item);
		}
	}).send();

	auto &entry = _summaries.emplace(id).first->second;
	entry.requestId = requestId;
	entry.shown = true;
	entry.loading = true;

	item->setHasSummaryEntry();
	_session->data().requestItemResize(item);
}

void Transcribes::checkSummaryToTranslate(FullMsgId id) {
	const auto i = _summaries.find(id);
	if (i == _summaries.end() || i->second.result.empty()) {
		return;
	}
	const auto item = _session->data().message(id);
	if (!item) {
		return;
	}
	const auto translatedTo = item->history()->translatedTo();
	if (i->second.languageId != translatedTo) {
		i->second.result = tr::lng_contacts_loading(tr::now, tr::italic);
		summarize(item);
	}
}

} // namespace Api
