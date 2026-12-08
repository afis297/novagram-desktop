/*
This file is part of Novagram Desktop Client.
*/
#include "novagram/novagram_keep.h"
#include "novagram/novagram_options.h"
#include "novagram/novagram_paths.h"

#include "core/application.h"
#include "data/data_peer.h"
#include "data/data_session.h"
#include "lang/lang_instance.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "ui/layers/generic_box.h"
#include "ui/vertical_list.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/checkbox.h"
#include "ui/widgets/labels.h"
#include "ui/wrap/vertical_layout.h"
#include "window/window_session_controller.h"
#include "styles/style_boxes.h"
#include "styles/style_layers.h"
#include "styles/style_settings.h"

#include <QtCore/QDateTime>
#include <QtCore/QFile>
#include <QtCore/QHash>
#include <QtCore/QSaveFile>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QJsonArray>
#include <QtGui/QClipboard>
#include <QtGui/QGuiApplication>

namespace Novagram {
namespace {

QJsonArray ToArray(const QSet<quint64> &set) {
	QJsonArray arr;
	for (const auto id : set) {
		arr.append(QString::number(id));
	}
	return arr;
}

QSet<quint64> FromArray(const QJsonArray &arr) {
	QSet<quint64> set;
	for (const auto &value : arr) {
		bool ok = false;
		if (value.isString()) {
			const auto s = value.toString();
			if (s.startsWith('-')) {
				const auto signedId = s.toLongLong(&ok);
				if (ok && signedId < 0) {
					if (signedId <= -1000000000000LL) {
						set.insert(quint64(-signedId - 1000000000000LL) | (quint64(2) << 48));
					} else {
						set.insert(quint64(-signedId) | (quint64(1) << 48));
					}
				}
			} else {
				const auto id = s.toULongLong(&ok);
				if (ok && id != 0) {
					set.insert(id);
				}
			}
		} else {
			const auto num = value.toDouble();
			if (num < 0) {
				const auto signedId = qint64(num);
				if (signedId <= -1000000000000LL) {
					set.insert(quint64(-signedId - 1000000000000LL) | (quint64(2) << 48));
				} else {
					set.insert(quint64(-signedId) | (quint64(1) << 48));
				}
			} else if (num > 0) {
				set.insert(quint64(num));
			}
		}
	}
	return set;
}

QJsonArray ToWireArray(const QSet<quint64> &set) {
	QJsonArray arr;
	for (const auto id : set) {
		const auto shift = id >> 48;
		const auto bare = id & 0xFFFFFFFFFFFFULL;
		if (shift == 2) {
			arr.append(QString::number(-1000000000000LL - qint64(bare)));
		} else if (shift == 1) {
			arr.append(QString::number(-qint64(bare)));
		} else {
			arr.append(QString::number(id));
		}
	}
	return arr;
}

} // namespace
} // namespace Novagram

namespace Novagram::Keep {
namespace {

QSet<quint64> &AlwaysRef() {
	static QSet<quint64> set;
	return set;
}

QSet<quint64> &DeletedOffRef() {
	static QSet<quint64> set;
	return set;
}

QSet<quint64> &EditedOffRef() {
	static QSet<quint64> set;
	return set;
}

bool &LoadedRef() {
	static bool loaded = false;
	return loaded;
}

QString ConfigFilePath() {
	return DataFilePath(u"novagram_keep.json"_q);
}

} // namespace

void Load() {
	if (LoadedRef()) {
		return;
	}
	LoadedRef() = true;
	auto file = QFile(ConfigFilePath());
	if (!file.open(QIODevice::ReadOnly)) {
		return;
	}
	const auto doc = QJsonDocument::fromJson(file.readAll());
	if (!doc.isObject()) {
		return;
	}
	const auto obj = doc.object();
	AlwaysRef() = FromArray(obj.value(u"always"_q).toArray());
	DeletedOffRef() = FromArray(obj.value(u"deleted_off"_q).toArray());
	EditedOffRef() = FromArray(obj.value(u"edited_off"_q).toArray());
}

void Save() {
	QJsonObject obj;
	obj.insert(u"always"_q, ToArray(AlwaysRef()));
	obj.insert(u"deleted_off"_q, ToArray(DeletedOffRef()));
	obj.insert(u"edited_off"_q, ToArray(EditedOffRef()));

	QSaveFile file(ConfigFilePath());
	if (!file.open(QIODevice::WriteOnly)) {
		return;
	}
	file.write(QJsonDocument(obj).toJson(QJsonDocument::Compact));
	file.commit();
}

bool KeepDeleted(quint64 dialogId) {
	Load();
	if (DeletedOffRef().contains(dialogId)) {
		return false;
	}
	return AlwaysRef().contains(dialogId) || OptionSaveDeletedMessages.value();
}

bool KeepEdited(quint64 dialogId) {
	Load();
	if (EditedOffRef().contains(dialogId)) {
		return false;
	}
	return AlwaysRef().contains(dialogId) || OptionSaveEditedMessages.value();
}

bool KeepDeleted(quint64 dialogId, Scope scope) {
	Load();
	if (DeletedOffRef().contains(dialogId)) {
		return false;
	}
	if (AlwaysRef().contains(dialogId)) {
		return true;
	}
	if (!OptionSaveDeletedMessages.value()) {
		return false;
	}
	switch (scope) {
	case Scope::User: return OptionSaveDeletedUsers.value();
	case Scope::Group: return OptionSaveDeletedGroups.value();
	case Scope::Channel: return OptionSaveDeletedChannels.value();
	}
	return true;
}

bool KeepEdited(quint64 dialogId, Scope scope) {
	Load();
	if (EditedOffRef().contains(dialogId)) {
		return false;
	}
	if (AlwaysRef().contains(dialogId)) {
		return true;
	}
	if (!OptionSaveEditedMessages.value()) {
		return false;
	}
	switch (scope) {
	case Scope::User: return OptionSaveEditedUsers.value();
	case Scope::Group: return OptionSaveEditedGroups.value();
	case Scope::Channel: return OptionSaveEditedChannels.value();
	}
	return true;
}

std::optional<bool> GetDeletedOverride(quint64 dialogId) {
	Load();
	if (DeletedOffRef().contains(dialogId)) {
		return false;
	}
	if (AlwaysRef().contains(dialogId)) {
		return true;
	}
	return std::nullopt;
}

std::optional<bool> GetEditedOverride(quint64 dialogId) {
	Load();
	if (EditedOffRef().contains(dialogId)) {
		return false;
	}
	if (AlwaysRef().contains(dialogId)) {
		return true;
	}
	return std::nullopt;
}

void SetDeletedOverride(quint64 dialogId, std::optional<bool> allow) {
	Load();
	DeletedOffRef().remove(dialogId);
	if (allow == false) {
		AlwaysRef().remove(dialogId);
		DeletedOffRef().insert(dialogId);
	} else if (allow == true) {
		AlwaysRef().insert(dialogId);
	} else {
		if (!EditedOffRef().contains(dialogId)) {
			AlwaysRef().remove(dialogId);
		}
	}
	Save();
}

void SetEditedOverride(quint64 dialogId, std::optional<bool> allow) {
	Load();
	EditedOffRef().remove(dialogId);
	if (allow == false) {
		AlwaysRef().remove(dialogId);
		EditedOffRef().insert(dialogId);
	} else if (allow == true) {
		AlwaysRef().insert(dialogId);
	} else {
		if (!DeletedOffRef().contains(dialogId)) {
			AlwaysRef().remove(dialogId);
		}
	}
	Save();
}

bool HasOverride(quint64 dialogId) {
	Load();
	return AlwaysRef().contains(dialogId)
		|| DeletedOffRef().contains(dialogId)
		|| EditedOffRef().contains(dialogId);
}

Mode GetMode(quint64 dialogId) {
	Load();
	if (AlwaysRef().contains(dialogId)) {
		return Mode::Always;
	}
	if (DeletedOffRef().contains(dialogId) && EditedOffRef().contains(dialogId)) {
		return Mode::Never;
	}
	return Mode::Inherit;
}

void SetMode(quint64 dialogId, Mode mode) {
	Load();
	AlwaysRef().remove(dialogId);
	DeletedOffRef().remove(dialogId);
	EditedOffRef().remove(dialogId);
	if (mode == Mode::Always) {
		AlwaysRef().insert(dialogId);
	} else if (mode == Mode::Never) {
		DeletedOffRef().insert(dialogId);
		EditedOffRef().insert(dialogId);
	}
	Save();
}

QByteArray ExportJson() {
	Load();
	QJsonObject obj;
	obj.insert(u"always"_q, ToWireArray(AlwaysRef()));
	obj.insert(u"deleted_off"_q, ToWireArray(DeletedOffRef()));
	obj.insert(u"edited_off"_q, ToWireArray(EditedOffRef()));
	return QJsonDocument(obj).toJson(QJsonDocument::Compact);
}

int MergeJson(const QByteArray &json) {
	Load();
	const auto doc = QJsonDocument::fromJson(json);
	if (!doc.isObject()) {
		return 0;
	}
	const auto obj = doc.object();
	int changed = 0;

	const auto always = FromArray(obj.value(u"always"_q).toArray());
	for (const auto id : always) {
		// Local "never" wins over an incoming "always".
		if (DeletedOffRef().contains(id) || EditedOffRef().contains(id)) {
			continue;
		}
		if (!AlwaysRef().contains(id)) {
			AlwaysRef().insert(id);
			++changed;
		}
	}

	const auto deletedOff = FromArray(obj.value(u"deleted_off"_q).toArray());
	for (const auto id : deletedOff) {
		if (AlwaysRef().contains(id)) {
			continue;
		}
		if (!DeletedOffRef().contains(id)) {
			DeletedOffRef().insert(id);
			++changed;
		}
	}

	const auto editedOff = FromArray(obj.value(u"edited_off"_q).toArray());
	for (const auto id : editedOff) {
		if (AlwaysRef().contains(id)) {
			continue;
		}
		if (!EditedOffRef().contains(id)) {
			EditedOffRef().insert(id);
			++changed;
		}
	}

	if (changed > 0) {
		Save();
	}
	return changed;
}

const QSet<quint64> &AlwaysSet() {
	Load();
	return AlwaysRef();
}

const QSet<quint64> &DeletedOffSet() {
	Load();
	return DeletedOffRef();
}

const QSet<quint64> &EditedOffSet() {
	Load();
	return EditedOffRef();
}

void ShowConfigBox(not_null<Window::SessionController*> controller) {
	Load();
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		const auto isRu = Lang::Id().startsWith(u"ru"_q);
		box->setTitle(rpl::single(isRu
			? u"Сохранение сообщений"_q
			: u"Keep messages"_q));
		box->setWidth(st::boxWideWidth);

		const auto container = box->verticalLayout();
		const auto addToggle = [&](
				base::options::toggle &opt,
				const QString &ru,
				const QString &en) {
			const auto cb = container->add(
				object_ptr<Ui::Checkbox>(
					container,
					isRu ? ru : en,
					opt.value(),
					st::settingsCheckbox),
				st::settingsCheckboxPadding);
			cb->checkedChanges(
			) | rpl::on_next([&opt](bool checked) {
				opt.set(checked);
				Core::App().saveSettingsDelayed();
			}, cb->lifetime());
		};

		Ui::AddSubsectionTitle(
			container,
			rpl::single(isRu ? u"Удалённые сообщения"_q : u"Deleted messages"_q));
		addToggle(OptionSaveDeletedUsers, u"Личные чаты (пользователи)"_q, u"Private chats (users)"_q);
		addToggle(OptionSaveDeletedGroups, u"Группы и супергруппы"_q, u"Groups & supergroups"_q);
		addToggle(OptionSaveDeletedChannels, u"Каналы"_q, u"Channels"_q);

		Ui::AddSkip(container);
		Ui::AddDivider(container);
		Ui::AddSkip(container);

		Ui::AddSubsectionTitle(
			container,
			rpl::single(isRu ? u"Изменённые сообщения"_q : u"Edited messages"_q));
		addToggle(OptionSaveEditedUsers, u"Личные чаты (пользователи)"_q, u"Private chats (users)"_q);
		addToggle(OptionSaveEditedGroups, u"Группы и супергруппы"_q, u"Groups & supergroups"_q);
		addToggle(OptionSaveEditedChannels, u"Каналы"_q, u"Channels"_q);

		auto overrides = QSet<quint64>();
		overrides.unite(AlwaysRef());
		overrides.unite(DeletedOffRef());
		overrides.unite(EditedOffRef());

		Ui::AddSkip(container);
		Ui::AddDivider(container);
		Ui::AddSkip(container);
		Ui::AddSubsectionTitle(
			container,
			rpl::single(isRu ? u"Исключения по чатам"_q : u"Per-chat exceptions"_q));

		if (overrides.isEmpty()) {
			container->add(
				object_ptr<Ui::FlatLabel>(
					container,
					isRu
						? u"Нет исключений. Их можно задать в меню чата, раздел «Сохранение сообщений»."_q
						: u"No exceptions. Set them from the chat menu, Keep messages."_q,
					st::boxDividerLabel),
				st::defaultBoxDividerLabelPadding);
		} else {
			for (const auto id : overrides) {
				const auto peer = controller->session().data().peerLoaded(PeerId(id));
				const auto title = peer
					? peer->name()
					: QString::number(id);
				const auto mode = GetMode(id);
				const auto status = (mode == Mode::Always)
					? (isRu ? u"Всегда"_q : u"Always"_q)
					: (mode == Mode::Never)
					? (isRu ? u"Никогда"_q : u"Never"_q)
					: (DeletedOffRef().contains(id)
						? (isRu ? u"Без удалённых"_q : u"No deleted"_q)
						: (isRu ? u"Без правок"_q : u"No edits"_q));
				const auto btn = container->add(
					object_ptr<Ui::SettingsButton>(
						container,
						rpl::single(u"%1 — %2"_q.arg(title, status)),
						st::settingsButtonNoIcon));
				btn->setClickedCallback([=] {
					SetMode(id, Mode::Inherit);
					box->closeBox();
					ShowConfigBox(controller);
				});
			}
		}

		box->addButton(tr::lng_close(), [=] { box->closeBox(); });
	}));
}

} // namespace Novagram::Keep

namespace Novagram::Ghost {
namespace {

QSet<quint64> &AlwaysRef() {
	static QSet<quint64> set;
	return set;
}

QSet<quint64> &NeverRef() {
	static QSet<quint64> set;
	return set;
}

bool &LoadedRef() {
	static bool loaded = false;
	return loaded;
}

QString ConfigFilePath() {
	return DataFilePath(u"novagram_ghost.json"_q);
}

void Load() {
	if (LoadedRef()) {
		return;
	}
	LoadedRef() = true;
	auto file = QFile(ConfigFilePath());
	if (!file.open(QIODevice::ReadOnly)) {
		return;
	}
	const auto doc = QJsonDocument::fromJson(file.readAll());
	if (!doc.isObject()) {
		return;
	}
	const auto obj = doc.object();
	AlwaysRef() = FromArray(obj.value(u"always"_q).toArray());
	NeverRef() = FromArray(obj.value(u"never"_q).toArray());
}

void Save() {
	QJsonObject obj;
	obj.insert(u"always"_q, ToArray(AlwaysRef()));
	obj.insert(u"never"_q, ToArray(NeverRef()));
	QSaveFile file(ConfigFilePath());
	if (file.open(QIODevice::WriteOnly)) {
		file.write(QJsonDocument(obj).toJson(QJsonDocument::Compact));
		file.commit();
	}
}

} // namespace

bool ShouldGhost(quint64 dialogId, Keep::Scope scope) {
	Load();
	if (NeverRef().contains(dialogId)) {
		return false;
	}
	if (AlwaysRef().contains(dialogId)) {
		return true;
	}
	switch (scope) {
	case Keep::Scope::User: return OptionGhostUsers.value();
	case Keep::Scope::Group: return OptionGhostGroups.value();
	case Keep::Scope::Channel: return OptionGhostChannels.value();
	}
	return true;
}

Keep::Mode GetMode(quint64 dialogId) {
	Load();
	if (AlwaysRef().contains(dialogId)) {
		return Keep::Mode::Always;
	}
	if (NeverRef().contains(dialogId)) {
		return Keep::Mode::Never;
	}
	return Keep::Mode::Inherit;
}

void SetMode(quint64 dialogId, Keep::Mode mode) {
	Load();
	AlwaysRef().remove(dialogId);
	NeverRef().remove(dialogId);
	if (mode == Keep::Mode::Always) {
		AlwaysRef().insert(dialogId);
	} else if (mode == Keep::Mode::Never) {
		NeverRef().insert(dialogId);
	}
	Save();
}

QByteArray ExportJson() {
	Load();
	QJsonObject obj;
	obj.insert(u"always"_q, ToWireArray(AlwaysRef()));
	obj.insert(u"never"_q, ToWireArray(NeverRef()));
	return QJsonDocument(obj).toJson(QJsonDocument::Compact);
}

int MergeJson(const QByteArray &json) {
	Load();
	const auto doc = QJsonDocument::fromJson(json);
	if (!doc.isObject()) {
		return 0;
	}
	const auto obj = doc.object();
	int changed = 0;
	for (const auto id : FromArray(obj.value(u"always"_q).toArray())) {
		if (!NeverRef().contains(id) && !AlwaysRef().contains(id)) {
			AlwaysRef().insert(id);
			++changed;
		}
	}
	for (const auto id : FromArray(obj.value(u"never"_q).toArray())) {
		if (!AlwaysRef().contains(id) && !NeverRef().contains(id)) {
			NeverRef().insert(id);
			++changed;
		}
	}
	if (changed > 0) {
		Save();
	}
	return changed;
}

} // namespace Novagram::Ghost

namespace Novagram::EditHistory {
namespace {

struct Entry {
	TimeId date = 0;
	QString text;
};

using Key = QPair<quint64, int64>;

QHash<Key, std::vector<Entry>> &HistoryMap() {
	static QHash<Key, std::vector<Entry>> map;
	return map;
}

} // namespace

void Record(quint64 peerId, int64 msgId, const QString &oldText, TimeId editDate) {
	if (oldText.isEmpty()) {
		return;
	}
	auto &list = HistoryMap()[Key(peerId, msgId)];
	if (!list.empty() && list.back().text == oldText) {
		return;
	}
	list.push_back(Entry{ .date = editDate, .text = oldText });
}

bool Has(quint64 peerId, int64 msgId) {
	const auto it = HistoryMap().constFind(Key(peerId, msgId));
	return (it != HistoryMap().constEnd()) && !it->empty();
}

QByteArray ExportJson() {
	QJsonArray arr;
	for (auto it = HistoryMap().constBegin(); it != HistoryMap().constEnd(); ++it) {
		const auto peerId = it.key().first;
		const auto shift = peerId >> 48;
		const auto bare = peerId & 0xFFFFFFFFFFFFULL;
		const auto wirePeer = (shift == 2)
			? QString::number(-1000000000000LL - qint64(bare))
			: (shift == 1)
			? QString::number(-qint64(bare))
			: QString::number(peerId);
		QJsonArray entries;
		for (const auto &e : it.value()) {
			QJsonObject eo;
			eo.insert(u"date"_q, qint64(e.date));
			eo.insert(u"text"_q, e.text);
			entries.append(eo);
		}
		QJsonObject item;
		item.insert(u"peer"_q, wirePeer);
		item.insert(u"msgId"_q, qint64(it.key().second));
		item.insert(u"entries"_q, entries);
		arr.append(item);
	}
	return QJsonDocument(arr).toJson(QJsonDocument::Compact);
}

int MergeJson(const QByteArray &json) {
	const auto doc = QJsonDocument::fromJson(json);
	if (!doc.isArray()) {
		return 0;
	}
	int added = 0;
	for (const auto &val : doc.array()) {
		const auto obj = val.toObject();
		const auto peerStr = obj.value(u"peer"_q).toString();
		const auto msgId = int64(obj.value(u"msgId"_q).toInteger());
		if (peerStr.isEmpty() || msgId <= 0) {
			continue;
		}
		quint64 peerId = 0;
		bool ok = false;
		if (peerStr.startsWith('-')) {
			const auto signedId = peerStr.toLongLong(&ok);
			if (ok && signedId < 0) {
				peerId = (signedId <= -1000000000000LL)
					? (quint64(-signedId - 1000000000000LL) | (quint64(2) << 48))
					: (quint64(-signedId) | (quint64(1) << 48));
			}
		} else {
			peerId = peerStr.toULongLong(&ok);
		}
		if (!ok || peerId == 0) {
			continue;
		}
		auto &list = HistoryMap()[Key(peerId, msgId)];
		for (const auto &ev : obj.value(u"entries"_q).toArray()) {
			const auto eo = ev.toObject();
			const auto text = eo.value(u"text"_q).toString();
			const auto date = TimeId(eo.value(u"date"_q).toInteger());
			if (text.isEmpty()) {
				continue;
			}
			const auto exists = std::any_of(list.cbegin(), list.cend(), [&](const Entry &e) {
				return e.text == text;
			});
			if (!exists) {
				list.push_back(Entry{ .date = date, .text = text });
				++added;
			}
		}
	}
	return added;
}

void ShowBox(
		not_null<Window::SessionController*> controller,
		quint64 peerId,
		int64 msgId,
		const QString &currentText) {
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		const auto isRu = Lang::Id().startsWith(u"ru"_q);
		box->setTitle(rpl::single(isRu ? u"История правок"_q : u"Edit history"_q));
		box->setWidth(st::boxWideWidth);

		const auto container = box->verticalLayout();
		const auto marker = u"\n\n✏️ [Было: "_q;
		const auto markerIdx = currentText.indexOf(marker);
		const auto cleanCurrent = (markerIdx >= 0)
			? currentText.mid(0, markerIdx)
			: currentText;

		auto versions = std::vector<Entry>();
		if (const auto it = HistoryMap().constFind(Key(peerId, msgId));
			it != HistoryMap().constEnd()) {
			versions = *it;
		} else if (markerIdx >= 0) {
			const auto rest = currentText.mid(markerIdx + marker.size());
			for (const auto &part : rest.split(u"\n✏️ [Было: "_q)) {
				auto t = part;
				if (t.endsWith(']')) {
					t.chop(1);
				}
				if (!t.isEmpty()) {
					versions.push_back(Entry{ .date = 0, .text = t });
				}
			}
		}

		const auto addVersion = [&](const QString &header, const QString &body) {
			Ui::AddSubsectionTitle(container, rpl::single(header));
			const auto label = container->add(
				object_ptr<Ui::FlatLabel>(
					container,
					body,
					st::boxLabel),
				st::boxRowPadding);
			label->setSelectable(true);
			const auto copy = container->add(
				object_ptr<Ui::LinkButton>(
					container,
					isRu ? u"Копировать текст"_q : u"Copy text"_q,
					st::defaultLinkButton),
				st::boxRowPadding);
			copy->setClickedCallback([=] {
				QGuiApplication::clipboard()->setText(body);
				controller->showToast(isRu ? u"Скопировано"_q : u"Copied"_q);
			});
			Ui::AddSkip(container);
			Ui::AddDivider(container);
			Ui::AddSkip(container);
		};

		addVersion(
			isRu ? u"Текущая версия"_q : u"Current version"_q,
			cleanCurrent);

		for (auto i = int(versions.size()) - 1; i >= 0; --i) {
			const auto &v = versions[i];
			const auto dt = (v.date > 0)
				? QDateTime::fromSecsSinceEpoch(v.date).toString(u"dd.MM.yyyy HH:mm:ss"_q)
				: (isRu ? u"Предыдущая версия"_q : u"Previous version"_q);
			addVersion(
				isRu
					? u"Версия #%1 (%2)"_q.arg(i + 1).arg(dt)
					: u"Version #%1 (%2)"_q.arg(i + 1).arg(dt),
				v.text);
		}

		box->addButton(tr::lng_close(), [=] { box->closeBox(); });
	}));
}

} // namespace Novagram::EditHistory
