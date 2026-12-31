/*
This file is part of Novagram Desktop Client.
*/
#include "novagram/novagram_keep.h"
#include "novagram/novagram_keep_util.h"
#include "novagram/novagram_history.h"
#include "novagram/novagram_paths.h"

#include "base/unixtime.h"
#include "data/data_peer.h"
#include "history/history.h"
#include "history/history_item.h"
#include "main/main_session.h"
#include "window/window_session_controller.h"

#include <QtCore/QFile>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QMap>
#include <QtCore/QMutex>
#include <QtCore/QMutexLocker>

#include <map>

using namespace Novagram::KeepDetail;

namespace Novagram::EditHistory {
namespace {

struct Key {
	qint64 peerId = 0; // signed wire id
	qint64 messageId = 0;

	friend inline auto operator<=>(const Key &, const Key &) = default;
};

bool &MigratedRef() {
	static bool migrated = false;
	return migrated;
}

QMutex &EditMutex() {
	static auto mutex = QMutex();
	return mutex;
}

[[nodiscard]] qint64 WireFromInternal(quint64 internal) {
	return ToWirePeerId(internal).toLongLong();
}

[[nodiscard]] qint64 ResolveAccount(qint64 accountId) {
	return accountId ? accountId : Archive::CurrentAccountId();
}

void MigrateLegacyLocked() {
	if (MigratedRef()) {
		return;
	}
	MigratedRef() = true;
	const auto path = DataFilePath(u"novagram_edits.json"_q);
	auto file = QFile(path);
	if (!file.exists() || !file.open(QIODevice::ReadOnly)) {
		return;
	}
	const auto data = file.readAll();
	file.close();
	const auto doc = QJsonDocument::fromJson(data);
	if (!doc.isArray()) {
		QFile::rename(path, path + u".migrated"_q);
		return;
	}
	const auto account = ResolveAccount(0);
	for (const auto &groupValue : doc.array()) {
		const auto group = groupValue.toObject();
		const auto peer = JsonInt64(group.value(u"peer"_q));
		const auto msg = JsonInt64(group.value(u"msgId"_q));
		if (!peer || !msg) {
			continue;
		}
		for (const auto &entryValue : group.value(u"entries"_q).toArray()) {
			const auto entry = entryValue.toObject();
			const auto text = entry.value(u"text"_q).toString();
			const auto date = qint32(entry.value(u"date"_q).toInteger());
			if (text.isEmpty()) {
				continue;
			}
			auto snapshot = Archive::Snapshot();
			snapshot.accountId = account;
			snapshot.peerId = peer;
			snapshot.messageId = msg;
			snapshot.text = text;
			snapshot.editDate = date;
			snapshot.createdAt = base::unixtime::now();
			Archive::AddEditedRevision(snapshot);
		}
	}
	QFile::rename(path, path + u".migrated"_q);
}

void EnsureMigrated() {
	MigrateLegacyLocked();
}

[[nodiscard]] bool SnapshotHasContent(const Archive::Snapshot &snapshot) {
	return !snapshot.text.isEmpty()
		|| !snapshot.mediaPath.isEmpty()
		|| !snapshot.mediaType.isEmpty()
		|| !snapshot.mediaKind.isEmpty()
		|| !snapshot.mediaTitle.isEmpty()
		|| !snapshot.entities.isEmpty()
		|| snapshot.mediaDuration != 0
		|| snapshot.mediaWidth != 0
		|| snapshot.mediaHeight != 0;
}

[[nodiscard]] bool SameRevision(
		const Archive::Snapshot &snapshot,
		const Archive::EditedRecord &existing) {
	const auto &other = existing.snapshot;
	return snapshot.text == other.text
		&& snapshot.entities == other.entities
		&& snapshot.mediaPath == other.mediaPath
		&& snapshot.mediaType == other.mediaType
		&& snapshot.mediaKind == other.mediaKind
		&& snapshot.mediaTitle == other.mediaTitle
		&& snapshot.mimeType == other.mimeType
		&& snapshot.editDate == other.editDate;
}

int AddSnapshotLocked(const Archive::Snapshot &snapshotIn) {
	auto snapshot = snapshotIn;
	if (snapshot.accountId == 0) {
		snapshot.accountId = ResolveAccount(0);
	}
	if (!snapshot.peerId || !snapshot.messageId
		|| !SnapshotHasContent(snapshot)) {
		return 0;
	}
	const auto existing = Archive::QueryEdits(
		snapshot.accountId,
		snapshot.peerId,
		snapshot.messageId,
		QString(),
		0,
		0);
	for (const auto &revision : existing) {
		if (SameRevision(snapshot, revision)) {
			return 0;
		}
	}
	if (snapshot.createdAt == 0) {
		snapshot.createdAt = base::unixtime::now();
	}
	return Archive::AddEditedRevision(snapshot) ? 1 : 0;
}

int MergeJsonLocked(const QByteArray &json, qint64 accountId) {
	const auto doc = QJsonDocument::fromJson(json);
	if (!doc.isArray()) {
		return 0;
	}
	auto added = 0;
	const auto account = ResolveAccount(accountId);
	for (const auto &groupValue : doc.array()) {
		const auto group = groupValue.toObject();
		if (group.contains(u"entries"_q)) {
			const auto peer = JsonInt64(group.value(u"peer"_q));
			const auto msg = JsonInt64(group.value(u"msgId"_q));
			for (const auto &entryValue : group.value(u"entries"_q).toArray()) {
				const auto entry = entryValue.toObject();
				auto snapshot = Archive::FromJson(entry);
				if (!Archive::IsDeletedArchivePath(snapshot.mediaPath)) {
					snapshot.mediaPath.clear();
				}
				if (!Archive::IsDeletedArchivePath(snapshot.thumbPath)) {
					snapshot.thumbPath.clear();
				}
				if (!snapshot.peerId) snapshot.peerId = peer;
				if (!snapshot.messageId) snapshot.messageId = msg;
				if (snapshot.accountId == 0) snapshot.accountId = account;
				if (snapshot.text.isEmpty()) {
					snapshot.text = entry.value(u"text"_q).toString();
				}
				if (snapshot.editDate == 0) {
					snapshot.editDate = qint32(
						entry.contains(u"ed"_q)
							? entry.value(u"ed"_q).toInteger()
							: entry.value(u"date"_q).toInteger());
				}
				if (snapshot.createdAt == 0) {
					snapshot.createdAt = base::unixtime::now();
				}
				added += AddSnapshotLocked(snapshot);
			}
		} else {
			auto snapshot = Archive::FromJson(group);
			if (!Archive::IsDeletedArchivePath(snapshot.mediaPath)) {
				snapshot.mediaPath.clear();
			}
			if (!Archive::IsDeletedArchivePath(snapshot.thumbPath)) {
				snapshot.thumbPath.clear();
			}
			if (snapshot.accountId == 0) snapshot.accountId = account;
			added += AddSnapshotLocked(snapshot);
		}
	}
	return added;
}

} // namespace

void Load() {
	QMutexLocker lock(&EditMutex());
	EnsureMigrated();
}

void Record(
		quint64 peerId,
		int64 msgId,
		const QString &oldText,
		TimeId editDate,
		qint64 accountId) {
	if (oldText.isEmpty()) {
		return;
	}
	QMutexLocker lock(&EditMutex());
	EnsureMigrated();
	auto snapshot = Archive::Snapshot();
	snapshot.accountId = ResolveAccount(accountId);
	snapshot.peerId = WireFromInternal(peerId);
	snapshot.messageId = msgId;
	snapshot.text = oldText;
	snapshot.editDate = editDate;
	snapshot.createdAt = base::unixtime::now();
	AddSnapshotLocked(snapshot);
}

void RecordItem(HistoryItem *item) {
	if (!item) {
		return;
	}
	QMutexLocker lock(&EditMutex());
	EnsureMigrated();
	auto snapshot = Archive::Capture(item);
	if (snapshot.accountId == 0) {
		snapshot.accountId = qint64(
			item->history()->session().userId().bare & PeerId::kChatTypeMask);
	}
	if (!SnapshotHasContent(snapshot)) {
		return;
	}
	snapshot.createdAt = base::unixtime::now();
	AddSnapshotLocked(snapshot);
}

bool Has(quint64 peerId, int64 msgId, qint64 accountId) {
	QMutexLocker lock(&EditMutex());
	EnsureMigrated();
	return Archive::HasEdits(
		ResolveAccount(accountId),
		WireFromInternal(peerId),
		msgId);
}

QByteArray ExportJson(qint64 accountId) {
	QMutexLocker lock(&EditMutex());
	EnsureMigrated();
	const auto records = Archive::AllEditedRecords(ResolveAccount(accountId));
	struct Group {
		QJsonArray entries;
	};
	auto groups = std::map<Key, Group>();
	for (auto it = records.crbegin(); it != records.crend(); ++it) {
		const auto &record = *it;
		auto entry = Archive::ToJson(record.snapshot);
		entry.insert(u"text"_q, record.snapshot.text);
		entry.insert(u"date"_q, record.snapshot.editDate
			? record.snapshot.editDate
			: record.createdAt);
		entry.insert(u"id"_q, record.id);
		groups[Key{ record.peerId, record.messageId }].entries.append(entry);
	}
	auto result = QJsonArray();
	for (const auto &[key, group] : groups) {
		auto item = QJsonObject();
		item.insert(u"peer"_q, QString::number(key.peerId));
		item.insert(u"msgId"_q, QString::number(key.messageId));
		item.insert(u"entries"_q, group.entries);
		result.append(item);
	}
	return QJsonDocument(result).toJson(QJsonDocument::Compact);
}

int MergeJson(const QByteArray &json, qint64 accountId) {
	QMutexLocker lock(&EditMutex());
	EnsureMigrated();
	return MergeJsonLocked(json, accountId);
}

void ShowBox(
		not_null<Window::SessionController*> controller,
		quint64 peerId,
		int64 msgId,
		const QString &currentText) {
	const auto accountId = qint64(
		controller->session().userId().bare & PeerId::kChatTypeMask);
	Archive::ShowEditHistoryBox(
		controller,
		accountId,
		WireFromInternal(peerId),
		msgId,
		currentText);
}

} // namespace Novagram::EditHistory
