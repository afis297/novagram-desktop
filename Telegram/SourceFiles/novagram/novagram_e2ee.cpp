/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "novagram/novagram_e2ee.h"

#include "novagram/novagram_passcode.h"
#include "novagram/novagram_paths.h"

#include "base/random.h"
#include "config.h"
#include "data/data_peer.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "mtproto/mtproto_auth_key.h"
#include "storage/storage_account.h"

#include <QtCore/QBuffer>
#include <QtCore/QDataStream>
#include <QtCore/QDateTime>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QSaveFile>
#include <QtCore/QCryptographicHash>
#include <QtCore/QMessageAuthenticationCode>

#include <algorithm>
#include <array>
#include <deque>
#include <map>
#include <optional>

#include <openssl/crypto.h>
#include <openssl/evp.h>
#include <openssl/kdf.h>

namespace Novagram::E2ee {
namespace {

constexpr auto kMarker = "owp_e2ee_v1";
constexpr auto kInvitePrefix = "OWP1";
constexpr auto kReplyPrefix = "OWP2";
constexpr auto kKeySize = 32;
constexpr auto kNonceSize = 12;
constexpr auto kTagSize = 16;
constexpr auto kSaltSize = 16;
constexpr auto kHeaderSize = 8 + 4 + kSaltSize + kNonceSize;
constexpr auto kStoreVersion = qint32(4);
constexpr auto kPlainCacheLimit = 512;
constexpr auto kStoreMagic = "OWPE2EE1";

// A pairing record belongs to a pair of accounts, not to a server, so switching
// between servers with the account switcher keeps the same identity: both the
// owner id and the peer id are the real user ids.
struct PairKey {
	quint64 owner = 0;
	quint64 peer = 0;

	[[nodiscard]] auto operator<=>(const PairKey &) const = default;
};

struct Record {
	QByteArray ownPrivate;
	QByteArray ownPublic;
	QByteArray peerPublic;
	QByteArray secret;
	bool ready = false;
	bool invited = false;
	bool enabled = true;
	bool verified = false;

	[[nodiscard]] bool empty() const {
		return ownPrivate.isEmpty();
	}

	[[nodiscard]] bool valid() const {
		return ownPrivate.size() == kKeySize
			&& ownPublic.size() == kKeySize
			&& secret.size() == kKeySize
			&& (peerPublic.isEmpty() || peerPublic.size() == kKeySize);
	}
};

// The sender's ephemeral private key exists only for the moment of sending, and
// the message can't be decrypted from the peer's side by the sender, so the
// derived per-message key is kept for the own history to stay readable after a
// restart. It lives in the same wiped store, so forgetting the pair still makes
// the whole history unreadable.
struct SentKey {
	quint64 owner = 0;
	quint64 peer = 0;
	QByteArray nonce;
	QByteArray key;
};

struct Store {
	bool loaded = false;
	bool writable = false;
	std::map<PairKey, Record> records;
	std::deque<SentKey> sent;
};

using PlainCacheKey = std::tuple<quint64, quint64, bool, QString>; // owner, peer, outgoing, ciphertext

struct PlainCache {
	std::map<PlainCacheKey, QString> values;
	std::deque<PlainCacheKey> order;
};

quint64 gCacheEpoch = 0;

[[nodiscard]] std::map<quint64, Store> &GetStores() {
	static auto stores = std::map<quint64, Store>();
	return stores;
}

[[nodiscard]] Store &GetStore(quint64 owner = 0) {
	return GetStores()[owner];
}

[[nodiscard]] PlainCache &GetPlainCache() {
	static auto cache = PlainCache();
	return cache;
}

[[nodiscard]] QString StoreDirectory() {
	return cWorkingDir() + u"novagram_e2ee/"_q;
}

[[nodiscard]] QString StorePath(quint64 owner = 0) {
	return (owner != 0)
		? (StoreDirectory() + u"store_%1.e2ee"_q.arg(owner))
		: (StoreDirectory() + u"store.e2ee"_q);
}

[[nodiscard]] PairKey KeyFor(
		not_null<Main::Session*> session,
		PeerId peer) {
	return { session->userId().bare, peer.value };
}

[[nodiscard]] QByteArray Encode(const QByteArray &data) {
	return data.toBase64(QByteArray::Base64UrlEncoding
		| QByteArray::OmitTrailingEquals);
}

[[nodiscard]] QString FormatCode(const char *prefix, const QByteArray &data) {
	return QString::fromLatin1(prefix)
		+ u'-'
		+ QString::fromLatin1(Encode(data));
}

[[nodiscard]] std::optional<QByteArray> Decode(
		const QString &text,
		int expectedSize) {
	auto clean = QByteArray();
	clean.reserve(text.size());
	for (const auto ch : text) {
		if (!ch.isSpace()) {
			if (ch.unicode() > 0x7F) {
				return std::nullopt;
			}
			clean.append(char(ch.unicode()));
		}
	}
	for (const auto options : {
			QByteArray::Base64UrlEncoding,
			QByteArray::Base64Encoding }) {
		const auto decoded = QByteArray::fromBase64Encoding(
			clean,
			options | QByteArray::AbortOnBase64DecodingErrors);
		if (decoded && (expectedSize <= 0 || decoded.decoded.size() == expectedSize)) {
			return decoded.decoded;
		}
	}
	return std::nullopt;
}

[[nodiscard]] std::optional<QByteArray> DecodeCode(
		const QString &code,
		const char *expectedPrefix,
		int expectedSize) {
	auto clean = code.trimmed();
	const auto prefix = QLatin1String(expectedPrefix);
	if (!clean.startsWith(prefix, Qt::CaseInsensitive)) {
		return std::nullopt;
	}
	clean = clean.mid(prefix.size()).trimmed();
	while (!clean.isEmpty() && (clean.front() == u'-' || clean.front() == u':' || clean.front().isSpace())) {
		clean = clean.mid(1).trimmed();
	}
	while (!clean.isEmpty() && (clean.back() == u'.' || clean.back() == u',' || clean.back().isSpace())) {
		clean.chop(1);
	}
	return Decode(clean, expectedSize);
}

[[nodiscard]] bool HkdfSha256(
		const QByteArray &ikm,
		const QByteArray &salt,
		const QByteArray &info,
		QByteArray *result) {
	if (ikm.isEmpty()) {
		return false;
	}
	const auto context = EVP_PKEY_CTX_new_id(EVP_PKEY_HKDF, nullptr);
	if (!context) {
		return false;
	}
	auto ok = (EVP_PKEY_derive_init(context) == 1)
		&& (EVP_PKEY_CTX_set_hkdf_md(context, EVP_sha256()) == 1)
		&& (EVP_PKEY_CTX_set1_hkdf_salt(
			context,
			reinterpret_cast<const unsigned char*>(salt.constData()),
			salt.size()) == 1)
		&& (EVP_PKEY_CTX_set1_hkdf_key(
			context,
			reinterpret_cast<const unsigned char*>(ikm.constData()),
			ikm.size()) == 1)
		&& (EVP_PKEY_CTX_add1_hkdf_info(
			context,
			reinterpret_cast<const unsigned char*>(info.constData()),
			info.size()) == 1);
	if (ok) {
		auto length = std::size_t(kKeySize);
		auto key = QByteArray(kKeySize, Qt::Uninitialized);
		ok = (EVP_PKEY_derive(
			context,
			reinterpret_cast<unsigned char*>(key.data()),
			&length) == 1) && (length == kKeySize);
		if (ok) {
			*result = std::move(key);
		}
	}
	EVP_PKEY_CTX_free(context);
	return ok;
}

[[nodiscard]] bool GenerateKeypair(
		QByteArray *privateKey,
		QByteArray *publicKey) {
	const auto context = EVP_PKEY_CTX_new_id(EVP_PKEY_X25519, nullptr);
	if (!context) {
		return false;
	}
	auto key = (EVP_PKEY*)nullptr;
	auto ok = (EVP_PKEY_keygen_init(context) == 1)
		&& (EVP_PKEY_keygen(context, &key) == 1);
	if (ok) {
		auto length = std::size_t(kKeySize);
		auto priv = QByteArray(kKeySize, Qt::Uninitialized);
		auto pub = QByteArray(kKeySize, Qt::Uninitialized);
		ok = (EVP_PKEY_get_raw_private_key(
			key,
			reinterpret_cast<unsigned char*>(priv.data()),
			&length) == 1) && (length == kKeySize);
		if (ok) {
			length = kKeySize;
			ok = (EVP_PKEY_get_raw_public_key(
				key,
				reinterpret_cast<unsigned char*>(pub.data()),
				&length) == 1) && (length == kKeySize);
		}
		if (ok) {
			*privateKey = std::move(priv);
			*publicKey = std::move(pub);
		}
	}
	EVP_PKEY_free(key);
	EVP_PKEY_CTX_free(context);
	return ok;
}

[[nodiscard]] bool SharedSecret(
		const QByteArray &privateKey,
		const QByteArray &peerPublic,
		QByteArray *result) {
	if (privateKey.size() != kKeySize || peerPublic.size() != kKeySize) {
		return false;
	}
	const auto own = EVP_PKEY_new_raw_private_key(
		EVP_PKEY_X25519,
		nullptr,
		reinterpret_cast<const unsigned char*>(privateKey.constData()),
		privateKey.size());
	const auto peer = EVP_PKEY_new_raw_public_key(
		EVP_PKEY_X25519,
		nullptr,
		reinterpret_cast<const unsigned char*>(peerPublic.constData()),
		peerPublic.size());
	auto ok = own && peer;
	auto context = (EVP_PKEY_CTX*)nullptr;
	if (ok) {
		context = EVP_PKEY_CTX_new(own, nullptr);
		ok = context && (EVP_PKEY_derive_init(context) == 1)
			&& (EVP_PKEY_derive_set_peer(context, peer) == 1);
	}
	if (ok) {
		auto length = std::size_t(kKeySize);
		auto shared = QByteArray(kKeySize, Qt::Uninitialized);
		ok = (EVP_PKEY_derive(
			context,
			reinterpret_cast<unsigned char*>(shared.data()),
			&length) == 1) && (length == kKeySize);
		// An all-zero result means a low-order peer key, which would give
		// everybody the same key.
		if (ok && std::all_of(shared.cbegin(), shared.cend(), [](char ch) {
				return ch == 0;
			})) {
			ok = false;
		}
		if (ok) {
			*result = std::move(shared);
		}
	}
	EVP_PKEY_CTX_free(context);
	EVP_PKEY_free(own);
	EVP_PKEY_free(peer);
	return ok;
}

[[nodiscard]] bool Seal(
		const QByteArray &key,
		const QByteArray &nonce,
		const QByteArray &additional,
		const QByteArray &plain,
		QByteArray *result) {
	const auto context = EVP_CIPHER_CTX_new();
	auto ok = context
		&& (EVP_EncryptInit_ex(
			context,
			EVP_aes_256_gcm(),
			nullptr,
			nullptr,
			nullptr) == 1)
		&& (EVP_CIPHER_CTX_ctrl(
			context,
			EVP_CTRL_GCM_SET_IVLEN,
			nonce.size(),
			nullptr) == 1)
		&& (EVP_EncryptInit_ex(
			context,
			nullptr,
			nullptr,
			reinterpret_cast<const unsigned char*>(key.constData()),
			reinterpret_cast<const unsigned char*>(nonce.constData())) == 1);
	auto written = 0;
	if (ok && !additional.isEmpty()) {
		ok = (EVP_EncryptUpdate(
			context,
			nullptr,
			&written,
			reinterpret_cast<const unsigned char*>(additional.constData()),
			additional.size()) == 1);
	}
	written = 0;
	auto sealed = QByteArray(plain.size() + kTagSize, Qt::Uninitialized);
	if (ok && !plain.isEmpty()) {
		ok = (EVP_EncryptUpdate(
			context,
			reinterpret_cast<unsigned char*>(sealed.data()),
			&written,
			reinterpret_cast<const unsigned char*>(plain.constData()),
			plain.size()) == 1);
	}
	auto total = written;
	written = 0;
	if (ok) {
		ok = (EVP_EncryptFinal_ex(
			context,
			reinterpret_cast<unsigned char*>(sealed.data()) + total,
			&written) == 1);
	}
	if (ok) {
		total += written;
		sealed.resize(total + kTagSize);
		ok = (EVP_CIPHER_CTX_ctrl(
			context,
			EVP_CTRL_GCM_GET_TAG,
			kTagSize,
			reinterpret_cast<unsigned char*>(sealed.data()) + total) == 1);
	}
	if (ok) {
		*result = std::move(sealed);
	}
	EVP_CIPHER_CTX_free(context);
	return ok;
}

[[nodiscard]] bool Open(
		const QByteArray &key,
		const QByteArray &nonce,
		const QByteArray &additional,
		const QByteArray &sealed,
		QByteArray *result) {
	if (sealed.size() < kTagSize) {
		return false;
	}
	const auto length = sealed.size() - kTagSize;
	const auto context = EVP_CIPHER_CTX_new();
	auto tag = sealed.mid(length);
	auto ok = context
		&& (EVP_DecryptInit_ex(
			context,
			EVP_aes_256_gcm(),
			nullptr,
			nullptr,
			nullptr) == 1)
		&& (EVP_CIPHER_CTX_ctrl(
			context,
			EVP_CTRL_GCM_SET_IVLEN,
			nonce.size(),
			nullptr) == 1)
		&& (EVP_DecryptInit_ex(
			context,
			nullptr,
			nullptr,
			reinterpret_cast<const unsigned char*>(key.constData()),
			reinterpret_cast<const unsigned char*>(nonce.constData())) == 1);
	auto written = 0;
	if (ok && !additional.isEmpty()) {
		ok = (EVP_DecryptUpdate(
			context,
			nullptr,
			&written,
			reinterpret_cast<const unsigned char*>(additional.constData()),
			additional.size()) == 1);
	}
	written = 0;
	auto plain = QByteArray(length, Qt::Uninitialized);
	if (ok && length > 0) {
		ok = (EVP_DecryptUpdate(
			context,
			reinterpret_cast<unsigned char*>(plain.data()),
			&written,
			reinterpret_cast<const unsigned char*>(sealed.constData()),
			length) == 1);
	}
	auto total = written;
	written = 0;
	if (ok) {
		ok = (EVP_CIPHER_CTX_ctrl(
			context,
			EVP_CTRL_GCM_SET_TAG,
			kTagSize,
			tag.data()) == 1);
	}
	if (ok) {
		ok = (EVP_DecryptFinal_ex(
			context,
			reinterpret_cast<unsigned char*>(plain.data()) + total,
			&written) == 1);
	}
	if (ok) {
		plain.resize(total + written);
		*result = std::move(plain);
	}
	EVP_CIPHER_CTX_free(context);
	return ok;
}

[[nodiscard]] QByteArray WrappingKey(
		not_null<Main::Session*> session,
		const QByteArray &salt) {
	// The local storage key is wrapped with the local passcode by the app, so
	// the E2EE store inherits exactly that protection while staying outside
	// tdata, where a panic wipe reaches it through its own hook.
	const auto local = session->local().peekLegacyLocalKey();
	if (!local) {
		return {};
	}
	const auto &raw = local->data();
	auto ikm = QByteArray(
		reinterpret_cast<const char*>(raw.data()),
		int(raw.size()));
	const auto cleanseIkm = gsl::finally([&] {
		OPENSSL_cleanse(ikm.data(), std::size_t(ikm.size()));
	});
	auto key = QByteArray();
	if (!HkdfSha256(ikm, salt, QByteArray("owp_e2ee_store_v1"), &key)) {
		return {};
	}
	return key;
}

[[nodiscard]] QByteArray SerializeStore(const Store &store) {
	auto payload = QByteArray();
	{
		auto buffer = QBuffer(&payload);
		buffer.open(QIODevice::WriteOnly);
		auto stream = QDataStream(&buffer);
		stream.setVersion(QDataStream::Qt_5_1);
		stream << kStoreVersion;
		stream << qint32(store.records.size());
		for (const auto &[key, record] : store.records) {
			stream << key.owner << key.peer
				<< record.ownPrivate
				<< record.ownPublic
				<< record.peerPublic
				<< record.secret
				<< quint8(record.ready ? 1 : 0)
				<< quint8(record.invited ? 1 : 0)
				<< quint8(record.enabled ? 1 : 0)
				<< quint8(record.verified ? 1 : 0);
		}
		stream << qint32(store.sent.size());
		for (const auto &sent : store.sent) {
			stream << sent.owner << sent.peer << sent.nonce << sent.key;
		}
	}
	return payload;
}

[[nodiscard]] bool ParseStore(Store &store, const QByteArray &payload) {
	auto buffer = QBuffer(const_cast<QByteArray*>(&payload));
	buffer.open(QIODevice::ReadOnly);
	auto stream = QDataStream(&buffer);
	stream.setVersion(QDataStream::Qt_5_1);
	auto version = qint32();
	stream >> version;
	if (version != 2 && version != 3 && version != 4) {
		return false;
	}
	auto count = qint32();
	stream >> count;
	if (count < 0 || count > 100000) {
		return false;
	}
	auto records = std::map<PairKey, Record>();
	for (auto i = 0; i != count; ++i) {
		auto key = PairKey();
		auto record = Record();
		auto ready = quint8();
		auto invited = quint8();
		stream >> key.owner >> key.peer
			>> record.ownPrivate
			>> record.ownPublic
			>> record.peerPublic
			>> record.secret
			>> ready
			>> invited;
		record.ready = (ready != 0);
		record.invited = (invited != 0);
		if (version >= 3) {
			auto enabledVal = quint8(1);
			stream >> enabledVal;
			record.enabled = (enabledVal != 0);
		} else {
			record.enabled = true;
		}
		if (version >= 4) {
			auto verifiedVal = quint8(0);
			stream >> verifiedVal;
			record.verified = (verifiedVal != 0);
		} else {
			record.verified = false;
		}
		if (stream.status() != QDataStream::Ok || !record.valid()) {
			return false;
		}
		records.emplace(key, std::move(record));
	}
	auto sentCount = qint32();
	stream >> sentCount;
	if (sentCount < 0 || sentCount > 100000) {
		return false;
	}
	auto sent = std::deque<SentKey>();
	for (auto i = 0; i != sentCount; ++i) {
		auto entry = SentKey();
		stream >> entry.owner >> entry.peer >> entry.nonce >> entry.key;
		if (stream.status() != QDataStream::Ok
			|| entry.nonce.size() != kNonceSize
			|| entry.key.size() != kKeySize) {
			return false;
		}
		sent.push_back(std::move(entry));
	}
	store.records = std::move(records);
	store.sent = std::move(sent);
	return true;
}

void LoadOnce(not_null<Main::Session*> session) {
	const auto owner = session->userId().bare;
	auto &store = GetStore(owner);
	if (store.loaded) {
		return;
	}

	auto file = QFile(StorePath(owner));
	auto usingLegacy = false;
	if (!file.exists()) {
		if (QFile::exists(StorePath(0))) {
			file.setFileName(StorePath(0));
			usingLegacy = true;
		} else {
			store.loaded = true;
			store.writable = true;
			return;
		}
	}
	if (!file.open(QIODevice::ReadOnly)) {
		return;
	}
	const auto data = file.readAll();
	const auto filePath = file.fileName();
	file.close();
	const auto quarantineAndReset = [&] {
		if (!usingLegacy && owner != 0) {
			const auto backup = filePath
				+ u".corrupt."_q
				+ QString::number(QDateTime::currentMSecsSinceEpoch());
			QFile::rename(filePath, backup);
		}
		store.loaded = true;
		store.writable = true;
	};
	if (data.size() < kHeaderSize + kTagSize) {
		quarantineAndReset();
		return;
	}
	const auto magic = QByteArray(kStoreMagic, 8);
	if (!data.startsWith(magic)) {
		quarantineAndReset();
		return;
	}
	auto version = qint32();
	{
		auto versionData = data.mid(8, 4);
		auto buffer = QBuffer(&versionData);
		buffer.open(QIODevice::ReadOnly);
		auto stream = QDataStream(&buffer);
		stream.setVersion(QDataStream::Qt_5_1);
		stream >> version;
	}
	if (version != 2 && version != 3 && version != 4) {
		quarantineAndReset();
		return;
	}
	const auto header = data.left(kHeaderSize);
	const auto salt = data.mid(12, kSaltSize);
	const auto nonce = data.mid(12 + kSaltSize, kNonceSize);
	auto key = WrappingKey(session, salt);
	if (key.isEmpty()) {
		return;
	}
	const auto cleanseKey = gsl::finally([&] {
		OPENSSL_cleanse(key.data(), std::size_t(key.size()));
	});
	auto payload = QByteArray();
	const auto cleansePayload = gsl::finally([&] {
		OPENSSL_cleanse(payload.data(), std::size_t(payload.size()));
	});
	if (!Open(key, nonce, header, data.mid(kHeaderSize), &payload)) {
		quarantineAndReset();
		return;
	}
	if (!ParseStore(store, payload)) {
		quarantineAndReset();
		return;
	}
	store.loaded = true;
	store.writable = true;
}

void Save(not_null<Main::Session*> session) {
	const auto owner = session->userId().bare;
	auto &store = GetStore(owner);
	if (!store.writable) {
		return;
	}
	auto payload = SerializeStore(store);
	const auto cleansePayload = gsl::finally([&] {
		OPENSSL_cleanse(payload.data(), std::size_t(payload.size()));
	});
	auto salt = QByteArray(kSaltSize, Qt::Uninitialized);
	base::RandomFill(salt.data(), salt.size());
	auto nonce = QByteArray(kNonceSize, Qt::Uninitialized);
	base::RandomFill(nonce.data(), nonce.size());
	auto key = WrappingKey(session, salt);
	if (key.isEmpty()) {
		return;
	}
	const auto cleanseKey = gsl::finally([&] {
		OPENSSL_cleanse(key.data(), std::size_t(key.size()));
	});
	auto header = QByteArray(kStoreMagic, 8);
	{
		auto buffer = QBuffer(&header);
		buffer.open(QIODevice::WriteOnly | QIODevice::Append);
		auto stream = QDataStream(&buffer);
		stream.setVersion(QDataStream::Qt_5_1);
		stream << kStoreVersion;
	}
	header += salt + nonce;
	auto sealed = QByteArray();
	if (!Seal(key, nonce, header, payload, &sealed)) {
		return;
	}
	const auto dir = StoreDirectory();
	if (!QDir().mkpath(dir)) {
		return;
	}
	QFile::setPermissions(
		dir,
		QFileDevice::ReadOwner
			| QFileDevice::WriteOwner
			| QFileDevice::ExeOwner);
	auto file = QSaveFile(StorePath(owner));
	if (!file.open(QIODevice::WriteOnly)) {
		return;
	}
	file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
	file.write(header + sealed);
	file.commit();
}

[[nodiscard]] QByteArray MessageKey(
		const QByteArray &ephPublic,
		const QByteArray &ownPrivate,
		const QByteArray &senderPublic,
		const QByteArray &receiverPublic,
		const QByteArray &secret) {
	auto shared = QByteArray();
	if (!SharedSecret(ownPrivate, ephPublic, &shared)) {
		return {};
	}
	const auto info = QByteArray(kMarker)
		+ '|'
		+ senderPublic
		+ '|'
		+ receiverPublic;
	auto key = QByteArray();
	const auto ok = HkdfSha256(shared, secret, info, &key);
	OPENSSL_cleanse(shared.data(), std::size_t(shared.size()));
	return ok ? key : QByteArray();
}

struct Parsed {
	QByteArray ephemeral;
	QByteArray nonce;
	QByteArray sealed;
};

[[nodiscard]] std::optional<Parsed> ParseBody(const QString &text) {
	const auto prefix = QLatin1String(kMarker) + ':';
	if (text.startsWith(prefix)) {
		const auto parts = text.mid(prefix.size()).split(':');
		if (parts.size() != 3) {
			return std::nullopt;
		}
		const auto ephemeral = Decode(parts[0], kKeySize);
		const auto nonce = Decode(parts[1], kNonceSize);
		if (!ephemeral || !nonce) {
			return std::nullopt;
		}
		const auto sealedDecoded = QByteArray::fromBase64Encoding(
			parts[2].toLatin1(),
			QByteArray::Base64UrlEncoding
				| QByteArray::AbortOnBase64DecodingErrors);
		if (!sealedDecoded || sealedDecoded.decoded.size() <= kTagSize) {
			return std::nullopt;
		}
		return Parsed{
			.ephemeral = *ephemeral,
			.nonce = *nonce,
			.sealed = sealedDecoded.decoded,
		};
	}

	if (text.size() < 80 || text.contains(' ') || text.contains('\n')) {
		return std::nullopt;
	}
	const auto decoded = Decode(text, 0);
	if (!decoded || decoded->size() <= kKeySize + kNonceSize + kTagSize) {
		return std::nullopt;
	}
	return Parsed{
		.ephemeral = decoded->left(kKeySize),
		.nonce = decoded->mid(kKeySize, kNonceSize),
		.sealed = decoded->mid(kKeySize + kNonceSize),
	};
}

[[nodiscard]] QByteArray AdditionalData(const Parsed &parsed) {
	return QByteArray(kMarker) + '|' + parsed.ephemeral + parsed.nonce;
}

[[nodiscard]] const Record *FindRecord(const PairKey &key) {
	const auto &records = GetStore(key.owner).records;
	const auto i = records.find(key);
	return (i != records.end() && !i->second.empty())
		? &i->second
		: nullptr;
}

[[nodiscard]] Record *FindWritableRecord(const PairKey &key) {
	auto &records = GetStore(key.owner).records;
	const auto i = records.find(key);
	return (i != records.end() && !i->second.empty())
		? &i->second
		: nullptr;
}

[[nodiscard]] const SentKey *FindSentKey(
		const PairKey &key,
		const QByteArray &nonce) {
	const auto &sent = GetStore(key.owner).sent;
	for (auto i = sent.rbegin(); i != sent.rend(); ++i) {
		if (i->owner == key.owner
			&& i->peer == key.peer
			&& i->nonce == nonce) {
			return &*i;
		}
	}
	return nullptr;
}

void RememberSent(
		const PairKey &key,
		const QByteArray &nonce,
		const QByteArray &messageKey) {
	auto &sent = GetStore(key.owner).sent;
	sent.push_back(SentKey{
		.owner = key.owner,
		.peer = key.peer,
		.nonce = nonce,
		.key = messageKey,
	});
}

void CachePlain(const PairKey &key, bool outgoing, const QString &text, const QString &plain) {
	auto &cache = GetPlainCache();
	const auto cacheKey = PlainCacheKey{ key.owner, key.peer, outgoing, text };
	const auto [it, inserted] = cache.values.insert_or_assign(cacheKey, plain);
	if (inserted) {
		cache.order.push_back(cacheKey);
	}
	while (cache.order.size() > kPlainCacheLimit) {
		cache.values.erase(cache.order.front());
		cache.order.pop_front();
	}
}

void ClearPlainCache() {
	GetPlainCache().values.clear();
	GetPlainCache().order.clear();
	++gCacheEpoch;
}

[[nodiscard]] QByteArray ReplyProof(
		const QByteArray &secret,
		const QByteArray &inviterPublic,
		const QByteArray &responderPublic) {
	const auto data = QByteArray("owp_reply_v1|")
		+ inviterPublic
		+ '|'
		+ responderPublic;
	return QMessageAuthenticationCode::hash(
		data,
		secret,
		QCryptographicHash::Sha256);
}

[[nodiscard]] QString FingerprintHash(
		const Record &record,
		const QByteArray &otherPublic) {
	const auto first = (otherPublic < record.ownPublic)
		? otherPublic
		: record.ownPublic;
	const auto second = (otherPublic < record.ownPublic)
		? record.ownPublic
		: otherPublic;
	const auto data = QByteArray("owp_fp_v1") + first + second + record.secret;
	const auto digest = [&] {
		auto result = QByteArray(32, Qt::Uninitialized);
		auto length = uint(0);
		EVP_Digest(
			data.constData(),
			data.size(),
			reinterpret_cast<unsigned char*>(result.data()),
			&length,
			EVP_sha256(),
			nullptr);
		return result;
	}();
	return QString::fromLatin1(digest.toHex().toUpper());
}

const auto kFingerprintEmoji = std::array{
	"🐶", "🐱", "🦊", "🐻",
	"🐼", "🦁", "🐮", "🐷",
	"🐸", "🐵", "🦄", "🐔",
	"🐧", "🦉", "🐢", "🐝",
};

} // namespace

void Initialize() {
	[[maybe_unused]] static const auto registered = [] {
		RegisterEncryptionKeysWipe([] { ForgetAll(); });
		return true;
	}();
}

[[maybe_unused]] const auto kInitialized = (Initialize(), true);

bool LooksEncrypted(const QString &text) {
	if (text.startsWith(QLatin1String(kMarker) + ':')) {
		return true;
	}
	if (text.size() < 80 || text.contains(' ') || text.contains('\n')) {
		return false;
	}
	for (const auto ch : text) {
		const auto u = ch.unicode();
		const auto good = (u >= 'A' && u <= 'Z')
			|| (u >= 'a' && u <= 'z')
			|| (u >= '0' && u <= '9')
			|| u == '-'
			|| u == '_'
			|| u == '=';
		if (!good) {
			return false;
		}
	}
	return true;
}

State PeerState(not_null<Main::Session*> session, PeerId peer) {
	LoadOnce(session);
	const auto record = FindRecord(KeyFor(session, peer));
	if (!record) {
		return State::None;
	}
	return record->ready ? State::Ready : State::Pending;
}

bool IsEnabled(not_null<Main::Session*> session, PeerId peer) {
	LoadOnce(session);
	const auto record = FindRecord(KeyFor(session, peer));
	return record && record->ready && record->verified && record->enabled;
}

bool IsActive(not_null<Main::Session*> session, not_null<PeerData*> peer) {
	return peer->isUser()
		&& !peer->isSelf()
		&& !peer->isBot()
		&& !peer->isServiceUser()
		&& (PeerState(session, peer->id) == State::Ready)
		&& IsEnabled(session, peer->id);
}

bool IsVerified(not_null<Main::Session*> session, PeerId peer) {
	LoadOnce(session);
	const auto record = FindRecord(KeyFor(session, peer));
	return record && record->ready && record->verified;
}

void SetVerified(
		not_null<Main::Session*> session,
		PeerId peer,
		bool verified) {
	LoadOnce(session);
	const auto key = KeyFor(session, peer);
	auto &records = GetStore(key.owner).records;
	auto it = records.find(key);
	if (it != records.end() && it->second.ready) {
		it->second.verified = verified;
		Save(session);
	}
}

void SetEnabled(not_null<Main::Session*> session, PeerId peer, bool enabled) {
	LoadOnce(session);
	const auto key = KeyFor(session, peer);
	auto &records = GetStore(key.owner).records;
	auto it = records.find(key);
	if (it != records.end() && it->second.ready) {
		it->second.enabled = enabled;
		Save(session);
	}
}

bool IsInvited(not_null<Main::Session*> session, PeerId peer) {
	LoadOnce(session);
	const auto record = FindRecord(KeyFor(session, peer));
	return record && record->invited;
}

QString CreateInvite(not_null<Main::Session*> session, PeerId peer) {
	LoadOnce(session);
	const auto key = KeyFor(session, peer);
	if (const auto existing = FindRecord(key)) {
		return existing->ready
			? QString()
			: FormatCode(
				kInvitePrefix,
				existing->ownPublic + existing->secret);
	}
	auto record = Record();
	if (!GenerateKeypair(&record.ownPrivate, &record.ownPublic)) {
		return {};
	}
	record.secret = QByteArray(kKeySize, Qt::Uninitialized);
	base::RandomFill(record.secret.data(), record.secret.size());
	if (!record.valid()) {
		return {};
	}
	GetStore(key.owner).records[key] = record;
	Save(session);
	ClearPlainCache();
	return FormatCode(kInvitePrefix, record.ownPublic + record.secret);
}

AcceptResult AcceptCode(
		not_null<Main::Session*> session,
		PeerId peer,
		const QString &code) {
	LoadOnce(session);
	const auto key = KeyFor(session, peer);
	const auto current = FindRecord(key);
	if (const auto invite = DecodeCode(code, kInvitePrefix, 2 * kKeySize)) {
		// Refuse to overwrite any existing record (ready or pending): mutual invites
		// would otherwise replace both sides' keys and leave the pair mismatched.
		if (current) {
			return {};
		}
		auto record = Record();
		if (!GenerateKeypair(&record.ownPrivate, &record.ownPublic)) {
			return {};
		}
		record.peerPublic = invite->left(kKeySize);
		record.secret = invite->mid(kKeySize);
		record.ready = true;
		record.invited = true;
		record.verified = false;
		auto sharedCheck = QByteArray();
		if (!record.valid()
			|| !SharedSecret(record.ownPrivate, record.peerPublic, &sharedCheck)) {
			OPENSSL_cleanse(record.ownPrivate.data(), std::size_t(record.ownPrivate.size()));
			OPENSSL_cleanse(record.secret.data(), std::size_t(record.secret.size()));
			return {};
		}
		OPENSSL_cleanse(sharedCheck.data(), std::size_t(sharedCheck.size()));
		GetStore(key.owner).records[key] = record;
		Save(session);
		ClearPlainCache();
		const auto proof = ReplyProof(
			record.secret,
			record.peerPublic,
			record.ownPublic);
		return {
			.kind = AcceptResult::Kind::ReplyRequired,
			.reply = FormatCode(kReplyPrefix, record.ownPublic + proof),
		};
	}
	if (const auto reply = DecodeCode(code, kReplyPrefix, 2 * kKeySize)) {
		if (!current) {
			return {};
		}
		const auto replyPublic = reply->left(kKeySize);
		const auto givenProof = reply->mid(kKeySize);
		const auto expectedProof = ReplyProof(
			current->secret,
			current->ownPublic,
			replyPublic);
		if (expectedProof.isEmpty()
			|| !Novagram::ConstantTimeEquals(expectedProof, givenProof)) {
			return {};
		}
		if (current->ready && current->peerPublic == replyPublic) {
			return { .kind = AcceptResult::Kind::Ready };
		}
		if (current->ready) {
			return {};
		}
		auto writable = FindWritableRecord(key);
		auto sharedCheck = QByteArray();
		if (writable
			&& SharedSecret(writable->ownPrivate, replyPublic, &sharedCheck)) {
			OPENSSL_cleanse(sharedCheck.data(), std::size_t(sharedCheck.size()));
			writable->peerPublic = replyPublic;
			writable->ready = true;
			writable->verified = false;
			Save(session);
			ClearPlainCache();
			return { .kind = AcceptResult::Kind::Ready };
		}
		OPENSSL_cleanse(sharedCheck.data(), std::size_t(sharedCheck.size()));
	}
	return {};
}

QString ReplyCode(not_null<Main::Session*> session, PeerId peer) {
	LoadOnce(session);
	const auto record = FindRecord(KeyFor(session, peer));
	if (!record || record->peerPublic.isEmpty()) {
		return {};
	}
	const auto proof = ReplyProof(
		record->secret,
		record->peerPublic,
		record->ownPublic);
	return FormatCode(kReplyPrefix, record->ownPublic + proof);
}

QString FingerprintEmoji(not_null<Main::Session*> session, PeerId peer) {
	LoadOnce(session);
	const auto record = FindRecord(KeyFor(session, peer));
	if (!record || record->peerPublic.isEmpty()) {
		return {};
	}
	const auto hash = FingerprintHash(*record, record->peerPublic);
	const auto bytes = QByteArray::fromHex(hash.toLatin1());
	auto result = QString();
	for (auto i = 0; i != 4; ++i) {
		const auto index = int(uchar(bytes[16 + i]) % kFingerprintEmoji.size());
		result += QString::fromUtf8(kFingerprintEmoji[index]);
	}
	return result;
}

QString FingerprintText(not_null<Main::Session*> session, PeerId peer) {
	LoadOnce(session);
	const auto record = FindRecord(KeyFor(session, peer));
	if (!record || record->peerPublic.isEmpty()) {
		return {};
	}
	const auto hash = FingerprintHash(*record, record->peerPublic).left(32);
	auto result = QString();
	for (auto i = 0; i != 8; ++i) {
		if (i) {
			result += u' ';
		}
		result += hash.mid(i * 4, 4);
	}
	return result;
}

QString Encrypt(
		not_null<Main::Session*> session,
		PeerId peer,
		const QString &text) {
	if (text.isEmpty()) {
		return {};
	}
	LoadOnce(session);
	const auto key = KeyFor(session, peer);
	const auto record = FindRecord(key);
	if (!record || !record->ready || !record->verified) {
		return {};
	}
	auto ephemeralPrivate = QByteArray();
	auto ephemeralPublic = QByteArray();
	if (!GenerateKeypair(&ephemeralPrivate, &ephemeralPublic)) {
		return {};
	}
	auto messageKey = MessageKey(
		record->peerPublic,
		ephemeralPrivate,
		record->ownPublic,
		record->peerPublic,
		record->secret);
	OPENSSL_cleanse(ephemeralPrivate.data(), std::size_t(ephemeralPrivate.size()));
	if (messageKey.isEmpty()) {
		return {};
	}
	const auto cleanseMessageKey = gsl::finally([&] {
		OPENSSL_cleanse(messageKey.data(), std::size_t(messageKey.size()));
	});
	auto nonce = QByteArray();
	do {
		nonce = QByteArray(kNonceSize, Qt::Uninitialized);
		base::RandomFill(nonce.data(), nonce.size());
	} while (FindSentKey(key, nonce));

	auto parsed = Parsed{
		.ephemeral = ephemeralPublic,
		.nonce = nonce,
	};
	auto sealed = QByteArray();
	if (!Seal(
			messageKey,
			nonce,
			AdditionalData(parsed),
			text.toUtf8(),
			&sealed)) {
		return {};
	}
	RememberSent(key, nonce, messageKey);
	const auto body = QLatin1String(kMarker)
		+ u':'
		+ QString::fromLatin1(Encode(ephemeralPublic))
		+ u':'
		+ QString::fromLatin1(Encode(nonce))
		+ u':'
		+ QString::fromLatin1(Encode(sealed));
	CachePlain(key, true, body, text);
	// Persist synchronously so own message keys survive an immediate crash/exit.
	Save(session);
	return body;
}

QString DecryptForDisplay(
		not_null<Main::Session*> session,
		PeerId peer,
		const QString &text,
		bool outgoing) {
	if (!LooksEncrypted(text)) {
		return text;
	}
	const auto isPrefixed = text.startsWith(QLatin1String(kMarker) + ':');
	const auto key = KeyFor(session, peer);
	const auto cacheKey = PlainCacheKey{ key.owner, key.peer, outgoing, text };
	auto &cache = GetPlainCache();
	if (const auto i = cache.values.find(cacheKey); i != cache.values.end()) {
		return i->second;
	}
	const auto fallback = tr::lng_owp_e2ee_unreadable(tr::now);
	const auto parsed = ParseBody(text);
	if (!parsed) {
		return isPrefixed ? fallback : text;
	}
	LoadOnce(session);
	const auto additional = AdditionalData(*parsed);

	auto messageKey = QByteArray();
	const auto cleanseMessageKey = gsl::finally([&] {
		OPENSSL_cleanse(messageKey.data(), std::size_t(messageKey.size()));
	});
	if (outgoing) {
		if (const auto sent = FindSentKey(key, parsed->nonce)) {
			messageKey = sent->key;
		}
	}
	if (!outgoing && messageKey.isEmpty()) {
		if (const auto record = FindRecord(key); record && record->ready) {
			messageKey = MessageKey(
				parsed->ephemeral,
				record->ownPrivate,
				record->peerPublic,
				record->ownPublic,
				record->secret);
		}
	}
	if (messageKey.isEmpty()) {
		return isPrefixed ? fallback : text;
	}
	auto plain = QByteArray();
	const auto cleansePlain = gsl::finally([&] {
		OPENSSL_cleanse(plain.data(), std::size_t(plain.size()));
	});
	if (!Open(messageKey, parsed->nonce, additional, parsed->sealed, &plain)) {
		return isPrefixed ? fallback : text;
	}
	const auto result = QString::fromUtf8(plain);
	CachePlain(key, outgoing, text, result);
	return result;
}

quint64 CacheEpoch() {
	return gCacheEpoch;
}

void Forget(not_null<Main::Session*> session, PeerId peer) {
	LoadOnce(session);
	const auto key = KeyFor(session, peer);
	auto &store = GetStore(key.owner);
	if (const auto it = store.records.find(key); it != store.records.end()) {
		if (!it->second.ownPrivate.isEmpty()) {
			OPENSSL_cleanse(it->second.ownPrivate.data(), std::size_t(it->second.ownPrivate.size()));
		}
		if (!it->second.secret.isEmpty()) {
			OPENSSL_cleanse(it->second.secret.data(), std::size_t(it->second.secret.size()));
		}
		store.records.erase(it);
	}
	auto &sent = store.sent;
	for (auto &entry : sent) {
		if (entry.owner == key.owner && entry.peer == key.peer) {
			if (!entry.key.isEmpty()) {
				OPENSSL_cleanse(entry.key.data(), std::size_t(entry.key.size()));
			}
		}
	}
	sent.erase(
		std::remove_if(sent.begin(), sent.end(), [&](const SentKey &entry) {
			return entry.owner == key.owner && entry.peer == key.peer;
		}),
		sent.end());
	ClearPlainCache();
	Save(session);
}

void ForgetAll() {
	for (auto &[owner, store] : GetStores()) {
		for (auto &[key, record] : store.records) {
			if (!record.ownPrivate.isEmpty()) {
				OPENSSL_cleanse(record.ownPrivate.data(), std::size_t(record.ownPrivate.size()));
			}
			if (!record.secret.isEmpty()) {
				OPENSSL_cleanse(record.secret.data(), std::size_t(record.secret.size()));
			}
		}
		for (auto &sent : store.sent) {
			if (!sent.key.isEmpty()) {
				OPENSSL_cleanse(sent.key.data(), std::size_t(sent.key.size()));
			}
		}
	}
	GetStores().clear();
	ClearPlainCache();
	const auto removeSafe = [](const QString &path) {
		if (QFileInfo(path).isSymLink()) {
			QFile::remove(path);
			return;
		}
		EraseFileSecure(path);
	};
	const auto dir = QDir(StoreDirectory());
	if (dir.exists()) {
		for (const auto &file : dir.entryList({ u"store*.e2ee"_q, u"*.cache"_q }, QDir::Files)) {
			removeSafe(dir.filePath(file));
		}
	}
	removeSafe(StorePath(0));
}

} // namespace Novagram::E2ee
