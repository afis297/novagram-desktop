#include "novagram/novagram_keep.h"
#include "novagram/novagram_keep_util.h"
#include "novagram/novagram_options.h"
#include "novagram/novagram_paths.h"

#include "base/unixtime.h"
#include "core/application.h"
#include "data/data_msg_id.h"
#include "data/data_peer.h"
#include "data/data_session.h"
#include "history/history.h"
#include "history/history_item.h"
#include "main/main_session.h"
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
#include "tgw/tgw_storage.h"

#include <QtCore/QDateTime>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QHash>
#include <QtCore/QSaveFile>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QJsonArray>
#include <QtGui/QClipboard>
#include <QtGui/QGuiApplication>

#include <algorithm>
#include <map>
#include <set>


using namespace Novagram::KeepDetail;

namespace Novagram::Keep {
namespace {

QSet<quint64> &DeletedAlwaysRef() {
	static QSet<quint64> set;
	return set;
}

QSet<quint64> &EditedAlwaysRef() {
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

QSet<QString> &TopicDeletedAlwaysRef() {
	static QSet<QString> set;
	return set;
}

QSet<QString> &TopicEditedAlwaysRef() {
	static QSet<QString> set;
	return set;
}

QSet<QString> &TopicDeletedOffRef() {
	static QSet<QString> set;
	return set;
}

QSet<QString> &TopicEditedOffRef() {
	static QSet<QString> set;
	return set;
}

[[nodiscard]] QString MakeTopicKey(quint64 dialogId, qint64 topicId) {
	return QString::number(dialogId) + u":"_q + QString::number(topicId);
}

[[nodiscard]] bool ParseTopicKey(
		const QString &key,
		quint64 *dialogId,
		qint64 *topicId) {
	const auto colon = key.indexOf(u':');
	if (colon <= 0 || colon + 1 >= key.size()) {
		return false;
	}
	bool dialogOk = false;
	bool topicOk = false;
	const auto dialog = key.left(colon).toULongLong(&dialogOk);
	const auto topic = key.mid(colon + 1).toLongLong(&topicOk);
	if (!dialogOk || !topicOk || !dialog) {
		return false;
	}
	if (dialogId) *dialogId = dialog;
	if (topicId) *topicId = topic;
	return true;
}

[[nodiscard]] QSet<QString> TopicSetFromJson(const QJsonArray &arr) {
	QSet<QString> result;
	for (const auto &value : arr) {
		const auto wire = value.toString();
		const auto colon = wire.indexOf(u':');
		if (colon <= 0 || colon + 1 >= wire.size()) {
			continue;
		}
		bool topicOk = false;
		const auto topic = wire.mid(colon + 1).toLongLong(&topicOk);
		if (!topicOk) {
			continue;
		}
		const auto dialog = FromWireValue(QJsonValue(wire.left(colon)));
		if (!dialog) {
			continue;
		}
		result.insert(MakeTopicKey(dialog, topic));
	}
	return result;
}

[[nodiscard]] QJsonArray TopicSetToWire(const QSet<QString> &set) {
	QJsonArray arr;
	for (const auto &key : set) {
		quint64 dialog = 0;
		qint64 topic = 0;
		if (ParseTopicKey(key, &dialog, &topic)) {
			arr.append(ToWirePeerId(dialog) + u":"_q + QString::number(topic));
		}
	}
	return arr;
}

void MergeTopicArr(
		const QJsonArray &arr,
		QSet<QString> &dst,
		const QSet<QString> &off,
		int *changed) {
	for (const auto &key : TopicSetFromJson(arr)) {
		if (!off.contains(key) && !dst.contains(key)) {
			dst.insert(key);
			++(*changed);
		}
	}
}

[[nodiscard]] QSet<quint64> BothAlways() {
	auto result = DeletedAlwaysRef();
	result.intersect(EditedAlwaysRef());
	return result;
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
	const auto legacyAlways = FromArray(obj.value(u"always"_q).toArray());
	DeletedAlwaysRef() = obj.contains(u"deleted_always"_q)
		? FromArray(obj.value(u"deleted_always"_q).toArray())
		: legacyAlways;
	EditedAlwaysRef() = obj.contains(u"edited_always"_q)
		? FromArray(obj.value(u"edited_always"_q).toArray())
		: legacyAlways;
	DeletedOffRef() = FromArray(obj.value(u"deleted_off"_q).toArray());
	EditedOffRef() = FromArray(obj.value(u"edited_off"_q).toArray());
	TopicDeletedAlwaysRef() = TopicSetFromJson(obj.value(u"topic_deleted_always"_q).toArray());
	TopicEditedAlwaysRef() = TopicSetFromJson(obj.value(u"topic_edited_always"_q).toArray());
	TopicDeletedOffRef() = TopicSetFromJson(obj.value(u"topic_deleted_off"_q).toArray());
	TopicEditedOffRef() = TopicSetFromJson(obj.value(u"topic_edited_off"_q).toArray());
}

void Save() {
	QJsonObject obj;
	obj.insert(u"always"_q, ToArray(BothAlways()));
	obj.insert(u"deleted_always"_q, ToArray(DeletedAlwaysRef()));
	obj.insert(u"edited_always"_q, ToArray(EditedAlwaysRef()));
	obj.insert(u"deleted_off"_q, ToArray(DeletedOffRef()));
	obj.insert(u"edited_off"_q, ToArray(EditedOffRef()));
	obj.insert(u"topic_deleted_always"_q, TopicSetToWire(TopicDeletedAlwaysRef()));
	obj.insert(u"topic_edited_always"_q, TopicSetToWire(TopicEditedAlwaysRef()));
	obj.insert(u"topic_deleted_off"_q, TopicSetToWire(TopicDeletedOffRef()));
	obj.insert(u"topic_edited_off"_q, TopicSetToWire(TopicEditedOffRef()));

	QSaveFile file(ConfigFilePath());
	if (!file.open(QIODevice::WriteOnly)) {
		return;
	}
	file.write(QJsonDocument(obj).toJson(QJsonDocument::Compact));
	file.commit();
}

bool KeepDeleted(quint64 dialogId, Scope scope, qint64 topicId) {
	Load();
	if (topicId != 0) {
		const auto key = MakeTopicKey(dialogId, topicId);
		if (TopicDeletedOffRef().contains(key)) {
			return false;
		}
		if (TopicDeletedAlwaysRef().contains(key)) {
			return true;
		}
	}
	if (DeletedOffRef().contains(dialogId)) {
		return false;
	}
	if (DeletedAlwaysRef().contains(dialogId)) {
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

bool KeepEdited(quint64 dialogId, Scope scope, qint64 topicId) {
	Load();
	if (topicId != 0) {
		const auto key = MakeTopicKey(dialogId, topicId);
		if (TopicEditedOffRef().contains(key)) {
			return false;
		}
		if (TopicEditedAlwaysRef().contains(key)) {
			return true;
		}
	}
	if (EditedOffRef().contains(dialogId)) {
		return false;
	}
	if (EditedAlwaysRef().contains(dialogId)) {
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

std::optional<bool> GetDeletedOverride(quint64 dialogId, qint64 topicId) {
	Load();
	if (topicId != 0) {
		const auto key = MakeTopicKey(dialogId, topicId);
		if (TopicDeletedOffRef().contains(key)) {
			return false;
		}
		if (TopicDeletedAlwaysRef().contains(key)) {
			return true;
		}
		return std::nullopt;
	}
	if (DeletedOffRef().contains(dialogId)) {
		return false;
	}
	if (DeletedAlwaysRef().contains(dialogId)) {
		return true;
	}
	return std::nullopt;
}

std::optional<bool> GetEditedOverride(quint64 dialogId, qint64 topicId) {
	Load();
	if (topicId != 0) {
		const auto key = MakeTopicKey(dialogId, topicId);
		if (TopicEditedOffRef().contains(key)) {
			return false;
		}
		if (TopicEditedAlwaysRef().contains(key)) {
			return true;
		}
		return std::nullopt;
	}
	if (EditedOffRef().contains(dialogId)) {
		return false;
	}
	if (EditedAlwaysRef().contains(dialogId)) {
		return true;
	}
	return std::nullopt;
}

void SetDeletedOverride(quint64 dialogId, std::optional<bool> allow, qint64 topicId) {
	Load();
	if (topicId != 0) {
		const auto key = MakeTopicKey(dialogId, topicId);
		TopicDeletedOffRef().remove(key);
		TopicDeletedAlwaysRef().remove(key);
		if (allow == false) {
			TopicDeletedOffRef().insert(key);
		} else if (allow == true) {
			TopicDeletedAlwaysRef().insert(key);
		}
		Save();
		return;
	}
	DeletedOffRef().remove(dialogId);
	DeletedAlwaysRef().remove(dialogId);
	if (allow == false) {
		DeletedOffRef().insert(dialogId);
	} else if (allow == true) {
		DeletedAlwaysRef().insert(dialogId);
	}
	Save();
}

void SetEditedOverride(quint64 dialogId, std::optional<bool> allow, qint64 topicId) {
	Load();
	if (topicId != 0) {
		const auto key = MakeTopicKey(dialogId, topicId);
		TopicEditedOffRef().remove(key);
		TopicEditedAlwaysRef().remove(key);
		if (allow == false) {
			TopicEditedOffRef().insert(key);
		} else if (allow == true) {
			TopicEditedAlwaysRef().insert(key);
		}
		Save();
		return;
	}
	EditedOffRef().remove(dialogId);
	EditedAlwaysRef().remove(dialogId);
	if (allow == false) {
		EditedOffRef().insert(dialogId);
	} else if (allow == true) {
		EditedAlwaysRef().insert(dialogId);
	}
	Save();
}

Mode GetMode(quint64 dialogId, qint64 topicId) {
	Load();
	if (topicId != 0) {
		const auto key = MakeTopicKey(dialogId, topicId);
		if (TopicDeletedAlwaysRef().contains(key) && TopicEditedAlwaysRef().contains(key)) {
			return Mode::Always;
		}
		if (TopicDeletedOffRef().contains(key) && TopicEditedOffRef().contains(key)) {
			return Mode::Never;
		}
		return Mode::Inherit;
	}
	if (DeletedAlwaysRef().contains(dialogId) && EditedAlwaysRef().contains(dialogId)) {
		return Mode::Always;
	}
	if (DeletedOffRef().contains(dialogId) && EditedOffRef().contains(dialogId)) {
		return Mode::Never;
	}
	return Mode::Inherit;
}

void SetMode(quint64 dialogId, Mode mode, qint64 topicId) {
	Load();
	if (topicId != 0) {
		const auto key = MakeTopicKey(dialogId, topicId);
		TopicDeletedAlwaysRef().remove(key);
		TopicEditedAlwaysRef().remove(key);
		TopicDeletedOffRef().remove(key);
		TopicEditedOffRef().remove(key);
		if (mode == Mode::Always) {
			TopicDeletedAlwaysRef().insert(key);
			TopicEditedAlwaysRef().insert(key);
		} else if (mode == Mode::Never) {
			TopicDeletedOffRef().insert(key);
			TopicEditedOffRef().insert(key);
		}
		Save();
		return;
	}
	DeletedAlwaysRef().remove(dialogId);
	EditedAlwaysRef().remove(dialogId);
	DeletedOffRef().remove(dialogId);
	EditedOffRef().remove(dialogId);
	if (mode == Mode::Always) {
		DeletedAlwaysRef().insert(dialogId);
		EditedAlwaysRef().insert(dialogId);
	} else if (mode == Mode::Never) {
		DeletedOffRef().insert(dialogId);
		EditedOffRef().insert(dialogId);
	}
	Save();
}

QByteArray ExportJson() {
	Load();
	QJsonObject obj;
	obj.insert(u"always"_q, ToWireArray(BothAlways()));
	obj.insert(u"deleted_always"_q, ToWireArray(DeletedAlwaysRef()));
	obj.insert(u"edited_always"_q, ToWireArray(EditedAlwaysRef()));
	obj.insert(u"deleted_off"_q, ToWireArray(DeletedOffRef()));
	obj.insert(u"edited_off"_q, ToWireArray(EditedOffRef()));
	obj.insert(u"topic_deleted_always"_q, TopicSetToWire(TopicDeletedAlwaysRef()));
	obj.insert(u"topic_edited_always"_q, TopicSetToWire(TopicEditedAlwaysRef()));
	obj.insert(u"topic_deleted_off"_q, TopicSetToWire(TopicDeletedOffRef()));
	obj.insert(u"topic_edited_off"_q, TopicSetToWire(TopicEditedOffRef()));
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

	const auto mergeAlways = [&](const QJsonArray &arr, QSet<quint64> &dst, const QSet<quint64> &off) {
		for (const auto id : FromArray(arr)) {
			if (!off.contains(id) && !dst.contains(id)) {
				dst.insert(id);
				++changed;
			}
		}
	};
	const auto always = obj.value(u"always"_q).toArray();
	mergeAlways(always, DeletedAlwaysRef(), DeletedOffRef());
	mergeAlways(always, EditedAlwaysRef(), EditedOffRef());
	mergeAlways(obj.value(u"deleted_always"_q).toArray(), DeletedAlwaysRef(), DeletedOffRef());
	mergeAlways(obj.value(u"edited_always"_q).toArray(), EditedAlwaysRef(), EditedOffRef());

	const auto deletedOff = FromArray(obj.value(u"deleted_off"_q).toArray());
	for (const auto id : deletedOff) {
		if (!DeletedAlwaysRef().contains(id) && !DeletedOffRef().contains(id)) {
			DeletedOffRef().insert(id);
			++changed;
		}
	}

	const auto editedOff = FromArray(obj.value(u"edited_off"_q).toArray());
	for (const auto id : editedOff) {
		if (!EditedAlwaysRef().contains(id) && !EditedOffRef().contains(id)) {
			EditedOffRef().insert(id);
			++changed;
		}
	}

	MergeTopicArr(
		obj.value(u"topic_deleted_always"_q).toArray(),
		TopicDeletedAlwaysRef(),
		TopicDeletedOffRef(),
		&changed);
	MergeTopicArr(
		obj.value(u"topic_edited_always"_q).toArray(),
		TopicEditedAlwaysRef(),
		TopicEditedOffRef(),
		&changed);
	MergeTopicArr(
		obj.value(u"topic_deleted_off"_q).toArray(),
		TopicDeletedOffRef(),
		TopicDeletedAlwaysRef(),
		&changed);
	MergeTopicArr(
		obj.value(u"topic_edited_off"_q).toArray(),
		TopicEditedOffRef(),
		TopicEditedAlwaysRef(),
		&changed);

	if (changed > 0) {
		Save();
	}
	return changed;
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
		overrides.unite(DeletedAlwaysRef());
		overrides.unite(EditedAlwaysRef());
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
					: DeletedAlwaysRef().contains(id)
					? (isRu ? u"Всегда удалённые"_q : u"Always deleted"_q)
					: EditedAlwaysRef().contains(id)
					? (isRu ? u"Всегда правки"_q : u"Always edits"_q)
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

		QSet<QString> topicOverrides;
		topicOverrides.unite(TopicDeletedAlwaysRef());
		topicOverrides.unite(TopicEditedAlwaysRef());
		topicOverrides.unite(TopicDeletedOffRef());
		topicOverrides.unite(TopicEditedOffRef());
		if (!topicOverrides.isEmpty()) {
			Ui::AddSkip(container);
			Ui::AddDivider(container);
			Ui::AddSkip(container);
			Ui::AddSubsectionTitle(
				container,
				rpl::single(isRu
					? u"Исключения по темам"_q
					: u"Per-topic exceptions"_q));
			const auto topicStatus = [&](std::optional<bool> value) {
				return value == true
					? (isRu ? u"всегда"_q : u"always"_q)
					: value == false
					? (isRu ? u"никогда"_q : u"never"_q)
					: (isRu ? u"по умолчанию"_q : u"default"_q);
			};
			for (const auto &key : topicOverrides) {
				quint64 dialogId = 0;
				qint64 topicId = 0;
				if (!ParseTopicKey(key, &dialogId, &topicId)) {
					continue;
				}
				const auto peer = controller->session().data().peerLoaded(PeerId(dialogId));
				const auto peerTitle = peer
					? peer->name()
					: QString::number(dialogId);
				const auto title = (isRu
					? u"%1 / тема %2"_q
					: u"%1 / topic %2"_q).arg(peerTitle).arg(topicId);
				const auto status = (isRu
					? u"удалённые: %1, правки: %2"_q
					: u"deleted: %1, edits: %2"_q)
					.arg(topicStatus(GetDeletedOverride(dialogId, topicId)))
					.arg(topicStatus(GetEditedOverride(dialogId, topicId)));
				const auto btn = container->add(
					object_ptr<Ui::SettingsButton>(
						container,
						rpl::single(u"%1 — %2"_q.arg(title, status)),
						st::settingsButtonNoIcon));
				btn->setClickedCallback([=] {
					SetDeletedOverride(dialogId, std::nullopt, topicId);
					SetEditedOverride(dialogId, std::nullopt, topicId);
					box->closeBox();
					ShowConfigBox(controller);
				});
			}
		}

		box->addButton(tr::lng_close(), [=] { box->closeBox(); });
	}));
}

} // namespace Novagram::Keep
