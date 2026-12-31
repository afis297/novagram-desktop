/*
This file is part of Novagram Desktop Client.
*/
#include "novagram/novagram_keep.h"
#include "novagram/novagram_keep_util.h"
#include "novagram/novagram_history.h"
#include "novagram/novagram_options.h"
#include "novagram/novagram_paths.h"

#include "api/api_text_entities.h"
#include "base/timer.h"
#include "base/unixtime.h"
#include "base/weak_ptr.h"
#include "core/application.h"
#include "crl/crl_async.h"
#include "crl/crl_on_main.h"
#include "data/data_document.h"
#include "data/data_document_media.h"
#include "data/data_file_origin.h"
#include "data/data_media_types.h"
#include "data/data_msg_id.h"
#include "data/data_peer.h"
#include "data/data_photo.h"
#include "data/data_photo_media.h"
#include "data/data_session.h"
#include "history/history.h"
#include "history/history_item.h"
#include "main/main_session.h"
#include "mtproto/mtp_instance.h"
#include "storage/file_download.h"
#include "tgw/tgw_storage.h"

#include <QtCore/QDateTime>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QMutex>
#include <QtCore/QMutexLocker>
#include <QtCore/QSaveFile>

#include <algorithm>
#include <limits>
#include <map>
#include <memory>
#include <set>
#include <tuple>
#include <vector>

using namespace Novagram::KeepDetail;

namespace Novagram::Deleted {
namespace {

struct Marker {
	qint64 accountId = 0;
	qint64 peerId = 0; // signed wire peer id
	qint64 messageId = 0;
	qint64 topicId = 0;
	qint64 markerTs = 0;
	bool localDeleted = false;
	bool hasContent = false;
};

[[nodiscard]] bool SnapshotHasContent(const Archive::Snapshot &snapshot) {
	return !snapshot.text.isEmpty()
		|| !snapshot.entities.isEmpty()
		|| !snapshot.mediaPath.isEmpty()
		|| !snapshot.mediaType.isEmpty()
		|| !snapshot.mediaKind.isEmpty()
		|| !snapshot.mediaTitle.isEmpty()
		|| !snapshot.mimeType.isEmpty()
		|| snapshot.mediaDuration > 0
		|| snapshot.mediaWidth > 0
		|| snapshot.mediaHeight > 0
		|| !snapshot.fwdName.isEmpty()
		|| !snapshot.fwdPostAuthor.isEmpty()
		|| snapshot.replyMessageId != 0;
}

using Key = std::tuple<qint64, qint64, qint64>; // account id, wire peer id, message id

QMutex &DeletedMutex() {
	static auto mutex = QMutex();
	return mutex;
}

std::map<Key, Marker> &MarkersRef() {
	static auto markers = std::map<Key, Marker>();
	return markers;
}

bool &LoadedRef() {
	static bool loaded = false;
	return loaded;
}

[[nodiscard]] qint64 ResolveAccount(qint64 accountId) {
	return accountId ? accountId : Archive::CurrentAccountId();
}

[[nodiscard]] quint64 InternalPeerFromWire(qint64 wire) {
	return FromWireValue(QJsonValue(QString::number(wire)));
}

[[nodiscard]] qint64 WireFromInternal(quint64 internal) {
	return ToWirePeerId(internal).toLongLong();
}

[[nodiscard]] qint64 MessagePeerWire(FullMsgId id) {
	return WireFromInternal(id.peer.value);
}

[[nodiscard]] FullMsgId FullIdFromWire(qint64 wirePeer, qint64 messageId) {
	return FullMsgId(
		PeerId(PeerIdHelper(InternalPeerFromWire(wirePeer))),
		MsgId(messageId));
}

[[nodiscard]] qint64 AccountFor(const Main::Session *session) {
	return session
		? qint64(session->userId().bare & PeerId::kChatTypeMask)
		: Archive::CurrentAccountId();
}

void StoreMarkerInCache(const Marker &marker) {
	MarkersRef()[{ marker.accountId, marker.peerId, marker.messageId }] = marker;
}

void MigrateLegacyLocked() {
	const auto path = DataFilePath(u"novagram_deleted.json"_q);
	auto file = QFile(path);
	if (!file.exists()) {
		return;
	}
	if (!file.open(QIODevice::ReadOnly)) {
		return;
	}
	const auto doc = QJsonDocument::fromJson(file.readAll());
	file.close();
	if (!doc.isObject()) {
		return;
	}
	const auto root = doc.object();
	const auto account = Archive::CurrentAccountId();
	const auto importEntry = [&](const QJsonObject &value, bool local) {
		auto snapshot = Archive::FromJson(value);
		if (snapshot.peerId == 0 || snapshot.messageId == 0) {
			return;
		}
		snapshot.accountId = account;
		const auto ts = JsonInt64(value.value(u"t"_q));
		const auto hasContent = value.contains(u"x"_q)
			|| value.contains(u"mp"_q)
			|| value.contains(u"mt"_q)
			|| value.contains(u"mk"_q)
			|| !snapshot.text.isEmpty()
			|| !snapshot.mediaPath.isEmpty()
			|| !snapshot.mediaType.isEmpty()
			|| !snapshot.mediaKind.isEmpty();
		Archive::SaveDeletedMarker(
			account,
			snapshot.peerId,
			snapshot.messageId,
			snapshot.topicId,
			ts,
			local,
			(local || !hasContent) ? nullptr : &snapshot);
	};
	for (const auto &value : root.value(u"deleted"_q).toArray()) {
		importEntry(value.toObject(), false);
	}
	for (const auto &value : root.value(u"localDeleted"_q).toArray()) {
		importEntry(value.toObject(), true);
	}
	const auto migrated = path + u".migrated"_q;
	QFile::remove(migrated);
	QFile::rename(path, migrated);
}

void EnsureLoadedLocked() {
	if (LoadedRef()) {
		return;
	}
	LoadedRef() = true;
	Archive::Initialize();
	MigrateLegacyLocked();
	const auto records = Archive::AllDeletedMarkers();
	for (const auto &record : records) {
		StoreMarkerInCache(Marker{
			.accountId = record.accountId,
			.peerId = record.peerId,
			.messageId = record.messageId,
			.topicId = record.topicId,
			.markerTs = record.markerTs,
			.localDeleted = record.localDeleted,
			.hasContent = record.hasContent,
		});
	}
}

struct PendingMedia {
	base::weak_ptr<Main::Session> session;
	qint64 accountId = 0;
	qint64 peerId = 0;
	qint64 messageId = 0;
	QString dest;
	std::shared_ptr<Data::PhotoMedia> photo;
	std::shared_ptr<Data::DocumentMedia> document;
	int ticks = 0;
};

std::vector<std::shared_ptr<PendingMedia>> &PendingMediaRef() {
	static auto pending = std::vector<std::shared_ptr<PendingMedia>>();
	return pending;
}

std::unique_ptr<base::Timer> &PendingTimerRef() {
	static auto timer = std::unique_ptr<base::Timer>();
	return timer;
}

[[nodiscard]] bool WantedMediaKind(const QString &kind) {
	return kind == u"voice"_q
		|| kind == u"round"_q
		|| kind == u"image"_q
		|| kind == u"gif"_q
		|| kind == u"sticker"_q;
}

[[nodiscard]] bool ValidExtension(QString ext) {
	ext.remove(u'.');
	if (ext.isEmpty() || ext.size() > 5) {
		return false;
	}
	return std::all_of(ext.begin(), ext.end(), [](QChar ch) {
		return ch.isLetterOrNumber();
	});
}

[[nodiscard]] QString MediaExtension(
		const QString &name,
		const QString &mime,
		bool photo) {
	if (photo) {
		return u".jpg"_q;
	}
	auto ext = QFileInfo(name).suffix().toLower();
	if (ValidExtension(ext)) {
		return u'.' + ext;
	}
	if (mime.startsWith(u"audio/ogg"_q)) return u".ogg"_q;
	if (mime.startsWith(u"audio/mpeg"_q)) return u".mp3"_q;
	if (mime.startsWith(u"audio/"_q)) return u".ogg"_q;
	if (mime.startsWith(u"video/mp4"_q)) return u".mp4"_q;
	if (mime.startsWith(u"video/webm"_q)) return u".webm"_q;
	if (mime.startsWith(u"image/jpeg"_q)) return u".jpg"_q;
	if (mime.startsWith(u"image/png"_q)) return u".png"_q;
	if (mime.startsWith(u"image/webp"_q)) return u".webp"_q;
	if (mime.startsWith(u"image/gif"_q)) return u".gif"_q;
	return QString();
}

[[nodiscard]] QString ArchiveDestination(
		qint64 accountId,
		qint64 peerId,
		qint64 messageId,
		const QString &ext) {
	const auto dir = Archive::DeletedMediaDir();
	if (dir.isEmpty()) {
		return {};
	}
	return dir + u'/'
		+ u"acc%1_%2_%3%4"_q
			.arg(accountId)
			.arg(peerId)
			.arg(messageId)
			.arg(ext);
}

[[nodiscard]] QString TempArchivePath(const QString &dest) {
	const auto info = QFileInfo(dest);
	return info.absolutePath() + u"/."_q + info.fileName() + u".part"_q;
}

[[nodiscard]] bool ReplaceArchiveFile(
		const QString &temp,
		const QString &dest) {
	if (QFile::rename(temp, dest)) {
		return true;
	}
	QFile::remove(dest);
	if (QFile::rename(temp, dest)) {
		return true;
	}
	QFile::remove(temp);
	return false;
}

[[nodiscard]] QString CopyToArchive(
		const QString &sourcePath,
		const QString &dest) {
	if (sourcePath.isEmpty() || dest.isEmpty()) {
		return {};
	}
	const auto source = QFileInfo(sourcePath);
	if (!source.isFile() || source.size() <= 0) {
		return {};
	}
	const auto target = QFileInfo(dest);
	if (target.isFile() && target.size() == source.size()) {
		return target.absoluteFilePath();
	}
	QDir().mkpath(target.absolutePath());
	const auto temp = TempArchivePath(dest);
	QFile::remove(temp);
	if (!QFile::copy(source.absoluteFilePath(), temp)) {
		QFile::remove(temp);
		return {};
	}
	if (!ReplaceArchiveFile(temp, dest)) {
		return {};
	}
	return QFileInfo(dest).absoluteFilePath();
}

[[nodiscard]] bool WriteBytesToArchive(
		const QString &dest,
		const QByteArray &bytes) {
	if (dest.isEmpty() || bytes.isEmpty()) {
		return false;
	}
	QDir().mkpath(QFileInfo(dest).absolutePath());
	auto file = QSaveFile(dest);
	if (!file.open(QIODevice::WriteOnly)
		|| file.write(bytes) != bytes.size()
		|| !file.commit()) {
		file.cancelWriting();
		return false;
	}
	return true;
}

void ProcessPendingMedia() {
	auto &pending = PendingMediaRef();
	for (auto i = pending.begin(); i != pending.end();) {
		const auto entry = *i;
		// Give large/slow downloads up to 10 minutes before dropping the pending entry.
		if (!entry->session || ++entry->ticks > 600) {
			i = pending.erase(i);
			continue;
		}
		auto saved = false;
		if (entry->photo) {
			if (entry->photo->loaded()) {
				const auto temp = TempArchivePath(entry->dest);
				QFile::remove(temp);
				if (entry->photo->saveToFile(temp)) {
					saved = ReplaceArchiveFile(temp, entry->dest);
				} else {
					QFile::remove(temp);
				}
			}
		} else if (entry->document) {
			const auto bytes = entry->document->bytes();
			if (!bytes.isEmpty()) {
				saved = WriteBytesToArchive(entry->dest, bytes);
			} else if (const auto path = entry->document->owner()->filepath(true);
				!path.isEmpty()) {
				saved = !CopyToArchive(path, entry->dest).isEmpty();
			}
		}
		if (saved) {
			if (!Archive::UpdateDeletedMediaPath(
					entry->accountId,
					entry->peerId,
					entry->messageId,
					entry->dest)) {
				QFile::remove(entry->dest);
			} else {
				crl::async([] { Archive::PruneDeletedMediaDir(); });
			}
			i = pending.erase(i);
		} else {
			++i;
		}
	}
	if (pending.empty()) {
		if (auto &timer = PendingTimerRef(); timer) {
			timer->cancel();
		}
	}
}

void AddPendingMedia(std::shared_ptr<PendingMedia> entry) {
	PendingMediaRef().push_back(std::move(entry));
	auto &timer = PendingTimerRef();
	if (!timer) {
		timer = std::make_unique<base::Timer>([] { ProcessPendingMedia(); });
	}
	if (!timer->isActive()) {
		timer->callEach(1000);
	}
}

void PreservePhoto(
		not_null<Main::Session*> session,
		FullMsgId id,
		Archive::Snapshot &snapshot,
		not_null<PhotoData*> photo) {
	const auto ext = MediaExtension(QString(), QString(), true);
	const auto dest = ArchiveDestination(
		snapshot.accountId,
		snapshot.peerId,
		snapshot.messageId,
		ext);
	if (dest.isEmpty()) {
		return;
	}
	if (const auto path = snapshot.mediaPath; !path.isEmpty()) {
		if (const auto copied = CopyToArchive(path, dest); !copied.isEmpty()) {
			snapshot.mediaPath = copied;
			return;
		}
	}
	if (const auto media = photo->activeMediaView(); media && media->loaded()) {
		const auto temp = TempArchivePath(dest);
		QFile::remove(temp);
		if (media->saveToFile(temp)) {
			if (ReplaceArchiveFile(temp, dest)) {
				snapshot.mediaPath = dest;
				return;
			}
		} else {
			QFile::remove(temp);
		}
	}
	auto entry = std::make_shared<PendingMedia>();
	entry->session = base::make_weak(session);
	entry->accountId = snapshot.accountId;
	entry->peerId = snapshot.peerId;
	entry->messageId = snapshot.messageId;
	entry->dest = dest;
	entry->photo = photo->createMediaView();
	AddPendingMedia(std::move(entry));
	photo->load(id, LoadFromCloudOrLocal, false);
}

void PreserveDocument(
		not_null<Main::Session*> session,
		FullMsgId id,
		Archive::Snapshot &snapshot,
		not_null<DocumentData*> document) {
	const auto kind = snapshot.mediaKind.isEmpty()
		? Archive::DocumentMediaKind(document)
		: snapshot.mediaKind;
	const auto video = document->isVideoFile()
		|| document->mimeString().startsWith(u"video/"_q);
	const auto wanted = WantedMediaKind(kind) || video;
	if (!wanted) {
		return;
	}
	const auto ext = MediaExtension(
		document->filename(),
		document->mimeString(),
		false);
	const auto dest = ArchiveDestination(
		snapshot.accountId,
		snapshot.peerId,
		snapshot.messageId,
		ext);
	if (dest.isEmpty()) {
		return;
	}
	if (const auto path = snapshot.mediaPath; !path.isEmpty()) {
		if (const auto info = QFileInfo(path);
			info.isFile() && info.size() > 0 && info.size() <= 100 * 1024 * 1024) {
			constexpr qint64 kAsyncCopyThresholdBytes = 512 * 1024;
			if (info.size() > kAsyncCopyThresholdBytes) {
				const auto src = info.absoluteFilePath();
				const auto accountId = snapshot.accountId;
				const auto peerId = snapshot.peerId;
				const auto messageId = snapshot.messageId;
				crl::async([=] {
					const auto copied = CopyToArchive(src, dest);
					if (copied.isEmpty()) {
						return;
					}
					crl::on_main([=] {
						if (!Archive::UpdateDeletedMediaPath(
								accountId,
								peerId,
								messageId,
								copied)) {
							QFile::remove(copied);
							return;
						}
						crl::async([] { Archive::PruneDeletedMediaDir(); });
					});
				});
				return;
			}
			if (const auto copied = CopyToArchive(path, dest); !copied.isEmpty()) {
				snapshot.mediaPath = copied;
				crl::async([] { Archive::PruneDeletedMediaDir(); });
				return;
			}
		}
	}
	if (const auto media = document->activeMediaView();
		media && !media->bytes().isEmpty()) {
		if (WriteBytesToArchive(dest, media->bytes())) {
			snapshot.mediaPath = dest;
			return;
		}
	}
	constexpr auto kMaxPreservedDocumentBytes = qint64(100) * 1024 * 1024;
	if (document->size <= 0 || document->size > kMaxPreservedDocumentBytes) {
		return;
	}
	auto entry = std::make_shared<PendingMedia>();
	entry->session = base::make_weak(session);
	entry->accountId = snapshot.accountId;
	entry->peerId = snapshot.peerId;
	entry->messageId = snapshot.messageId;
	entry->dest = dest;
	entry->document = document->createMediaView();
	AddPendingMedia(std::move(entry));
	document->save(id, QString(), LoadFromCloudOrLocal, false);
}

void StoreSnapshotLocked(FullMsgId id, const Archive::Snapshot &snapshotIn) {
	auto snapshot = snapshotIn;
	if (snapshot.peerId == 0) {
		snapshot.peerId = MessagePeerWire(id);
	}
	if (snapshot.messageId == 0) {
		snapshot.messageId = id.msg.bare;
	}
	if (snapshot.accountId == 0) {
		snapshot.accountId = Archive::CurrentAccountId();
	}
	if (snapshot.createdAt == 0) {
		snapshot.createdAt = base::unixtime::now();
	}
	auto marker = Marker{
		.accountId = snapshot.accountId,
		.peerId = snapshot.peerId,
		.messageId = snapshot.messageId,
		.topicId = snapshot.topicId,
		.markerTs = base::unixtime::now(),
		.localDeleted = false,
		.hasContent = SnapshotHasContent(snapshot),
	};
	const auto i = MarkersRef().find({ marker.accountId, marker.peerId, marker.messageId });
	if (i != MarkersRef().end()) {
		if (i->second.localDeleted) {
			return;
		}
		marker.markerTs = std::max(marker.markerTs, i->second.markerTs);
	}
	Archive::SaveDeletedMarker(
		marker.accountId,
		marker.peerId,
		marker.messageId,
		marker.topicId,
		marker.markerTs,
		false,
		&snapshot);
	StoreMarkerInCache(marker);
}

[[nodiscard]] QString FallbackSnapshotText(const Archive::Snapshot &snapshot) {
	if (!snapshot.text.isEmpty()) {
		return snapshot.text;
	}
	const auto kind = !snapshot.mediaKind.isEmpty()
		? snapshot.mediaKind
		: snapshot.mediaType;
	if (kind == u"photo"_q) return u"[Фото]"_q;
	if (kind == u"voice"_q) return u"[Голосовое]"_q;
	if (kind == u"round"_q) return u"[Видеосообщение]"_q;
	if (kind == u"gif"_q) return u"[GIF]"_q;
	if (kind == u"sticker"_q) return u"[Стикер]"_q;
	if (kind == u"video"_q) return u"[Видео]"_q;
	if (kind == u"poll"_q) return u"[Опрос]"_q;
	if (kind == u"location"_q) return u"[Геолокация]"_q;
	if (kind == u"webpage"_q) return u"[Ссылка]"_q;
	if (kind == u"image"_q) {
		return snapshot.mediaTitle.isEmpty()
			? u"[Изображение]"_q
			: u"[Изображение: %1]"_q.arg(snapshot.mediaTitle);
	}
	if (!snapshot.mediaTitle.isEmpty()) {
		return u"[Файл: %1]"_q.arg(snapshot.mediaTitle);
	}
	if (kind == u"document"_q || !snapshot.mediaPath.isEmpty()) {
		return u"[Документ]"_q;
	}
	return {};
}

MTPMessage MakeMessage(
		Main::Session *session,
		FullMsgId id,
		const Archive::Snapshot &snapshot) {
	auto flags = MTPDmessage::Flags();
	if (snapshot.fromId) {
		flags |= MTPDmessage::Flag::f_from_id;
	}
	if (snapshot.out) {
		flags |= MTPDmessage::Flag::f_out;
	}
	if (snapshot.post) {
		flags |= MTPDmessage::Flag::f_post;
	}
	if (snapshot.views >= 0) {
		flags |= MTPDmessage::Flag::f_views;
	}
	if (snapshot.editDate > 0) {
		flags |= MTPDmessage::Flag::f_edit_date;
	}
	if (snapshot.replyMessageId) {
		flags |= MTPDmessage::Flag::f_reply_to;
	}
	if (!snapshot.postAuthor.isEmpty()) {
		flags |= MTPDmessage::Flag::f_post_author;
	}
	if (snapshot.groupedId) {
		flags |= MTPDmessage::Flag::f_grouped_id;
	}
	const auto replyHeader = [&]() -> MTPMessageReplyHeader {
		if (!snapshot.replyMessageId) {
			return MTPMessageReplyHeader();
		}
		using ReplyFlag = MTPDmessageReplyHeader::Flag;
		auto replyFlags = MTPDmessageReplyHeader::Flags(ReplyFlag::f_reply_to_msg_id);
		if (snapshot.replyTopId) {
			replyFlags |= ReplyFlag::f_reply_to_top_id;
		}
		if (snapshot.replyPeerId) {
			replyFlags |= ReplyFlag::f_reply_to_peer_id;
		}
		if (snapshot.replyForumTopic) {
			replyFlags |= ReplyFlag::f_forum_topic;
		}
		return MTP_messageReplyHeader(
			MTP_flags(replyFlags),
			MTP_int(int32(snapshot.replyMessageId)),
			snapshot.replyPeerId
				? peerToMTP(PeerId(PeerIdHelper(
					InternalPeerFromWire(snapshot.replyPeerId))))
				: MTPPeer(),
			MTPMessageFwdHeader(), // reply_from
			MTPMessageMedia(), // reply_media
			MTP_int(int32(snapshot.replyTopId)),
			MTP_string(), // quote_text
			MTPVector<MTPMessageEntity>(), // quote_entities
			MTP_int(0), // quote_offset
			MTP_int(0), // todo_item_id
			MTP_bytes(), // poll_option
			MTPVector<MTPRichText>()); // quote_rich
	}();
	const auto from = snapshot.fromId
		? peerToMTP(PeerId(PeerIdHelper(InternalPeerFromWire(snapshot.fromId))))
		: MTPPeer();
	const auto hasText = !snapshot.text.isEmpty();
	const auto displayText = hasText ? snapshot.text : FallbackSnapshotText(snapshot);
	const auto entities = hasText
		? Api::EntitiesToMTP(session, Archive::ParseText(snapshot).entities)
		: MTPVector<MTPMessageEntity>();
	return MTP_message(
		MTP_flags(flags),
		MTP_int(int32(id.msg.bare)),
		from,
		MTPint(), // from_boosts_applied
		MTPstring(), // from_rank
		peerToMTP(id.peer),
		MTPPeer(), // saved_peer_id
		MTPMessageFwdHeader(),
		MTPlong(), // via_bot_id
		MTPlong(), // via_business_bot_id
		MTPPeer(), // guestchat_via_from
		replyHeader,
		MTP_int(snapshot.date ? snapshot.date : int32(base::unixtime::now())),
		MTP_string(displayText),
		MTP_messageMediaEmpty(),
		MTPReplyMarkup(),
		entities,
		MTP_int(snapshot.views),
		MTPint(), // forwards
		MTPMessageReplies(),
		MTP_int(snapshot.editDate),
		MTP_string(snapshot.postAuthor),
		MTP_long(snapshot.groupedId), // grouped_id
		MTPMessageReactions(),
		MTPVector<MTPRestrictionReason>(),
		MTPint(), // ttl_period
		MTPint(), // quick_reply_shortcut_id
		MTPlong(), // effect
		MTPFactCheck(),
		MTPint(), // report_delivery_until_date
		MTPlong(), // paid_message_stars
		MTPSuggestedPost(),
		MTPint(), // schedule_repeat_period
		MTPstring(), // summary_from_language
		MTPRichMessage());
}

void ApplyKeptForPeerLocked(Main::Session *session, PeerId peer) {
	if (!session) {
		return;
	}
	const auto history = session->data().historyLoaded(peer);
	if (!history || !history->loadedAtBottom()) {
		return;
	}
	auto &data = session->data();
	const auto min = history->minMsgId();
	const auto max = history->maxMsgId();
	const auto currentAccount = AccountFor(session);
	const auto records = Archive::QueryDeleted(
		currentAccount,
		WireFromInternal(peer.value),
		-1,
		QString(),
		0,
		0);
	for (const auto &record : records) {
		if (record.localDeleted) {
			continue;
		}
		const auto id = FullIdFromWire(record.peerId, record.messageId);
		if (id.peer != peer || id.msg < min || id.msg > max) {
			continue;
		}
		if (!data.message(id)) {
			const auto &snapshot = record.snapshot;
			if (!snapshot.text.isEmpty()
				|| !snapshot.mediaPath.isEmpty()
				|| !snapshot.mediaType.isEmpty()
				|| !snapshot.mediaKind.isEmpty()
				|| !snapshot.mediaTitle.isEmpty()) {
				history->addKeptDeletedMessage(MakeMessage(session, id, snapshot));
			}
		}
		if (const auto item = data.message(id); item && !item->isDeleted()) {
			item->markDeleted();
		}
	}
}

} // namespace

void Load() {
	QMutexLocker lock(&DeletedMutex());
	EnsureLoadedLocked();
}

void Save() {
	QMutexLocker lock(&DeletedMutex());
	EnsureLoadedLocked();
}

void BeginBatch() {
	{
		QMutexLocker lock(&DeletedMutex());
		EnsureLoadedLocked();
	}
	Archive::BeginBatch();
}

void EndBatch() {
	Archive::EndBatch();
}

void MarkKept(FullMsgId id, qint64 accountId) {
	QMutexLocker lock(&DeletedMutex());
	EnsureLoadedLocked();
	const auto wirePeer = MessagePeerWire(id);
	const auto account = ResolveAccount(accountId);
	const auto key = Key{ account, wirePeer, id.msg.bare };
	if (const auto i = MarkersRef().find(key); i != MarkersRef().end() && i->second.localDeleted) {
		return;
	}
	auto marker = Marker{
		.accountId = account,
		.peerId = wirePeer,
		.messageId = id.msg.bare,
		.topicId = 0,
		.markerTs = base::unixtime::now(),
		.localDeleted = false,
	};
	if (const auto i = MarkersRef().find(key); i != MarkersRef().end()) {
		marker = i->second;
		marker.markerTs = base::unixtime::now();
	}
	Archive::SaveDeletedMarker(
		marker.accountId,
		marker.peerId,
		marker.messageId,
		marker.topicId,
		marker.markerTs,
		false,
		nullptr);
	StoreMarkerInCache(marker);
}

void MarkLocalDeleted(FullMsgId id, qint64 accountId) {
	QMutexLocker lock(&DeletedMutex());
	EnsureLoadedLocked();
	const auto wirePeer = MessagePeerWire(id);
	const auto account = ResolveAccount(accountId);
	const auto key = Key{ account, wirePeer, id.msg.bare };
	const auto now = base::unixtime::now();
	auto hadKept = false;
	auto marker = Marker{
		.accountId = account,
		.peerId = wirePeer,
		.messageId = id.msg.bare,
		.topicId = 0,
		.markerTs = now,
		.localDeleted = true,
	};
	if (const auto i = MarkersRef().find(key); i != MarkersRef().end()) {
		hadKept = !i->second.localDeleted;
		marker.accountId = i->second.accountId;
		marker.topicId = i->second.topicId;
		marker.markerTs = std::max<qint64>(now, i->second.markerTs);
	}
	Archive::SaveDeletedMarker(
		marker.accountId,
		marker.peerId,
		marker.messageId,
		marker.topicId,
		marker.markerTs,
		true,
		nullptr);
	if (hadKept) {
		Archive::RemoveDeletedMediaFiles(
			marker.accountId,
			marker.peerId,
			marker.messageId);
	}
	StoreMarkerInCache(marker);
}

bool IsKept(FullMsgId id, qint64 accountId) {
	QMutexLocker lock(&DeletedMutex());
	EnsureLoadedLocked();
	const auto key = Key{ ResolveAccount(accountId), MessagePeerWire(id), id.msg.bare };
	const auto i = MarkersRef().find(key);
	return i != MarkersRef().end() && !i->second.localDeleted;
}

bool IsLocallyDeleted(FullMsgId id, qint64 accountId) {
	QMutexLocker lock(&DeletedMutex());
	EnsureLoadedLocked();
	const auto key = Key{ ResolveAccount(accountId), MessagePeerWire(id), id.msg.bare };
	const auto i = MarkersRef().find(key);
	return i != MarkersRef().end() && i->second.localDeleted;
}

void StoreContent(
		FullMsgId id,
		const QString &text,
		qint32 date,
		quint64 from,
		bool out,
		bool post,
		qint64 accountId) {
	auto snapshot = Archive::Snapshot();
	snapshot.accountId = ResolveAccount(accountId);
	snapshot.peerId = MessagePeerWire(id);
	snapshot.messageId = id.msg.bare;
	snapshot.date = date;
	snapshot.fromId = WireFromInternal(from);
	snapshot.out = out;
	snapshot.post = post;
	snapshot.text = text;
	snapshot.createdAt = base::unixtime::now();
	StoreSnapshot(id, snapshot);
}

void StoreItem(HistoryItem *item) {
	if (!item) {
		return;
	}
	auto snapshot = Archive::Capture(item);
	const auto id = item->fullId();
	const auto session = &item->history()->session();
	if (snapshot.accountId == 0) {
		snapshot.accountId = AccountFor(session);
	}
	if (const auto media = item->media()) {
		if (const auto photo = media->photo()) {
			PreservePhoto(session, id, snapshot, photo);
		} else if (const auto document = media->document()) {
			PreserveDocument(session, id, snapshot, document);
		}
	}
	StoreSnapshot(id, snapshot);
}

void StoreSnapshot(FullMsgId id, const Archive::Snapshot &snapshot) {
	QMutexLocker lock(&DeletedMutex());
	EnsureLoadedLocked();
	StoreSnapshotLocked(id, snapshot);
}

bool HasForPeer(quint64 peerId, qint64 accountId) {
	QMutexLocker lock(&DeletedMutex());
	EnsureLoadedLocked();
	return Archive::HasDeletedForPeer(
		ResolveAccount(accountId),
		WireFromInternal(peerId));
}

int ClearForPeer(quint64 peerId, qint64 topicId, qint64 accountId) {
	QMutexLocker lock(&DeletedMutex());
	EnsureLoadedLocked();
	const auto wirePeer = WireFromInternal(peerId);
	const auto resolvedAccount = ResolveAccount(accountId);
	const auto cleared = Archive::ClearDeleted(
		resolvedAccount,
		wirePeer,
		topicId);
	for (auto it = MarkersRef().begin(); it != MarkersRef().end();) {
		if (it->second.accountId == resolvedAccount
			&& it->second.peerId == wirePeer
			&& !it->second.localDeleted
			&& (topicId < 0 || it->second.topicId == topicId)) {
			it = MarkersRef().erase(it);
		} else {
			++it;
		}
	}
	return cleared;
}

QJsonObject ExportJson(qint64 accountId) {
	QMutexLocker lock(&DeletedMutex());
	EnsureLoadedLocked();
	auto root = QJsonObject();
	auto kept = QJsonArray();
	auto local = QJsonArray();
	const auto records = Archive::AllDeletedRecords(ResolveAccount(accountId));
	for (const auto &record : records) {
		auto value = Archive::ToJson(record.snapshot);
		value.insert(u"p"_q, QString::number(record.peerId));
		value.insert(u"m"_q, QString::number(record.messageId));
		value.insert(u"t"_q, record.markerTs);
		if (record.localDeleted) {
			auto tombstone = QJsonObject();
			tombstone.insert(u"p"_q, QString::number(record.peerId));
			tombstone.insert(u"m"_q, QString::number(record.messageId));
			tombstone.insert(u"t"_q, record.markerTs);
			local.append(tombstone);
		} else {
			kept.append(value);
		}
	}
	root.insert(u"deleted"_q, kept);
	root.insert(u"localDeleted"_q, local);
	return root;
}

int MergeJson(const QJsonObject &json, qint64 accountId) {
	QMutexLocker lock(&DeletedMutex());
	EnsureLoadedLocked();
	auto changed = 0;
	const auto incomingAccount = ResolveAccount(accountId);
	for (const auto &item : json.value(u"deleted"_q).toArray()) {
		const auto value = item.toObject();
		auto snapshot = Archive::FromJson(value);
		if (snapshot.peerId == 0 || snapshot.messageId == 0) {
			continue;
		}
		snapshot.accountId = incomingAccount;
		if (!Archive::IsDeletedArchivePath(snapshot.mediaPath)) {
			snapshot.mediaPath.clear();
		}
		if (!Archive::IsDeletedArchivePath(snapshot.thumbPath)) {
			snapshot.thumbPath.clear();
		}
		const auto key = Key{ snapshot.accountId, snapshot.peerId, snapshot.messageId };
		const auto existing = MarkersRef().find(key);
		if (existing != MarkersRef().end() && existing->second.localDeleted) {
			continue;
		}
		const auto ts = JsonInt64(value.value(u"t"_q));
		const auto hasContent = SnapshotHasContent(snapshot);
		const auto existingHasContent = existing != MarkersRef().end()
			&& existing->second.hasContent;
		const auto existingTs = (existing != MarkersRef().end())
			? existing->second.markerTs
			: std::numeric_limits<qint64>::min();
		const auto updateContent = hasContent
			&& (!existingHasContent || ts >= existingTs);
		Archive::SaveDeletedMarker(
			snapshot.accountId,
			snapshot.peerId,
			snapshot.messageId,
			snapshot.topicId,
			ts,
			false,
			updateContent ? &snapshot : nullptr);
		StoreMarkerInCache(Marker{
			.accountId = snapshot.accountId,
			.peerId = snapshot.peerId,
			.messageId = snapshot.messageId,
			.topicId = snapshot.topicId,
			.markerTs = (existing != MarkersRef().end())
				? std::max(ts, existing->second.markerTs)
				: ts,
			.localDeleted = false,
			.hasContent = existingHasContent || updateContent,
		});
		++changed;
	}
	for (const auto &item : json.value(u"localDeleted"_q).toArray()) {
		const auto value = item.toObject();
		const auto peer = JsonInt64(value.value(u"p"_q));
		const auto msg = JsonInt64(value.value(u"m"_q));
		if (!peer || !msg) {
			continue;
		}
		const auto ts = JsonInt64(value.value(u"t"_q));
		const auto key = Key{ incomingAccount, peer, msg };
		const auto existing = MarkersRef().find(key);
		const auto hadKept = existing != MarkersRef().end()
			&& !existing->second.localDeleted;
		const auto markerTs = (existing != MarkersRef().end())
			? std::max(ts, existing->second.markerTs)
			: ts;
		Archive::SaveDeletedMarker(
			incomingAccount,
			peer,
			msg,
			0,
			markerTs,
			true,
			nullptr);
		if (hadKept) {
			Archive::RemoveDeletedMediaFiles(incomingAccount, peer, msg);
		}
		StoreMarkerInCache(Marker{
			.accountId = incomingAccount,
			.peerId = peer,
			.messageId = msg,
			.topicId = 0,
			.markerTs = markerTs,
			.localDeleted = true,
			.hasContent = false,
		});
		++changed;
	}
	return changed;
}

void Apply(Main::Session *session) {
	if (!session) {
		return;
	}
	const auto accountId = AccountFor(session);
	auto localByPeer = std::map<PeerId, QVector<MTPint>>();
	auto peers = std::set<PeerId>();
	{
		QMutexLocker lock(&DeletedMutex());
		EnsureLoadedLocked();
		for (const auto &[key, marker] : MarkersRef()) {
			if (marker.accountId != accountId) {
				continue;
			}
			const auto peer = PeerId(PeerIdHelper(InternalPeerFromWire(marker.peerId)));
			if (marker.localDeleted) {
				localByPeer[peer].push_back(MTP_int(int32(marker.messageId)));
			} else {
				peers.emplace(peer);
			}
		}
	}
	auto &data = session->data();
	auto toDestroy = std::vector<not_null<HistoryItem*>>();
	for (const auto &[peer, msgIds] : localByPeer) {
		auto clearIds = QVector<MTPint>();
		for (const auto &msgId : msgIds) {
			if (const auto item = data.message(FullMsgId(peer, MsgId(msgId.v)))) {
				toDestroy.push_back(item);
			} else {
				clearIds.push_back(msgId);
			}
		}
		if (!clearIds.isEmpty()) {
			Tgw::ClearMessagesStorage(session, peer, clearIds);
		}
	}
	if (!toDestroy.empty()) {
		auto histories = base::flat_set<not_null<History*>>();
		for (const auto &item : toDestroy) {
			histories.emplace(item->history());
		}
		data.notifyItemsAboutToBeDestroyed(toDestroy);
		for (const auto &item : toDestroy) {
			Tgw::DeleteMessageStorage(item);
			item->destroy();
		}
		for (const auto &history : histories) {
			if (!history->chatListMessageKnown()) {
				history->requestChatListMessage();
			}
		}
	}
	for (const auto &peer : peers) {
		ApplyKeptForPeerLocked(session, peer);
	}
}

void ApplyForPeer(Main::Session *session, PeerId peer) {
	if (!session) {
		return;
	}
	{
		QMutexLocker lock(&DeletedMutex());
		EnsureLoadedLocked();
	}
	ApplyKeptForPeerLocked(session, peer);
}

} // namespace Novagram::Deleted
