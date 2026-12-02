/*
This file is part of Novagram Desktop Client.
*/
#include "novagram/novagram_keep.h"
#include "novagram/novagram_options.h"
#include "novagram/novagram_paths.h"

#include <QtCore/QFile>
#include <QtCore/QSaveFile>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QJsonArray>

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

} // namespace Novagram::Keep
