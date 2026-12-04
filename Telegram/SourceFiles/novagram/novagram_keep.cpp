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
		// Ids exceed 2^53 only for the highest channel ids, but the phone sends them as strings
		// precisely so nothing is lost in JSON numbers.
		const auto id = value.isString()
			? value.toString().toULongLong(&ok)
			: quint64(value.toDouble());
		if (value.isString() ? ok : (value.toDouble() > 0)) {
			set.insert(id);
		}
	}
	return set;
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
	obj.insert(u"always"_q, ToArray(AlwaysRef()));
	obj.insert(u"deleted_off"_q, ToArray(DeletedOffRef()));
	obj.insert(u"edited_off"_q, ToArray(EditedOffRef()));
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
						? u"Нет исключений. Настройте через меню чата (⋮ → Сохранение сообщений)."_q
						: u"No exceptions. Configure via chat menu (⋮ → Keep messages)."_q,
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
