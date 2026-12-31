/*
This file is part of Novagram Desktop Client.
*/
#include "novagram/novagram_history.h"
#include "novagram/novagram_keep_util.h"
#include "novagram/novagram_paths.h"

#include "base/unixtime.h"
#include "core/application.h"
#include "data/data_document.h"
#include "data/data_media_types.h"
#include "data/data_peer.h"
#include "data/data_photo.h"
#include "data/data_session.h"
#include "history/history.h"
#include "history/history_item.h"
#include "history/history_item_components.h"
#include "main/main_session.h"

#include <QtCore/QDateTime>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QJsonDocument>
#include <QtCore/QMetaType>
#include <QtCore/QMutex>
#include <QtCore/QMutexLocker>
#include <QtCore/QSet>
#include <QtCore/QStringList>
#include <QtCore/QVariant>

#include <sqlite3.h>

#include <algorithm>
#include <limits>

namespace Novagram::Archive {
namespace {

QMutex &DbMutex() {
	static auto mutex = QMutex();
	return mutex;
}

sqlite3 *gDb = nullptr;
int gBatchDepth = 0;
bool gInTransaction = false;

QString DbPath() {
	return DataFilePath(u"novagram_history.db"_q);
}

void Exec(sqlite3 *db, const char *sql) {
	char *error = nullptr;
	if (sqlite3_exec(db, sql, nullptr, nullptr, &error) != SQLITE_OK) {
		if (error) {
			sqlite3_free(error);
		}
	}
}

sqlite3 *EnsureOpenLocked() {
	if (gDb) {
		return gDb;
	}
	const auto path = DbPath();
	QDir().mkpath(QFileInfo(path).absolutePath());
	sqlite3 *db = nullptr;
	if (sqlite3_open_v2(
			path.toUtf8().constData(),
			&db,
			SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_FULLMUTEX,
			nullptr) != SQLITE_OK) {
		if (db) {
			sqlite3_close(db);
		}
		return nullptr;
	}
	sqlite3_busy_timeout(db, 3000);
	Exec(db, "PRAGMA journal_mode=WAL");
	Exec(db, "PRAGMA synchronous=NORMAL");
	Exec(db,
		"CREATE TABLE IF NOT EXISTS deleted_messages ("
		"account_id INTEGER NOT NULL DEFAULT 0,"
		"peer_id INTEGER NOT NULL,"
		"message_id INTEGER NOT NULL,"
		"topic_id INTEGER NOT NULL DEFAULT 0,"
		"marker_ts INTEGER NOT NULL DEFAULT 0,"
		"local_deleted INTEGER NOT NULL DEFAULT 0,"
		"snapshot TEXT NOT NULL DEFAULT '',"
		"PRIMARY KEY(account_id, peer_id, message_id)"
		")");
	Exec(db,
		"CREATE INDEX IF NOT EXISTS idx_deleted_peer_topic "
		"ON deleted_messages(account_id, peer_id, topic_id, message_id)");
	Exec(db,
		"CREATE TABLE IF NOT EXISTS edited_messages ("
		"id INTEGER PRIMARY KEY AUTOINCREMENT,"
		"account_id INTEGER NOT NULL DEFAULT 0,"
		"peer_id INTEGER NOT NULL,"
		"message_id INTEGER NOT NULL,"
		"topic_id INTEGER NOT NULL DEFAULT 0,"
		"edit_date INTEGER NOT NULL DEFAULT 0,"
		"created_at INTEGER NOT NULL DEFAULT 0,"
		"snapshot TEXT NOT NULL DEFAULT ''"
		")");
	Exec(db,
		"CREATE INDEX IF NOT EXISTS idx_edited_message "
		"ON edited_messages(account_id, peer_id, message_id, id)");
	gDb = db;
	return gDb;
}

class Statement {
public:
	Statement(sqlite3 *db, const QByteArray &sql) {
		if (db) {
			_ok = (sqlite3_prepare_v2(db, sql.constData(), sql.size(), &_stmt, nullptr) == SQLITE_OK);
		}
	}
	~Statement() {
		if (_stmt) {
			sqlite3_finalize(_stmt);
		}
	}
	Statement(const Statement &) = delete;
	Statement &operator=(const Statement &) = delete;

	[[nodiscard]] bool ok() const {
		return _ok && _stmt;
	}
	[[nodiscard]] sqlite3_stmt *get() const {
		return _stmt;
	}
	void bindInt(int index, qint64 value) {
		sqlite3_bind_int64(_stmt, index, value);
	}
	void bindText(int index, const QString &value) {
		const auto utf = value.toUtf8();
		sqlite3_bind_text(_stmt, index, utf.constData(), utf.size(), SQLITE_TRANSIENT);
	}
	bool step() {
		return sqlite3_step(_stmt) == SQLITE_ROW;
	}
	bool done() {
		return sqlite3_step(_stmt) == SQLITE_DONE;
	}

private:
	sqlite3_stmt *_stmt = nullptr;
	bool _ok = false;
};

[[nodiscard]] qint32 JsonInt32(const QJsonValue &value) {
	return qint32(std::clamp<qint64>(
		KeepDetail::JsonInt64(value),
		std::numeric_limits<qint32>::min(),
		std::numeric_limits<qint32>::max()));
}

[[nodiscard]] QJsonValue IdValue(qint64 id) {
	return QString::number(id);
}

[[nodiscard]] QString EscapeLike(const QString &value) {
	auto result = value;
	result.replace(u'\\', u"\\\\"_q);
	result.replace(u'%', u"\\%"_q);
	result.replace(u'_', u"\\_"_q);
	return result;
}

[[nodiscard]] QByteArray SnapshotJsonText(const Snapshot &snapshot) {
	return QJsonDocument(ToJson(snapshot)).toJson(QJsonDocument::Compact);
}

[[nodiscard]] Snapshot SnapshotFromRow(
		qint64 accountId,
		qint64 peerId,
		qint64 messageId,
		qint64 topicId,
		const QString &json) {
	auto snapshot = Snapshot();
	if (!json.isEmpty()) {
		const auto doc = QJsonDocument::fromJson(json.toUtf8());
		if (doc.isObject()) {
			snapshot = FromJson(doc.object());
		}
	}
	if (snapshot.peerId == 0) {
		snapshot.peerId = peerId;
	}
	if (snapshot.messageId == 0) {
		snapshot.messageId = messageId;
	}
	if (snapshot.topicId == 0) {
		snapshot.topicId = topicId;
	}
	if (snapshot.accountId == 0) {
		snapshot.accountId = accountId;
	}
	return snapshot;
}

[[nodiscard]] DeletedRecord ReadDeleted(sqlite3_stmt *stmt) {
	auto record = DeletedRecord();
	record.accountId = sqlite3_column_int64(stmt, 0);
	record.peerId = sqlite3_column_int64(stmt, 1);
	record.messageId = sqlite3_column_int64(stmt, 2);
	record.topicId = sqlite3_column_int64(stmt, 3);
	record.markerTs = sqlite3_column_int64(stmt, 4);
	record.localDeleted = (sqlite3_column_int64(stmt, 5) != 0);
	const auto *text = sqlite3_column_text(stmt, 6);
	const auto json = text ? QString::fromUtf8(reinterpret_cast<const char*>(text)) : QString();
	record.snapshot = SnapshotFromRow(
		record.accountId,
		record.peerId,
		record.messageId,
		record.topicId,
		record.localDeleted ? QString() : json);
	return record;
}

[[nodiscard]] EditedRecord ReadEdited(sqlite3_stmt *stmt) {
	auto record = EditedRecord();
	record.id = sqlite3_column_int64(stmt, 0);
	record.accountId = sqlite3_column_int64(stmt, 1);
	record.peerId = sqlite3_column_int64(stmt, 2);
	record.messageId = sqlite3_column_int64(stmt, 3);
	record.topicId = sqlite3_column_int64(stmt, 4);
	record.editDate = sqlite3_column_int(stmt, 5);
	record.createdAt = sqlite3_column_int(stmt, 6);
	const auto *text = sqlite3_column_text(stmt, 7);
	const auto json = text ? QString::fromUtf8(reinterpret_cast<const char*>(text)) : QString();
	record.snapshot = SnapshotFromRow(
		record.accountId,
		record.peerId,
		record.messageId,
		record.topicId,
		json);
	return record;
}

} // namespace

qint64 CurrentAccountId() {
	if (const auto session = Core::App().maybePrimarySession()) {
		return qint64(session->userId().bare & PeerId::kChatTypeMask);
	}
	return 0;
}

QJsonArray EntitiesToJson(const EntitiesInText &entities) {
	const auto name = [](EntityType type) -> const char* {
		switch (type) {
		case EntityType::Url: return "url";
		case EntityType::CustomUrl: return "text_link";
		case EntityType::Email: return "email";
		case EntityType::Hashtag: return "hashtag";
		case EntityType::Cashtag: return "cashtag";
		case EntityType::Mention: return "mention";
		case EntityType::MentionName: return "mention_name";
		case EntityType::CustomEmoji: return "custom_emoji";
		case EntityType::BotCommand: return "bot_command";
		case EntityType::MediaTimestamp: return "media_timestamp";
		case EntityType::Colorized: return "colorized";
		case EntityType::Phone: return "phone";
		case EntityType::BankCard: return "bank_card";
		case EntityType::TonAddress: return "ton_address";
		case EntityType::Bold: return "bold";
		case EntityType::Semibold: return "semibold";
		case EntityType::Italic: return "italic";
		case EntityType::Underline: return "underline";
		case EntityType::StrikeOut: return "strike";
		case EntityType::Code: return "code";
		case EntityType::Pre: return "pre";
		case EntityType::Blockquote: return "blockquote";
		case EntityType::Spoiler: return "spoiler";
		case EntityType::Subscript: return "subscript";
		case EntityType::Superscript: return "superscript";
		case EntityType::Marked: return "marked";
		case EntityType::FormattedDate: return "formatted_date";
		default: return "";
		}
	};
	auto result = QJsonArray();
	for (const auto &entity : entities) {
		const auto type = name(entity.type());
		if (!*type) {
			continue;
		}
		auto object = QJsonObject();
		object.insert(u"t"_q, QString::fromUtf8(type));
		object.insert(u"o"_q, entity.offset());
		object.insert(u"l"_q, entity.length());
		if (!entity.data().isEmpty()) {
			object.insert(u"d"_q, entity.data());
		}
		result.append(object);
	}
	return result;
}

EntitiesInText EntitiesFromJson(const QJsonArray &array) {
	const auto type = [](const QString &name) -> EntityType {
		if (name == u"url"_q) return EntityType::Url;
		if (name == u"text_link"_q) return EntityType::CustomUrl;
		if (name == u"email"_q) return EntityType::Email;
		if (name == u"hashtag"_q) return EntityType::Hashtag;
		if (name == u"cashtag"_q) return EntityType::Cashtag;
		if (name == u"mention"_q) return EntityType::Mention;
		if (name == u"mention_name"_q) return EntityType::MentionName;
		if (name == u"custom_emoji"_q) return EntityType::CustomEmoji;
		if (name == u"bot_command"_q) return EntityType::BotCommand;
		if (name == u"media_timestamp"_q) return EntityType::MediaTimestamp;
		if (name == u"colorized"_q) return EntityType::Colorized;
		if (name == u"phone"_q) return EntityType::Phone;
		if (name == u"bank_card"_q) return EntityType::BankCard;
		if (name == u"ton_address"_q) return EntityType::TonAddress;
		if (name == u"bold"_q) return EntityType::Bold;
		if (name == u"semibold"_q) return EntityType::Semibold;
		if (name == u"italic"_q) return EntityType::Italic;
		if (name == u"underline"_q) return EntityType::Underline;
		if (name == u"strike"_q) return EntityType::StrikeOut;
		if (name == u"code"_q) return EntityType::Code;
		if (name == u"pre"_q) return EntityType::Pre;
		if (name == u"blockquote"_q) return EntityType::Blockquote;
		if (name == u"spoiler"_q) return EntityType::Spoiler;
		if (name == u"subscript"_q) return EntityType::Subscript;
		if (name == u"superscript"_q) return EntityType::Superscript;
		if (name == u"marked"_q) return EntityType::Marked;
		if (name == u"formatted_date"_q) return EntityType::FormattedDate;
		return EntityType::Invalid;
	};
	auto result = EntitiesInText();
	for (const auto &value : array) {
		const auto object = value.toObject();
		const auto t = type(object.value(u"t"_q).toString());
		if (t == EntityType::Invalid) {
			continue;
		}
		const auto offset = object.value(u"o"_q).toInt();
		const auto length = object.value(u"l"_q).toInt();
		if (offset < 0 || length <= 0) {
			continue;
		}
		result.push_back(EntityInText(
			t,
			offset,
			length,
			object.value(u"d"_q).toString()));
	}
	return result;
}

QString SerializeEntities(const EntitiesInText &entities) {
	return QString::fromUtf8(
		QJsonDocument(EntitiesToJson(entities)).toJson(QJsonDocument::Compact));
}

EntitiesInText ParseEntities(const QString &json) {
	const auto doc = QJsonDocument::fromJson(json.toUtf8());
	return doc.isArray() ? EntitiesFromJson(doc.array()) : EntitiesInText();
}

Snapshot Capture(HistoryItem *item) {
	auto result = Snapshot();
	if (!item) {
		return result;
	}
	const auto &session = item->history()->session();
	result.accountId = qint64(session.userId().bare & PeerId::kChatTypeMask);
	result.peerId = KeepDetail::ToWirePeerId(item->history()->peer->id.value).toLongLong();
	result.messageId = item->id.bare;
	result.topicId = item->topicRootId().bare;
	result.groupedId = qint64(item->groupId().raw());
	result.fromId = KeepDetail::ToWirePeerId(item->from()->id.value).toLongLong();
	result.date = item->date();
	if (const auto edited = item->Get<HistoryMessageEdited>()) {
		result.editDate = edited->date;
	}
	result.views = item->viewsCount();
	if (const auto views = item->Get<HistoryMessageViews>()) {
		result.forwards = views->forwardsCount;
	}
	result.out = item->out();
	result.post = item->isPost();
	result.postAuthor = item->originalPostAuthor();
	const auto text = item->originalText();
	result.text = text.text;
	result.entities = EntitiesToJson(text.entities);
	if (const auto media = item->media()) {
		if (const auto document = media->document()) {
			result.mediaType = u"document"_q;
			result.mediaKind = DocumentMediaKind(document);
			result.mediaPath = document->filepath(true);
			result.mimeType = document->mimeString();
			result.mediaTitle = document->filename();
			const auto duration = document->duration();
			result.mediaDuration = (duration > 0)
				? qint32(std::max<qint64>(1, (duration + 999) / 1000))
				: 0;
			result.mediaWidth = document->dimensions.width();
			result.mediaHeight = document->dimensions.height();
		} else if (const auto photo = media->photo()) {
			result.mediaType = u"photo"_q;
			result.mediaKind = u"photo"_q;
			result.mediaPath = photo->location(true).name();
			result.thumbPath = photo->location(false).name();
			result.mediaWidth = photo->width();
			result.mediaHeight = photo->height();
		} else if (media->poll()) {
			result.mediaType = u"poll"_q;
		} else if (media->webpage()) {
			result.mediaType = u"webpage"_q;
		} else if (media->location()) {
			result.mediaType = u"location"_q;
		}
	}
	if (const auto forwarded = item->Get<HistoryMessageForwarded>()) {
		if (const auto sender = forwarded->originalSender) {
			result.fwdFromId = KeepDetail::ToWirePeerId(sender->id.value).toLongLong();
			result.fwdName = sender->name();
		} else if (const auto hidden = forwarded->originalHiddenSenderInfo.get()) {
			result.fwdName = hidden->name;
		}
		result.fwdDate = forwarded->originalDate;
		result.fwdPostAuthor = forwarded->originalPostAuthor;
	}
	const auto reply = item->replyTo();
	if (reply.messageId) {
		result.replyPeerId = KeepDetail::ToWirePeerId(reply.messageId.peer.value).toLongLong();
		result.replyMessageId = reply.messageId.msg.bare;
		result.replyTopId = reply.topicRootId.bare;
	}
	result.createdAt = base::unixtime::now();
	return result;
}

QJsonObject ToJson(const Snapshot &snapshot) {
	auto result = QJsonObject();
	result.insert(u"ver"_q, 2);
	result.insert(u"u"_q, IdValue(snapshot.accountId));
	result.insert(u"p"_q, IdValue(snapshot.peerId));
	result.insert(u"m"_q, QString::number(snapshot.messageId));
	result.insert(u"tp"_q, snapshot.topicId);
	result.insert(u"g"_q, QString::number(snapshot.groupedId));
	result.insert(u"f"_q, IdValue(snapshot.fromId));
	result.insert(u"dt"_q, snapshot.date);
	result.insert(u"ed"_q, snapshot.editDate);
	result.insert(u"vw"_q, snapshot.views);
	result.insert(u"fw"_q, snapshot.forwards);
	result.insert(u"o"_q, snapshot.out ? 1 : 0);
	result.insert(u"pst"_q, snapshot.post ? 1 : 0);
	result.insert(u"pa"_q, snapshot.postAuthor);
	result.insert(u"x"_q, snapshot.text);
	result.insert(u"ent"_q, snapshot.entities);
	if (!snapshot.mediaPath.isEmpty()) result.insert(u"mp"_q, snapshot.mediaPath);
	if (!snapshot.thumbPath.isEmpty()) result.insert(u"tpath"_q, snapshot.thumbPath);
	if (!snapshot.mediaType.isEmpty()) result.insert(u"mt"_q, snapshot.mediaType);
	if (!snapshot.mediaKind.isEmpty()) result.insert(u"mk"_q, snapshot.mediaKind);
	if (!snapshot.mimeType.isEmpty()) result.insert(u"mime"_q, snapshot.mimeType);
	if (!snapshot.mediaTitle.isEmpty()) result.insert(u"mname"_q, snapshot.mediaTitle);
	if (snapshot.mediaDuration > 0) result.insert(u"dur"_q, snapshot.mediaDuration);
	if (snapshot.mediaWidth > 0) result.insert(u"w"_q, snapshot.mediaWidth);
	if (snapshot.mediaHeight > 0) result.insert(u"h"_q, snapshot.mediaHeight);
	if (snapshot.fwdFromId) result.insert(u"fwdp"_q, IdValue(snapshot.fwdFromId));
	if (!snapshot.fwdName.isEmpty()) result.insert(u"fwdn"_q, snapshot.fwdName);
	if (snapshot.fwdDate) result.insert(u"fwdd"_q, snapshot.fwdDate);
	if (!snapshot.fwdPostAuthor.isEmpty()) result.insert(u"fwda"_q, snapshot.fwdPostAuthor);
	if (snapshot.replyPeerId) result.insert(u"rpp"_q, IdValue(snapshot.replyPeerId));
	if (snapshot.replyMessageId) result.insert(u"rpm"_q, snapshot.replyMessageId);
	if (snapshot.replyTopId) result.insert(u"rpt"_q, snapshot.replyTopId);
	if (snapshot.replyForumTopic) result.insert(u"rpf"_q, 1);
	if (snapshot.createdAt) result.insert(u"cr"_q, snapshot.createdAt);
	return result;
}

Snapshot FromJson(const QJsonObject &json) {
	auto result = Snapshot();
	result.accountId = KeepDetail::JsonInt64(json.value(u"u"_q));
	result.peerId = KeepDetail::JsonInt64(json.value(u"p"_q));
	result.messageId = KeepDetail::JsonInt64(json.value(u"m"_q));
	result.topicId = KeepDetail::JsonInt64(json.value(u"tp"_q));
	result.groupedId = KeepDetail::JsonInt64(json.value(u"g"_q));
	result.fromId = KeepDetail::JsonInt64(json.value(u"f"_q));
	result.date = JsonInt32(json.value(u"dt"_q));
	result.editDate = JsonInt32(json.value(u"ed"_q));
	result.views = JsonInt32(json.value(u"vw"_q));
	result.forwards = JsonInt32(json.value(u"fw"_q));
	result.out = KeepDetail::JsonInt64(json.value(u"o"_q)) != 0;
	result.post = KeepDetail::JsonInt64(json.value(u"pst"_q)) != 0;
	result.postAuthor = json.value(u"pa"_q).toString();
	result.text = json.value(u"x"_q).toString();
	if (json.value(u"ent"_q).isArray()) {
		result.entities = json.value(u"ent"_q).toArray();
	} else if (json.value(u"ent"_q).isString()) {
		const auto doc = QJsonDocument::fromJson(json.value(u"ent"_q).toString().toUtf8());
		if (doc.isArray()) {
			result.entities = doc.array();
		}
	}
	result.mediaPath = json.value(u"mp"_q).toString();
	result.thumbPath = json.value(u"tpath"_q).toString();
	result.mediaType = json.value(u"mt"_q).toString();
	result.mediaKind = json.value(u"mk"_q).toString();
	result.mimeType = json.value(u"mime"_q).toString();
	result.mediaTitle = json.value(u"mname"_q).toString();
	result.mediaDuration = std::max(0, JsonInt32(json.value(u"dur"_q)));
	result.mediaWidth = std::max(0, JsonInt32(json.value(u"w"_q)));
	result.mediaHeight = std::max(0, JsonInt32(json.value(u"h"_q)));
	result.fwdFromId = KeepDetail::JsonInt64(json.value(u"fwdp"_q));
	result.fwdName = json.value(u"fwdn"_q).toString();
	result.fwdDate = JsonInt32(json.value(u"fwdd"_q));
	result.fwdPostAuthor = json.value(u"fwda"_q).toString();
	result.replyPeerId = KeepDetail::JsonInt64(json.value(u"rpp"_q));
	result.replyMessageId = KeepDetail::JsonInt64(json.value(u"rpm"_q));
	result.replyTopId = KeepDetail::JsonInt64(json.value(u"rpt"_q));
	result.replyForumTopic = KeepDetail::JsonInt64(json.value(u"rpf"_q)) != 0;
	result.createdAt = JsonInt32(json.value(u"cr"_q));
	if (!result.createdAt) {
		result.createdAt = base::unixtime::now();
	}
	return result;
}

TextWithEntities ParseText(const Snapshot &snapshot) {
	auto result = TextWithEntities{
		.text = snapshot.text,
		.entities = EntitiesFromJson(snapshot.entities),
	};
	const auto length = int(result.text.size());
	result.entities.erase(
		std::remove_if(
			result.entities.begin(),
			result.entities.end(),
			[=](const EntityInText &entity) {
				return entity.offset() < 0
					|| entity.length() <= 0
					|| entity.offset() + entity.length() > length;
			}),
		result.entities.end());
	return result;
}

QString FormatTime(qint32 timestamp) {
	if (!timestamp) {
		return {};
	}
	return base::unixtime::parse(timestamp).toString(u"dd.MM.yyyy HH:mm"_q);
}

QString DocumentMediaKind(DocumentData *document) {
	if (!document) {
		return {};
	} else if (document->isVoiceMessage()) {
		return u"voice"_q;
	} else if (document->isVideoMessage()) {
		return u"round"_q;
	} else if (document->isGifv() || document->isAnimation()) {
		return u"gif"_q;
	} else if (document->sticker()) {
		return u"sticker"_q;
	} else if (document->isImage()
		|| document->mimeString().startsWith(u"image/"_q)) {
		return u"image"_q;
	} else if (document->isVideoFile()
		|| document->mimeString().startsWith(u"video/"_q)) {
		return u"video"_q;
	}
	return u"document"_q;
}

QString DeletedMediaDir() {
	const auto path = QFileInfo(DbPath()).absolutePath()
		+ u"/novagram_deleted_media"_q;
	QDir().mkpath(path);
	return path;
}

namespace {

[[nodiscard]] bool IsPathInside(const QString &path, const QString &dir) {
	if (path.isEmpty() || dir.isEmpty()) {
		return false;
	}
	return path.startsWith(dir + u'/');
}

[[nodiscard]] QString CanonicalFilePath(const QString &path) {
	if (path.isEmpty()) {
		return QString();
	}
	return QFileInfo(path).canonicalFilePath();
}

[[nodiscard]] QString MediaPrefix(
		qint64 accountId,
		qint64 peerId,
		qint64 messageId) {
	return u"acc%1_%2_%3"_q
		.arg(accountId)
		.arg(peerId)
		.arg(messageId);
}

void RemoveMediaPrefixes(const QSet<QString> &prefixes) {
	if (prefixes.isEmpty()) {
		return;
	}
	const auto entries = QDir(DeletedMediaDir()).entryInfoList(
		QDir::Files,
		QDir::Name);
	for (const auto &entry : entries) {
		const auto name = entry.fileName();
		for (const auto &prefix : prefixes) {
			if (name == prefix || name.startsWith(prefix + u'.')) {
				QFile::remove(entry.absoluteFilePath());
				break;
			}
		}
	}
}

} // namespace

bool IsDeletedArchivePath(const QString &path) {
	const auto canonical = CanonicalFilePath(path);
	if (canonical.isEmpty() || !QFileInfo(canonical).isFile()) {
		return false;
	}
	const auto archive = CanonicalFilePath(DeletedMediaDir());
	return IsPathInside(canonical, archive);
}

QString FindDeletedMedia(
		const Snapshot &snapshot,
		qint64 accountId,
		qint64 peerId,
		qint64 messageId) {
	if (!snapshot.mediaPath.isEmpty()) {
		const auto direct = QFileInfo(snapshot.mediaPath);
		if (direct.isFile() && direct.size() > 0) {
			const auto canonical = direct.canonicalFilePath();
			const auto archive = CanonicalFilePath(DeletedMediaDir());
			const auto working = CanonicalFilePath(cWorkingDir());
			if (IsPathInside(canonical, archive)
				|| IsPathInside(canonical, working)) {
				return canonical;
			}
		}
	}
	const auto prefix = MediaPrefix(accountId, peerId, messageId);
	const auto dir = QDir(DeletedMediaDir());
	const auto entries = dir.entryInfoList(QDir::Files, QDir::Name);
	for (const auto &entry : entries) {
		const auto name = entry.fileName();
		if (entry.size() > 0
			&& (name == prefix || name.startsWith(prefix + u'.'))) {
			return entry.absoluteFilePath();
		}
	}
	return {};
}

void RemoveDeletedMediaFiles(
		qint64 accountId,
		qint64 peerId,
		qint64 messageId) {
	RemoveMediaPrefixes(QSet<QString>{
		MediaPrefix(accountId, peerId, messageId) });
}

void PruneDeletedMediaDir(qint64 maxBytes) {
	if (maxBytes <= 0) {
		return;
	}
	static auto pruneMutex = QMutex();
	if (!pruneMutex.tryLock()) {
		return;
	}
	const auto unlock = gsl::finally([] { pruneMutex.unlock(); });
	auto entries = QDir(DeletedMediaDir()).entryInfoList(
		QDir::Files | QDir::NoDotAndDotDot,
		QDir::Time | QDir::Reversed);
	qint64 total = 0;
	for (const auto &entry : entries) {
		total += entry.size();
	}
	if (total <= maxBytes) {
		return;
	}
	const auto target = (maxBytes * 9) / 10;
	const auto now = QDateTime::currentDateTimeUtc();
	auto referencedNames = QSet<QString>();
	auto referencedPrefixes = QSet<QString>();
	{
		QMutexLocker lock(&DbMutex());
		if (auto *db = EnsureOpenLocked()) {
			sqlite3_stmt *stmt = nullptr;
			const char *sql =
				"SELECT account_id, peer_id, message_id, "
				"json_extract(snapshot, '$.mp'), json_extract(snapshot, '$.tpath') "
				"FROM deleted_messages WHERE local_deleted = 0";
			if (sqlite3_prepare_v2(db, sql, -1, &stmt, nullptr) == SQLITE_OK) {
				while (sqlite3_step(stmt) == SQLITE_ROW) {
					const auto acc = sqlite3_column_int64(stmt, 0);
					const auto peer = quint64(sqlite3_column_int64(stmt, 1));
					const auto mid = qint64(sqlite3_column_int64(stmt, 2));
					if (peer != 0 && mid != 0) {
						referencedPrefixes.insert(MediaPrefix(acc, peer, mid));
					}
					if (const auto *raw = sqlite3_column_text(stmt, 3)) {
						const auto mp = QString::fromUtf8(reinterpret_cast<const char*>(raw));
						if (!mp.isEmpty()) {
							referencedNames.insert(QFileInfo(mp).fileName());
						}
					}
					if (const auto *raw = sqlite3_column_text(stmt, 4)) {
						const auto tp = QString::fromUtf8(reinterpret_cast<const char*>(raw));
						if (!tp.isEmpty()) {
							referencedNames.insert(QFileInfo(tp).fileName());
						}
					}
				}
				sqlite3_finalize(stmt);
			}
		}
	}
	for (const auto &entry : entries) {
		if (total <= target) {
			break;
		}
		const auto name = entry.fileName();
		if (entry.lastModified().toUTC().secsTo(now) < 600) {
			continue;
		}
		if (referencedNames.contains(name)) {
			continue;
		}
		auto isReferenced = false;
		for (const auto &prefix : std::as_const(referencedPrefixes)) {
			if (name.startsWith(prefix)) {
				isReferenced = true;
				break;
			}
		}
		if (isReferenced) {
			continue;
		}
		const auto size = entry.size();
		if (QFile::remove(entry.absoluteFilePath())) {
			total -= size;
		}
	}
}

void Initialize() {
	QMutexLocker lock(&DbMutex());
	EnsureOpenLocked();
}

void BeginBatch() {
	QMutexLocker lock(&DbMutex());
	auto *db = EnsureOpenLocked();
	if (!db) {
		return;
	}
	if (gBatchDepth == 0) {
		char *error = nullptr;
		if (sqlite3_exec(db, "BEGIN IMMEDIATE", nullptr, nullptr, &error) == SQLITE_OK) {
			gInTransaction = true;
		} else if (error) {
			sqlite3_free(error);
		}
	}
	++gBatchDepth;
}

void EndBatch() {
	QMutexLocker lock(&DbMutex());
	if (gBatchDepth <= 0) {
		return;
	}
	if (--gBatchDepth == 0 && gInTransaction && gDb) {
		gInTransaction = false;
		Exec(gDb, "COMMIT");
	}
}

void SaveDeletedMarker(
		qint64 accountId,
		qint64 peerId,
		qint64 messageId,
		qint64 topicId,
		qint64 markerTs,
		bool localDeleted,
		const Snapshot *snapshot) {
	QMutexLocker lock(&DbMutex());
	auto *db = EnsureOpenLocked();
	if (!db) {
		return;
	}
	auto select = Statement(db,
		"SELECT local_deleted, marker_ts FROM deleted_messages "
		"WHERE account_id = ? AND peer_id = ? AND message_id = ?");
	if (!select.ok()) {
		return;
	}
	select.bindInt(1, accountId);
	select.bindInt(2, peerId);
	select.bindInt(3, messageId);
	bool exists = false;
	qint64 oldTs = 0;
	qint64 oldLocal = 0;
	if (select.step()) {
		exists = true;
		oldLocal = sqlite3_column_int64(select.get(), 0);
		oldTs = sqlite3_column_int64(select.get(), 1);
	}
	if (!localDeleted && oldLocal) {
		return;
	}
	const auto ts = std::max(markerTs, oldTs);
	if (!exists) {
		const auto json = snapshot ? SnapshotJsonText(*snapshot) : QString();
		auto insert = Statement(db,
			"INSERT INTO deleted_messages("
			"account_id, peer_id, message_id, topic_id, marker_ts, local_deleted, snapshot"
			") VALUES(?, ?, ?, ?, ?, ?, ?)");
		if (!insert.ok()) {
			return;
		}
		insert.bindInt(1, accountId);
		insert.bindInt(2, peerId);
		insert.bindInt(3, messageId);
		insert.bindInt(4, topicId);
		insert.bindInt(5, ts);
		insert.bindInt(6, localDeleted ? 1 : 0);
		insert.bindText(7, localDeleted ? QString() : json);
		insert.done();
		return;
	}
	if (localDeleted) {
		auto update = Statement(db,
			"UPDATE deleted_messages SET topic_id = ?, marker_ts = ?, "
			"local_deleted = 1, snapshot = '' "
			"WHERE account_id = ? AND peer_id = ? AND message_id = ?");
		if (!update.ok()) {
			return;
		}
		update.bindInt(1, topicId);
		update.bindInt(2, ts);
		update.bindInt(3, accountId);
		update.bindInt(4, peerId);
		update.bindInt(5, messageId);
		update.done();
		return;
	}
	if (snapshot) {
		auto update = Statement(db,
			"UPDATE deleted_messages SET topic_id = ?, marker_ts = ?, snapshot = ? "
			"WHERE account_id = ? AND peer_id = ? AND message_id = ?");
		if (!update.ok()) {
			return;
		}
		update.bindInt(1, topicId);
		update.bindInt(2, ts);
		update.bindText(3, SnapshotJsonText(*snapshot));
		update.bindInt(4, accountId);
		update.bindInt(5, peerId);
		update.bindInt(6, messageId);
		update.done();
	} else {
		auto update = Statement(db,
			"UPDATE deleted_messages SET topic_id = ?, marker_ts = ? "
			"WHERE account_id = ? AND peer_id = ? AND message_id = ?");
		if (!update.ok()) {
			return;
		}
		update.bindInt(1, topicId);
		update.bindInt(2, ts);
		update.bindInt(3, accountId);
		update.bindInt(4, peerId);
		update.bindInt(5, messageId);
		update.done();
	}
}

QVector<DeletedMarkerRow> AllDeletedMarkers(qint64 accountId) {
	QMutexLocker lock(&DbMutex());
	auto result = QVector<DeletedMarkerRow>();
	auto *db = EnsureOpenLocked();
	if (!db) {
		return result;
	}
	constexpr auto kSelectCols =
		"SELECT account_id, peer_id, message_id, topic_id, marker_ts, local_deleted, "
		"CASE WHEN local_deleted = 0 AND json_valid(snapshot) AND ("
		"COALESCE(json_extract(snapshot, '$.x'), '') != '' "
		"OR (json_type(snapshot, '$.ent') = 'array' AND json_array_length(json_extract(snapshot, '$.ent')) > 0) "
		"OR COALESCE(json_extract(snapshot, '$.mp'), '') != '' "
		"OR COALESCE(json_extract(snapshot, '$.mt'), '') != '' "
		"OR COALESCE(json_extract(snapshot, '$.mk'), '') != '' "
		"OR COALESCE(json_extract(snapshot, '$.mname'), '') != '' "
		"OR COALESCE(json_extract(snapshot, '$.mime'), '') != '' "
		"OR COALESCE(json_extract(snapshot, '$.dur'), 0) > 0 "
		"OR COALESCE(json_extract(snapshot, '$.w'), 0) > 0 "
		"OR COALESCE(json_extract(snapshot, '$.h'), 0) > 0 "
		"OR COALESCE(json_extract(snapshot, '$.fwdn'), '') != '' "
		"OR COALESCE(json_extract(snapshot, '$.fwda'), '') != '' "
		"OR COALESCE(json_extract(snapshot, '$.rpm'), 0) != 0"
		") THEN 1 ELSE 0 END "
		"FROM deleted_messages";
	auto stmt = accountId
		? Statement(db, QByteArray(kSelectCols) + " WHERE account_id = ?")
		: Statement(db, QByteArray(kSelectCols));
	if (!stmt.ok()) {
		return result;
	}
	if (accountId) {
		stmt.bindInt(1, accountId);
	}
	while (stmt.step()) {
		result.push_back(DeletedMarkerRow{
			.accountId = sqlite3_column_int64(stmt.get(), 0),
			.peerId = sqlite3_column_int64(stmt.get(), 1),
			.messageId = sqlite3_column_int64(stmt.get(), 2),
			.topicId = sqlite3_column_int64(stmt.get(), 3),
			.markerTs = sqlite3_column_int64(stmt.get(), 4),
			.localDeleted = (sqlite3_column_int64(stmt.get(), 5) != 0),
			.hasContent = (sqlite3_column_int64(stmt.get(), 6) != 0),
		});
	}
	return result;
}

QVector<DeletedRecord> AllDeletedRecords(qint64 accountId) {
	QMutexLocker lock(&DbMutex());
	auto result = QVector<DeletedRecord>();
	auto *db = EnsureOpenLocked();
	if (!db) {
		return result;
	}
	auto stmt = accountId
		? Statement(db,
			"SELECT account_id, peer_id, message_id, topic_id, marker_ts, local_deleted, snapshot "
			"FROM deleted_messages WHERE account_id = ?")
		: Statement(db,
			"SELECT account_id, peer_id, message_id, topic_id, marker_ts, local_deleted, snapshot "
			"FROM deleted_messages");
	if (!stmt.ok()) {
		return result;
	}
	if (accountId) {
		stmt.bindInt(1, accountId);
	}
	while (stmt.step()) {
		result.push_back(ReadDeleted(stmt.get()));
	}
	return result;
}

QVector<DeletedRecord> QueryDeleted(
		qint64 accountId,
		qint64 peerId,
		qint64 topicId,
		const QString &search,
		int offset,
		int limit) {
	QMutexLocker lock(&DbMutex());
	auto result = QVector<DeletedRecord>();
	auto *db = EnsureOpenLocked();
	if (!db) {
		return result;
	}
	auto sql = QString(
		"SELECT account_id, peer_id, message_id, topic_id, marker_ts, local_deleted, snapshot "
		"FROM deleted_messages WHERE local_deleted = 0 AND account_id = ?");
	auto binds = QVector<QPair<int, QVariant>>();
	binds.push_back({ 1, accountId });
	int index = 2;
	if (peerId != 0) {
		sql += u" AND peer_id = ?"_q;
		binds.push_back({ index++, peerId });
	}
	if (topicId >= 0) {
		sql += u" AND topic_id = ?"_q;
		binds.push_back({ index++, topicId });
	}
	if (!search.trimmed().isEmpty()) {
		const auto pattern = u"%"_q + EscapeLike(search.trimmed()) + u"%"_q;
		sql += u" AND ((json_valid(snapshot) AND ("
			"COALESCE(json_extract(snapshot, '$.x'), '') LIKE ? ESCAPE '\\' "
			"OR COALESCE(json_extract(snapshot, '$.mname'), '') LIKE ? ESCAPE '\\' "
			"OR COALESCE(json_extract(snapshot, '$.fwdn'), '') LIKE ? ESCAPE '\\' "
			"OR COALESCE(json_extract(snapshot, '$.pa'), '') LIKE ? ESCAPE '\\')) "
			"OR (NOT json_valid(snapshot) AND snapshot LIKE ? ESCAPE '\\'))"_q;
		for (auto i = 0; i < 5; ++i) {
			binds.push_back({ index++, pattern });
		}
	}
	sql += u" ORDER BY message_id DESC"_q;
	if (limit > 0) {
		sql += u" LIMIT ? OFFSET ?"_q;
		binds.push_back({ index++, limit });
		binds.push_back({ index++, std::max(offset, 0) });
	}
	auto stmt = Statement(db, sql.toUtf8());
	if (!stmt.ok()) {
		return result;
	}
	for (const auto &bind : binds) {
		if (bind.second.typeId() == QMetaType::QString) {
			stmt.bindText(bind.first, bind.second.toString());
		} else {
			stmt.bindInt(bind.first, bind.second.toLongLong());
		}
	}
	while (stmt.step()) {
		result.push_back(ReadDeleted(stmt.get()));
	}
	return result;
}

bool HasDeletedForPeer(qint64 accountId, qint64 peerId) {
	QMutexLocker lock(&DbMutex());
	auto *db = EnsureOpenLocked();
	if (!db) {
		return false;
	}
	auto stmt = Statement(db,
		"SELECT 1 FROM deleted_messages "
		"WHERE account_id = ? AND peer_id = ? AND local_deleted = 0 LIMIT 1");
	if (!stmt.ok()) {
		return false;
	}
	stmt.bindInt(1, accountId);
	stmt.bindInt(2, peerId);
	return stmt.step();
}

bool UpdateDeletedMediaPath(
		qint64 accountId,
		qint64 peerId,
		qint64 messageId,
		const QString &path) {
	QMutexLocker lock(&DbMutex());
	auto *db = EnsureOpenLocked();
	if (!db) {
		return false;
	}
	auto json = QString();
	{
		auto select = Statement(db,
			"SELECT snapshot FROM deleted_messages "
			"WHERE account_id = ? AND peer_id = ? AND message_id = ? "
			"AND local_deleted = 0");
		if (!select.ok()) {
			return false;
		}
		select.bindInt(1, accountId);
		select.bindInt(2, peerId);
		select.bindInt(3, messageId);
		if (!select.step()) {
			return false;
		}
		const auto *text = sqlite3_column_text(select.get(), 0);
		json = text ? QString::fromUtf8(reinterpret_cast<const char*>(text)) : QString();
	}
	auto object = QJsonObject();
	if (!json.isEmpty()) {
		const auto doc = QJsonDocument::fromJson(json.toUtf8());
		if (doc.isObject()) {
			object = doc.object();
		}
	}
	object.insert(u"mp"_q, path);
	auto update = Statement(db,
		"UPDATE deleted_messages SET snapshot = ? "
		"WHERE account_id = ? AND peer_id = ? AND message_id = ? "
		"AND local_deleted = 0");
	if (!update.ok()) {
		return false;
	}
	update.bindText(
		1,
		QString::fromUtf8(QJsonDocument(object).toJson(QJsonDocument::Compact)));
	update.bindInt(2, accountId);
	update.bindInt(3, peerId);
	update.bindInt(4, messageId);
	return update.done() && sqlite3_changes(db) > 0;
}

int ClearDeleted(qint64 accountId, qint64 peerId, qint64 topicId) {
	QMutexLocker lock(&DbMutex());
	auto *db = EnsureOpenLocked();
	if (!db) {
		return 0;
	}
	auto sql = QString(
		"DELETE FROM deleted_messages "
		"WHERE account_id = ? AND local_deleted = 0");
	if (peerId != 0) {
		sql += u" AND peer_id = ?"_q;
	}
	if (topicId >= 0) {
		sql += u" AND topic_id = ?"_q;
	}
	auto ids = QVector<QPair<qint64, qint64>>();
	{
		auto selectSql = QString(
			"SELECT peer_id, message_id FROM deleted_messages "
			"WHERE account_id = ? AND local_deleted = 0");
		if (peerId != 0) {
			selectSql += u" AND peer_id = ?"_q;
		}
		if (topicId >= 0) {
			selectSql += u" AND topic_id = ?"_q;
		}
		auto select = Statement(db, selectSql.toUtf8());
		if (select.ok()) {
			int index = 1;
			select.bindInt(index++, accountId);
			if (peerId != 0) {
				select.bindInt(index++, peerId);
			}
			if (topicId >= 0) {
				select.bindInt(index++, topicId);
			}
			while (select.step()) {
				ids.push_back({
					sqlite3_column_int64(select.get(), 0),
					sqlite3_column_int64(select.get(), 1),
				});
			}
		}
	}
	auto stmt = Statement(db, sql.toUtf8());
	if (!stmt.ok()) {
		return 0;
	}
	int index = 1;
	stmt.bindInt(index++, accountId);
	if (peerId != 0) {
		stmt.bindInt(index++, peerId);
	}
	if (topicId >= 0) {
		stmt.bindInt(index++, topicId);
	}
	stmt.done();
	const auto changed = sqlite3_changes(db);
	if (changed > 0 && !ids.isEmpty()) {
		auto prefixes = QSet<QString>();
		for (const auto &id : ids) {
			prefixes.insert(MediaPrefix(accountId, id.first, id.second));
		}
		RemoveMediaPrefixes(prefixes);
	}
	return changed;
}

qint64 AddEditedRevision(const Snapshot &snapshot) {
	QMutexLocker lock(&DbMutex());
	auto *db = EnsureOpenLocked();
	if (!db) {
		return 0;
	}
	auto stmt = Statement(db,
		"INSERT INTO edited_messages("
		"account_id, peer_id, message_id, topic_id, edit_date, created_at, snapshot"
		") VALUES(?, ?, ?, ?, ?, ?, ?)");
	if (!stmt.ok()) {
		return 0;
	}
	const auto createdAt = snapshot.createdAt
		? snapshot.createdAt
		: int32(base::unixtime::now());
	stmt.bindInt(1, snapshot.accountId);
	stmt.bindInt(2, snapshot.peerId);
	stmt.bindInt(3, snapshot.messageId);
	stmt.bindInt(4, snapshot.topicId);
	stmt.bindInt(5, snapshot.editDate);
	stmt.bindInt(6, createdAt);
	stmt.bindText(7, SnapshotJsonText(snapshot));
	if (!stmt.done()) {
		return 0;
	}
	return sqlite3_last_insert_rowid(db);
}

bool DeleteEditedRevision(qint64 id) {
	QMutexLocker lock(&DbMutex());
	auto *db = EnsureOpenLocked();
	if (!db) {
		return false;
	}
	auto stmt = Statement(db, "DELETE FROM edited_messages WHERE id = ?");
	if (!stmt.ok()) {
		return false;
	}
	stmt.bindInt(1, id);
	return stmt.done() && sqlite3_changes(db) > 0;
}

QVector<EditedRecord> QueryEdits(
		qint64 accountId,
		qint64 peerId,
		qint64 messageId,
		const QString &search,
		int offset,
		int limit) {
	QMutexLocker lock(&DbMutex());
	auto result = QVector<EditedRecord>();
	auto *db = EnsureOpenLocked();
	if (!db) {
		return result;
	}
	auto sql = QString(
		"SELECT id, account_id, peer_id, message_id, topic_id, edit_date, created_at, snapshot "
		"FROM edited_messages WHERE account_id = ?");
	auto binds = QVector<QPair<int, QVariant>>();
	binds.push_back({ 1, accountId });
	int index = 2;
	if (peerId != 0) {
		sql += u" AND peer_id = ?"_q;
		binds.push_back({ index++, peerId });
	}
	if (messageId != 0) {
		sql += u" AND message_id = ?"_q;
		binds.push_back({ index++, messageId });
	}
	if (!search.trimmed().isEmpty()) {
		const auto pattern = u"%"_q + EscapeLike(search.trimmed()) + u"%"_q;
		sql += u" AND ((json_valid(snapshot) AND ("
			"COALESCE(json_extract(snapshot, '$.x'), '') LIKE ? ESCAPE '\\' "
			"OR COALESCE(json_extract(snapshot, '$.mname'), '') LIKE ? ESCAPE '\\' "
			"OR COALESCE(json_extract(snapshot, '$.fwdn'), '') LIKE ? ESCAPE '\\' "
			"OR COALESCE(json_extract(snapshot, '$.pa'), '') LIKE ? ESCAPE '\\')) "
			"OR (NOT json_valid(snapshot) AND snapshot LIKE ? ESCAPE '\\'))"_q;
		for (auto i = 0; i < 5; ++i) {
			binds.push_back({ index++, pattern });
		}
	}
	sql += u" ORDER BY id DESC"_q;
	if (limit > 0) {
		sql += u" LIMIT ? OFFSET ?"_q;
		binds.push_back({ index++, limit });
		binds.push_back({ index++, std::max(offset, 0) });
	}
	auto stmt = Statement(db, sql.toUtf8());
	if (!stmt.ok()) {
		return result;
	}
	for (const auto &bind : binds) {
		if (bind.second.typeId() == QMetaType::QString) {
			stmt.bindText(bind.first, bind.second.toString());
		} else {
			stmt.bindInt(bind.first, bind.second.toLongLong());
		}
	}
	while (stmt.step()) {
		result.push_back(ReadEdited(stmt.get()));
	}
	return result;
}

QVector<EditedRecord> AllEditedRecords(qint64 accountId) {
	return QueryEdits(accountId, 0, 0, QString(), 0, 0);
}

bool HasEdits(qint64 accountId, qint64 peerId, qint64 messageId) {
	QMutexLocker lock(&DbMutex());
	auto *db = EnsureOpenLocked();
	if (!db) {
		return false;
	}
	auto stmt = Statement(db,
		"SELECT 1 FROM edited_messages "
		"WHERE account_id = ? AND peer_id = ? AND message_id = ? LIMIT 1");
	if (!stmt.ok()) {
		return false;
	}
	stmt.bindInt(1, accountId);
	stmt.bindInt(2, peerId);
	stmt.bindInt(3, messageId);
	return stmt.step();
}

} // namespace Novagram::Archive
