/*
This file is part of Novagram Desktop Client.
*/
#include "novagram/novagram_history.h"
#include "novagram/novagram_keep.h"
#include "novagram/novagram_keep_util.h"

#include "base/timer.h"
#include "base/weak_qptr.h"
#include "core/file_utilities.h"
#include "crl/crl_async.h"
#include "crl/crl_on_main.h"
#include "lang/lang_instance.h"
#include "lang/lang_keys.h"
#include "data/data_peer.h"
#include "data/data_session.h"
#include "history/history_item.h"
#include "main/main_session.h"
#include "ui/boxes/confirm_box.h"
#include "ui/layers/generic_box.h"
#include "ui/painter.h"
#include "ui/rp_widget.h"
#include "ui/toast/toast.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/labels.h"
#include "ui/wrap/vertical_layout.h"
#include "ui/vertical_list.h"
#include "window/window_session_controller.h"
#include "styles/style_boxes.h"
#include "styles/style_layers.h"
#include "styles/style_widgets.h"

#include <QtCore/QFileInfo>
#include <QtCore/QJsonValue>
#include <QtCore/QMutexLocker>
#include <QtGui/QClipboard>
#include <QtGui/QGuiApplication>
#include <QtGui/QImage>
#include <QtGui/QImageReader>

#include <algorithm>
#include <optional>

namespace Novagram::Archive {
namespace {

constexpr auto kPageSize = 30;

enum class BoxMode {
	Deleted,
	Edited,
};

[[nodiscard]] FullMsgId FullIdFromWire(qint64 wirePeer, qint64 messageId) {
	const auto internal = KeepDetail::FromWireValue(QJsonValue(QString::number(wirePeer)));
	return FullMsgId(
		PeerId(PeerIdHelper(internal)),
		MsgId(messageId));
}

[[nodiscard]] QString PeerName(
		Window::SessionController *controller,
		qint64 wirePeer) {
	const auto internal = KeepDetail::FromWireValue(QJsonValue(QString::number(wirePeer)));
	if (internal) {
		const auto peer = controller->session().data().peerLoaded(
			PeerId(PeerIdHelper(internal)));
		if (peer) {
			return peer->name();
		}
	}
	return wirePeer ? QString::number(wirePeer) : QString();
}

[[nodiscard]] QString SenderName(
		Window::SessionController *controller,
		qint64 wireFrom) {
	if (!wireFrom) {
		return QString();
	}
	const auto internal = KeepDetail::FromWireValue(QJsonValue(QString::number(wireFrom)));
	if (internal) {
		const auto peer = controller->session().data().peerLoaded(
			PeerId(PeerIdHelper(internal)));
		if (peer) {
			return peer->name();
		}
	}
	return QString::number(wireFrom);
}

[[nodiscard]] QString EffectiveMediaKind(const Snapshot &snapshot) {
	if (!snapshot.mediaKind.isEmpty()) {
		return snapshot.mediaKind;
	} else if (snapshot.mediaType == u"photo"_q) {
		return u"photo"_q;
	} else if (snapshot.mediaType == u"document"_q) {
		if (snapshot.mimeType.startsWith(u"audio/"_q)) return u"voice"_q;
		if (snapshot.mimeType.startsWith(u"image/"_q)) return u"image"_q;
		return u"document"_q;
	}
	return snapshot.mediaType;
}

[[nodiscard]] QString FormatDuration(qint32 seconds) {
	if (seconds <= 0) {
		return {};
	}
	return u"%1:%2"_q
		.arg(seconds / 60, 2, 10, QChar('0'))
		.arg(seconds % 60, 2, 10, QChar('0'));
}

[[nodiscard]] QString MediaLabel(
		const Snapshot &snapshot,
		const QString &kind,
		bool isRu) {
	const auto duration = FormatDuration(snapshot.mediaDuration);
	const auto suffix = duration.isEmpty()
		? QString()
		: u" · "_q + duration;
	const auto title = snapshot.mediaTitle;
	if (kind == u"voice"_q) {
		return (isRu ? u"Голосовое сообщение"_q : u"Voice message"_q) + suffix;
	} else if (kind == u"round"_q) {
		return (isRu ? u"Видеосообщение"_q : u"Video message"_q) + suffix;
	} else if (kind == u"photo"_q) {
		return isRu ? u"Фото"_q : u"Photo"_q;
	} else if (kind == u"image"_q) {
		return (isRu ? u"Изображение"_q : u"Image"_q)
			+ (title.isEmpty() ? QString() : u": "_q + title);
	} else if (kind == u"gif"_q) {
		return u"GIF"_q;
	} else if (kind == u"sticker"_q) {
		return isRu ? u"Стикер"_q : u"Sticker"_q;
	} else if (kind == u"webpage"_q) {
		return isRu ? u"Ссылка"_q : u"Link"_q;
	} else if (kind == u"poll"_q) {
		return isRu ? u"Опрос"_q : u"Poll"_q;
	} else if (kind == u"location"_q) {
		return isRu ? u"Геолокация"_q : u"Location"_q;
	} else if (kind == u"document"_q || kind == u"video"_q) {
		const auto base = kind == u"video"_q
			? (isRu ? u"Видео"_q : u"Video"_q)
			: (isRu ? u"Документ"_q : u"Document"_q);
		return base + (title.isEmpty() ? QString() : u": "_q + title);
	}
	return kind.isEmpty()
		? title
		: (title.isEmpty() ? kind : kind + u": "_q + title);
}

[[nodiscard]] QString EntryBodyText(
		const Snapshot &snapshot,
		bool isRu) {
	const auto kind = EffectiveMediaKind(snapshot);
	const auto media = MediaLabel(snapshot, kind, isRu);
	auto body = ParseText(snapshot).text;
	if (body.isEmpty()) {
		if (!media.isEmpty()) {
			body = u"[%1]"_q.arg(media);
		}
	} else if (!media.isEmpty()) {
		body += u"\n\n[%1]"_q.arg(media);
	}
	return body;
}

[[nodiscard]] bool HasStoredFileMedia(
		const Snapshot &snapshot,
		const QString &kind) {
	return snapshot.mediaType == u"photo"_q
		|| snapshot.mediaType == u"document"_q
		|| kind == u"photo"_q
		|| kind == u"image"_q
		|| kind == u"voice"_q
		|| kind == u"round"_q;
}

[[nodiscard]] bool IsImageMediaKind(const QString &kind) {
	return kind == u"photo"_q || kind == u"image"_q;
}

[[nodiscard]] QImage LoadDeletedPreview(const QString &path) {
	const auto info = QFileInfo(path);
	if (!info.isFile() || info.size() <= 0 || info.size() > 256LL * 1024 * 1024) {
		return {};
	}
	auto reader = QImageReader(path);
	if (!reader.canRead()) {
		return {};
	}
	reader.setAutoTransform(true);
	const auto size = reader.size();
	const auto limit = QSize(640, 360);
	if (size.isValid() && !size.isEmpty()
		&& (size.width() > limit.width()
			|| size.height() > limit.height())) {
		reader.setScaledSize(size.scaled(limit, Qt::KeepAspectRatio));
	}
	return reader.read();
}

class DeletedPhotoPreview final : public Ui::RpWidget {
public:
	DeletedPhotoPreview(QWidget *parent, const QString &path)
	: Ui::RpWidget(parent)
	, _path(path) {
		setFixedHeight(180);
		load();
	}

protected:
	void paintEvent(QPaintEvent *) override {
		auto p = QPainter(this);
		auto hq = PainterHighQualityEnabler(p);
		p.fillRect(rect(), st::windowBgOver);
		if (_image.isNull()) {
			return;
		}
		const auto scaled = _image.size().scaled(
			size(),
			Qt::KeepAspectRatio);
		auto target = QRect(QPoint(), scaled);
		target.moveCenter(rect().center());
		p.drawImage(target, _image);
	}

private:
	void load() {
		const auto weak = base::make_weak(this);
		const auto path = _path;
		crl::async([=] {
			auto image = LoadDeletedPreview(path);
			crl::on_main([=, image = std::move(image)]() mutable {
				if (const auto strong = weak.get()) {
					strong->_image = std::move(image);
					strong->update();
				}
			});
		});
	}

	QString _path;
	QImage _image;
};

class HistoryBox final : public Ui::BoxContent {
public:
	HistoryBox(
		QWidget*,
		Window::SessionController *controller,
		BoxMode mode,
		qint64 accountId,
		qint64 peerId,
		qint64 topicId,
		qint64 messageId,
		QString currentText);

protected:
	void prepare() override;

private:
	void reload();
	void copyAllEntries();
	void addEntry(const Snapshot &snapshot, qint64 recordId, bool deleted);
	void addMedia(const Snapshot &snapshot, const QString &kind);
	void addActions(
		const Snapshot &snapshot,
		qint64 recordId,
		bool deleted);

	Window::SessionController *_controller = nullptr;
	BoxMode _mode = BoxMode::Deleted;
	qint64 _accountId = 0;
	qint64 _peerId = 0;
	qint64 _topicId = 0;
	qint64 _messageId = 0;
	QString _currentText;
	bool _isRu = false;

	Ui::VerticalLayout *_content = nullptr;
	Ui::VerticalLayout *_rows = nullptr;
	Ui::InputField *_search = nullptr;
	QString _query;
	int _limit = kPageSize;
	base::Timer _searchTimer;
};

HistoryBox::HistoryBox(
	QWidget*,
	Window::SessionController *controller,
	BoxMode mode,
	qint64 accountId,
	qint64 peerId,
	qint64 topicId,
	qint64 messageId,
	QString currentText)
: _controller(controller)
, _mode(mode)
, _accountId(accountId)
, _peerId(peerId)
, _topicId(topicId)
, _messageId(messageId)
, _currentText(std::move(currentText))
, _isRu(Lang::Id().startsWith(u"ru"_q)) {
}

void HistoryBox::prepare() {
	const auto title = (_mode == BoxMode::Deleted)
		? (_isRu ? u"Удалённые сообщения"_q : u"Deleted messages"_q)
		: (_isRu ? u"История правок"_q : u"Edit history"_q);
	setTitle(rpl::single(title));

	if (_mode == BoxMode::Deleted) {
		addButton(
			rpl::single(_isRu ? u"Очистить"_q : u"Clear"_q),
			[=] {
				_controller->show(Ui::MakeConfirmBox({
					.text = _isRu
						? u"Очистить все сохранённые удалённые сообщения?"_q
						: u"Clear all saved deleted messages?"_q,
					.confirmed = [=] {
						ClearDeleted(
							_accountId,
							_peerId,
							_topicId > 0 ? _topicId : -1);
						_limit = kPageSize;
						reload();
						_controller->showToast(_isRu
							? u"Сохранённые удалённые очищены"_q
							: u"Saved deleted messages cleared"_q);
					},
					.confirmText = _isRu ? u"Очистить"_q : u"Clear"_q,
					.confirmStyle = &st::attentionBoxButton,
				}));
			});
	}
	addButton(tr::lng_close(), [=] { closeBox(); });

	_content = setInnerWidget(
		object_ptr<Ui::VerticalLayout>(this),
		st::defaultScrollArea);
	_content->add(object_ptr<Ui::FixedHeightWidget>(_content, 8));

	_search = _content->add(
		object_ptr<Ui::InputField>(
			_content,
			st::defaultInputField,
			rpl::single(_mode == BoxMode::Deleted
				? (_isRu ? u"Поиск по сохранённым..."_q : u"Search saved..."_q)
				: (_isRu ? u"Поиск по версиям..."_q : u"Search versions..."_q))),
		st::boxRowPadding);
	_search->changes() | rpl::on_next([=] {
		_searchTimer.callOnce(200);
	}, _search->lifetime());
	_searchTimer.setCallback([=] {
		_query = _search ? _search->getLastText().trimmed() : QString();
		_limit = kPageSize;
		reload();
	});
	const auto copyAll = _content->add(
		object_ptr<Ui::LinkButton>(
			_content,
			_isRu ? u"Копировать всё"_q : u"Copy all"_q,
			st::defaultLinkButton),
		st::boxRowPadding);
	copyAll->setClickedCallback([=] {
		copyAllEntries();
	});

	_rows = _content->add(
		object_ptr<Ui::VerticalLayout>(_content),
		st::boxRowPadding);
	setDimensionsToContent(st::boxWideWidth, _content);
	reload();
}

void HistoryBox::reload() {
	if (!_rows) {
		return;
	}
	_rows->clear();
	if (_mode == BoxMode::Deleted) {
		const auto records = QueryDeleted(
			_accountId,
			_peerId,
			_topicId > 0 ? _topicId : -1,
			_query,
			0,
			_limit + 1);
		const auto hasMore = records.size() > _limit;
		const auto count = std::min(int(records.size()), _limit);
		if (count == 0) {
			const auto emptyText = _query.isEmpty()
				? (_isRu
					? u"Сохранённых удалённых сообщений пока нет.\nВключите «Сохранять удалённые сообщения» в настройках NovaGram."_q
					: u"No saved deleted messages yet.\nEnable \"Keep deleted messages\" in NovaGram settings."_q)
				: (_isRu
					? u"Ничего не найдено по запросу."_q
					: u"Nothing found for this search."_q);
			_rows->add(
				object_ptr<Ui::FlatLabel>(
					_rows,
					emptyText,
					st::boxDividerLabel),
				st::defaultBoxDividerLabelPadding);
		}
		for (auto i = 0; i < count; ++i) {
			const auto &record = records[i];
			addEntry(record.snapshot, 0, true);
		}
		if (hasMore) {
			const auto more = _rows->add(
				object_ptr<Ui::LinkButton>(
					_rows,
					_isRu ? u"Показать ещё"_q : u"Show more"_q,
					st::defaultLinkButton),
				st::boxRowPadding);
			more->setClickedCallback([=] {
				_limit += kPageSize;
				reload();
			});
		}
	} else {
		const auto records = QueryEdits(
			_accountId,
			_peerId,
			_messageId,
			_query,
			0,
			_limit + 1);
		auto shown = 0;
		if (!_currentText.isEmpty()
			&& (_query.isEmpty()
				|| _currentText.contains(_query, Qt::CaseInsensitive))) {
			auto current = Snapshot();
			current.text = _currentText;
			addEntry(current, -1, false);
			shown++;
		}
		const auto count = std::min(int(records.size()), _limit);
		for (auto i = 0; i < count; ++i) {
			const auto &record = records[i];
			addEntry(record.snapshot, record.id, false);
			shown++;
		}
		if (shown == 0) {
			_rows->add(
				object_ptr<Ui::FlatLabel>(
					_rows,
					_query.isEmpty()
						? (_isRu ? u"Правок пока нет."_q : u"No edits yet."_q)
						: (_isRu ? u"Ничего не найдено по запросу."_q : u"Nothing found for this search."_q),
					st::boxDividerLabel),
				st::defaultBoxDividerLabelPadding);
		}
		if (records.size() > _limit) {
			const auto more = _rows->add(
				object_ptr<Ui::LinkButton>(
					_rows,
					_isRu ? u"Показать ещё"_q : u"Show more"_q,
					st::defaultLinkButton),
				st::boxRowPadding);
			more->setClickedCallback([=] {
				_limit += kPageSize;
				reload();
			});
		}
	}
	const auto width = st::boxWideWidth
		- st::boxRowPadding.left()
		- st::boxRowPadding.right();
	_rows->resizeToWidth(width);
	_content->resizeToWidth(st::boxWideWidth);
}

void HistoryBox::copyAllEntries() {
	auto out = QString();
	auto count = 0;
	const auto append = [&](const QString &header, const QString &body) {
		if (count > 0) {
			out += u"\n\n"_q;
		}
		if (!header.isEmpty()) {
			out += header + '\n';
		}
		out += body;
		++count;
	};
	if (_mode == BoxMode::Deleted) {
		const auto records = QueryDeleted(
			_accountId,
			_peerId,
			_topicId > 0 ? _topicId : -1,
			_query,
			0,
			0);
		for (const auto &record : records) {
			const auto &snapshot = record.snapshot;
			const auto sender = SenderName(_controller, snapshot.fromId);
			auto header = _isRu ? u"Удалено"_q : u"Deleted"_q;
			if (!sender.isEmpty()) {
				header += u" • "_q + sender;
			}
			header += u" • "_q + FormatTime(snapshot.date);
			if (snapshot.messageId) {
				header += u" • #"_q + QString::number(snapshot.messageId);
			}
			append(header, EntryBodyText(snapshot, _isRu));
		}
	} else {
		if (!_currentText.isEmpty()
			&& (_query.isEmpty()
				|| _currentText.contains(_query, Qt::CaseInsensitive))) {
			append(
				_isRu ? u"Сейчас в чате"_q : u"Current version"_q,
				_currentText);
		}
		const auto records = QueryEdits(
			_accountId,
			_peerId,
			_messageId,
			_query,
			0,
			0);
		for (const auto &record : records) {
			const auto &snapshot = record.snapshot;
			const auto header = (_isRu ? u"Версия"_q : u"Version"_q)
				+ u" #"_q + QString::number(record.id)
				+ u" • "_q + FormatTime(snapshot.editDate
					? snapshot.editDate
					: snapshot.date);
			append(header, EntryBodyText(snapshot, _isRu));
		}
	}
	QGuiApplication::clipboard()->setText(out);
	_controller->showToast(count
		? (_isRu
			? u"Скопировано записей: %1"_q.arg(count)
			: u"Copied entries: %1"_q.arg(count))
		: (_isRu ? u"Нечего копировать"_q : u"Nothing to copy"_q));
}

void HistoryBox::addEntry(
		const Snapshot &snapshot,
		qint64 recordId,
		bool deleted) {
	auto header = QString();
	if (!deleted || recordId == -1) {
		if (_mode == BoxMode::Edited && recordId == -1) {
			header = _isRu ? u"Сейчас в чате"_q : u"Current version"_q;
		}
	} else {
		const auto sender = SenderName(_controller, snapshot.fromId);
		header = _isRu ? u"Удалено"_q : u"Deleted"_q;
		if (!sender.isEmpty()) {
			header += u" • "_q + sender;
		}
		header += u" • "_q + FormatTime(snapshot.date);
		if (snapshot.messageId) {
			header += u" • #"_q + QString::number(snapshot.messageId);
		}
	}
	if (_mode == BoxMode::Edited && recordId != -1) {
		header = (_isRu ? u"Версия"_q : u"Version"_q)
			+ u" #"_q + QString::number(recordId)
			+ u" • "_q + FormatTime(snapshot.editDate
				? snapshot.editDate
				: snapshot.date);
	}
	if (!header.isEmpty()) {
		const auto label = _rows->add(
			object_ptr<Ui::FlatLabel>(
				_rows,
				header,
				st::defaultFlatLabel),
			style::margins(0, 8, 0, 2));
		label->setTextColorOverride(st::windowSubTextFg->c);
	}
	const auto kind = EffectiveMediaKind(snapshot);
	const auto mediaLabelText = MediaLabel(snapshot, kind, _isRu);
	auto bodyText = ParseText(snapshot);
	if (bodyText.text.isEmpty()) {
		if (!mediaLabelText.isEmpty()) {
			bodyText.text = u"[%1]"_q.arg(mediaLabelText);
		} else {
			bodyText.text = _isRu ? u"(пусто)"_q : u"(empty)"_q;
		}
	} else if (!mediaLabelText.isEmpty()) {
		bodyText.text += u"\n\n[%1]"_q.arg(mediaLabelText);
	}
	const auto body = _rows->add(
		object_ptr<Ui::FlatLabel>(_rows),
		style::margins(0, 0, 0, 2));
	body->setMarkedText(bodyText);
	body->setSelectable(true);
	if (_mode == BoxMode::Deleted && deleted && recordId == 0) {
		addMedia(snapshot, kind);
	}
	addActions(snapshot, recordId, deleted);
	Ui::AddSkip(_rows);
	Ui::AddDivider(_rows);
}

void HistoryBox::addMedia(const Snapshot &snapshot, const QString &kind) {
	if (!HasStoredFileMedia(snapshot, kind)) {
		return;
	}
	const auto account = snapshot.accountId
		? snapshot.accountId
		: _accountId;
	const auto file = FindDeletedMedia(
		snapshot,
		account,
		snapshot.peerId,
		snapshot.messageId);
	if (file.isEmpty()) {
		auto missing = _isRu
			? u"Файл медиа не найден"_q
			: u"Media file not found"_q;
		if (kind == u"voice"_q) {
			missing = _isRu
				? u"Файл голосового не найден"_q
				: u"Voice message file not found"_q;
		} else if (kind == u"round"_q) {
			missing = _isRu
				? u"Файл видеосообщения не найден"_q
				: u"Video message file not found"_q;
		} else if (kind == u"photo"_q) {
			missing = _isRu
				? u"Файл фото не найден"_q
				: u"Photo file not found"_q;
		} else if (kind == u"image"_q) {
			missing = _isRu
				? u"Файл изображения не найден"_q
				: u"Image file not found"_q;
		}
		const auto label = _rows->add(
			object_ptr<Ui::FlatLabel>(
				_rows,
				missing,
				st::boxDividerLabel),
			style::margins(0, 2, 0, 4));
		label->setTextColorOverride(st::windowSubTextFg->c);
		return;
	}
	if (IsImageMediaKind(kind)) {
		_rows->add(
			object_ptr<DeletedPhotoPreview>(_rows, file),
			style::margins(0, 4, 0, 4));
	}
	auto openText = _isRu ? u"Открыть файл"_q : u"Open file"_q;
	if (kind == u"photo"_q) {
		openText = _isRu ? u"Открыть фото"_q : u"Open photo"_q;
	} else if (kind == u"image"_q) {
		openText = _isRu ? u"Открыть изображение"_q : u"Open image"_q;
	} else if (kind == u"voice"_q) {
		openText = _isRu ? u"Воспроизвести голосовое"_q : u"Play voice message"_q;
	} else if (kind == u"round"_q) {
		openText = _isRu ? u"Воспроизвести видеосообщение"_q : u"Play video message"_q;
	}
	const auto open = _rows->add(
		object_ptr<Ui::LinkButton>(
			_rows,
			openText,
			st::defaultLinkButton),
		style::margins(0, 0, 0, 4));
	open->setClickedCallback([file] {
		if (QFileInfo(file).isFile()) {
			File::Launch(file);
		}
	});
	const auto showFolder = _rows->add(
		object_ptr<Ui::LinkButton>(
			_rows,
			_isRu ? u"Показать в папке"_q : u"Show in folder"_q,
			st::defaultLinkButton),
		style::margins(0, 0, 0, 4));
	showFolder->setClickedCallback([file] {
		if (QFileInfo(file).isFile()) {
			File::ShowInFolder(file);
		}
	});
}

void HistoryBox::addActions(
		const Snapshot &snapshot,
		qint64 recordId,
		bool deleted) {
	const auto copy = _rows->add(
		object_ptr<Ui::LinkButton>(
			_rows,
			_isRu ? u"Копировать текст"_q : u"Copy text"_q,
			st::defaultLinkButton),
		style::margins(0, 0, 0, 4));
	copy->setClickedCallback([=] {
		QGuiApplication::clipboard()->setText(snapshot.text);
		_controller->showToast(_isRu ? u"Скопировано"_q : u"Copied"_q);
	});
	if (_mode == BoxMode::Deleted && deleted && recordId == 0) {
		const auto remove = _rows->add(
			object_ptr<Ui::LinkButton>(
				_rows,
				_isRu ? u"Удалить из сохранённых"_q : u"Remove from saved"_q,
				st::defaultLinkButton),
			style::margins(0, 0, 0, 4));
		remove->setClickedCallback([=] {
			Novagram::Deleted::MarkLocalDeleted(
				FullIdFromWire(snapshot.peerId, snapshot.messageId),
				_accountId);
			reload();
		});
	} else if (_mode == BoxMode::Edited && recordId > 0) {
		const auto remove = _rows->add(
			object_ptr<Ui::LinkButton>(
				_rows,
				_isRu ? u"Удалить версию"_q : u"Delete version"_q,
				st::defaultLinkButton),
			style::margins(0, 0, 0, 4));
		remove->setClickedCallback([=] {
			DeleteEditedRevision(recordId);
			reload();
		});
	}
}

} // namespace

void ShowDeletedBox(
		not_null<Window::SessionController*> controller,
		qint64 accountId,
		qint64 peerId,
		qint64 topicId) {
	controller->uiShow()->showBox(Box<HistoryBox>(
		controller,
		BoxMode::Deleted,
		accountId,
		peerId,
		topicId,
		0,
		QString()));
}

void ShowEditHistoryBox(
		not_null<Window::SessionController*> controller,
		qint64 accountId,
		qint64 peerId,
		qint64 messageId,
		const QString &currentText) {
	controller->uiShow()->showBox(Box<HistoryBox>(
		controller,
		BoxMode::Edited,
		accountId,
		peerId,
		-1,
		messageId,
		currentText));
}

} // namespace Novagram::Archive

namespace Novagram::Deleted {

void ShowDeletedBox(
		not_null<Window::SessionController*> controller,
		quint64 peerId,
		qint64 topicId) {
	Archive::ShowDeletedBox(
		controller,
		Archive::CurrentAccountId(),
		KeepDetail::ToWirePeerId(peerId).toLongLong(),
		topicId);
}

} // namespace Novagram::Deleted
