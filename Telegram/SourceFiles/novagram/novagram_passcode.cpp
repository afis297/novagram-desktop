/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "novagram/novagram_passcode.h"

#include "base/flat_set.h"
#include "base/openssl_help.h"
#include "base/random.h"
#include "config.h"
#include "core/application.h"
#include "main/main_account.h"
#include "main/main_domain.h"
#include "mtproto/mtp_instance.h"
#include "mtproto/mtproto_auth_key.h"
#include "storage/details/storage_file_utilities.h"

#include <algorithm>
#include <optional>
#include <vector>

#include <QtCore/QBuffer>
#include <QtCore/QDataStream>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>

namespace Novagram {
namespace {

using Kind = PasscodeManager::Kind;

constexpr auto kFormatVersion = qint32(1);
constexpr auto kHashSize = int(MTP::AuthKey::kSize);
constexpr auto kDummySaltSize = 32;
constexpr auto kEraseChunkSize = 64 * 1024;
constexpr auto kSecureEraseLimit = 4 * 1024 * 1024;

struct Record {
	QByteArray salt;
	QByteArray hash;

	[[nodiscard]] bool empty() const {
		return hash.isEmpty();
	}
};

struct Records {
	Record panic;
	Record mega;
};

[[nodiscard]] QString BasePath() {
	return cWorkingDir() + u"tdata/"_q;
}

[[nodiscard]] QString LockPath() {
	return BasePath() + u"passlock_"_q + cDataFile();
}

[[nodiscard]] QString StorageKeyName() {
	return u"key_"_q + cDataFile();
}

[[nodiscard]] bool Equals(const QByteArray &a, const QByteArray &b) {
	if (a.size() != b.size()) {
		return false;
	}
	auto difference = uchar(0);
	for (auto i = 0; i != a.size(); ++i) {
		difference |= uchar(a[i] ^ b[i]);
	}
	return !difference;
}

// A derivation that is thrown away right after, so that the cost of a miss
// matches the cost of a hit.
struct Ephemeral {
	QByteArray data;

	~Ephemeral() {
		OPENSSL_cleanse(data.data(), std::size_t(data.size()));
	}
};

[[nodiscard]] Ephemeral Derive(
		const QString &code,
		const QByteArray &salt) {
	const auto key = Storage::details::CreateLocalKey(code.toUtf8(), salt);
	return { .data = QByteArray(
		reinterpret_cast<const char*>(key->data().data()),
		int(key->data().size())) };
}

// Always derives, even for a code that is not set: an unset code must not be
// distinguishable from a set one by how quickly it is rejected.
[[nodiscard]] bool Matches(const Record &record, const QString &code) {
	const auto salt = record.empty()
		? QByteArray(kDummySaltSize, char(0))
		: record.salt;
	const auto derived = Derive(code, salt);
	return !record.empty() && Equals(derived.data, record.hash);
}

[[nodiscard]] Record MakeRecord(const QString &code) {
	auto salt = QByteArray(LocalEncryptSaltSize, Qt::Uninitialized);
	base::RandomFill(salt.data(), salt.size());
	const auto derived = Derive(code, salt);
	return { .salt = salt, .hash = derived.data };
}

[[nodiscard]] Record &ForKind(Records &records, Kind kind) {
	return (kind == Kind::MegaPanic) ? records.mega : records.panic;
}

[[nodiscard]] const Record &ForKind(
		const Records &records,
		Kind kind) {
	return (kind == Kind::MegaPanic) ? records.mega : records.panic;
}

[[nodiscard]] bool RecordIsValid(const Record &record) {
	return record.salt.size() == LocalEncryptSaltSize
		&& (record.hash.isEmpty() || record.hash.size() == kHashSize);
}

[[nodiscard]] std::optional<Records> ReadRecords() {
	auto data = [&] {
		auto file = QFile(LockPath());
		if (!file.open(QIODevice::ReadOnly)) {
			return QByteArray();
		}
		return file.readAll();
	}();
	if (data.isEmpty()) {
		return std::nullopt;
	}

	auto buffer = QBuffer(&data);
	buffer.open(QIODevice::ReadOnly);
	auto stream = QDataStream(&buffer);
	stream.setVersion(QDataStream::Qt_5_1);

	auto version = qint32();
	stream >> version;
	if (version != kFormatVersion) {
		return std::nullopt;
	}

	auto result = Records();
	stream >> result.panic.salt >> result.panic.hash;
	stream >> result.mega.salt >> result.mega.hash;
	if (stream.status() != QDataStream::Ok
		|| !RecordIsValid(result.panic)
		|| !RecordIsValid(result.mega)) {
		return std::nullopt;
	}
	return result;
}

void WriteRecords(const Records &records) {
	auto data = QByteArray();
	{
		auto buffer = QBuffer(&data);
		buffer.open(QIODevice::WriteOnly);
		auto stream = QDataStream(&buffer);
		stream.setVersion(QDataStream::Qt_5_1);
		stream << kFormatVersion
			<< records.panic.salt
			<< records.panic.hash
			<< records.mega.salt
			<< records.mega.hash;
	}
	if (!QDir().mkpath(BasePath())) {
		return;
	}
	auto file = QFile(LockPath());
	if (file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
		file.write(data);
	}
}

void EraseFile(const QString &path) {
	auto file = QFile(path);
	if (file.open(QIODevice::ReadWrite)) {
		// Keys, maps and databases live in small files, so they get a zeroing
		// pass before removal. Overwriting the media cache on top of that would
		// buy nothing and freeze the lock screen for minutes.
		const auto size = file.size();
		if (size && size <= kSecureEraseLimit) {
			auto zeros = QByteArray(kEraseChunkSize, char(0));
			auto left = size;
			file.seek(0);
			while (left > 0) {
				const auto part = int(std::min<qint64>(left, zeros.size()));
				file.write(zeros.data(), part);
				left -= part;
			}
			file.flush();
		}
		file.close();
	}
	QFile::remove(path);
}

void ErasePath(const QString &path) {
	const auto info = QFileInfo(path);
	if (!info.exists()) {
		return;
	} else if (info.isDir()) {
		const auto entries = QDir(path).entryList(
			QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden
			| QDir::System);
		for (const auto &entry : entries) {
			ErasePath(QDir(path).filePath(entry));
		}
		QDir().rmdir(path);
	} else {
		EraseFile(path);
	}
}

// Everything in tdata but the storage key file and the duress hashes: account
// maps, chats, media and the E2EE keys that live inside the account data.
void WipeStoragePayload() {
	const auto path = BasePath();
	const auto dir = QDir(path);
	if (!dir.exists()) {
		return;
	}
	const auto keep = base::flat_set<QString>{
		StorageKeyName(),
		QFileInfo(LockPath()).fileName(),
	};
	const auto entries = dir.entryList(
		QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System);
	for (const auto &entry : entries) {
		if (!keep.contains(entry)) {
			ErasePath(dir.filePath(entry));
		}
	}
}

// Best-effort server logout for the case the duress code was typed while the
// storage was already unlocked (auto-lock). Cold start has no key to talk to
// the server with, and the wipe below must not wait for the network either way.
//
// Main::Account::logOut() is deliberately not used here: it tears the account
// down asynchronously, and the last teardown drops the passcode and unlocks
// the app, which is exactly what the duress code must not do. Sending
// auth.logOut straight through the instance invalidates the server session
// without touching any local state, and we wipe the storage ourselves.
void LogoutSessionsOnServer() {
	const auto &domain = Core::App().domain();
	if (!domain.started()) {
		return;
	}
	// A snapshot: the snapshot must stay valid while the request is in flight.
	const auto accounts = [&] {
		auto result = std::vector<not_null<Main::Account*>>();
		result.reserve(domain.accounts().size());
		for (const auto &[index, account] : domain.accounts()) {
			result.push_back(not_null(account.get()));
		}
		return result;
	}();
	for (const auto &account : accounts) {
		if (account->sessionExists()) {
			account->mtp().logout([] {});
		}
	}
}

[[nodiscard]] std::vector<Fn<void()>> &EncryptionKeysWipes() {
	static auto wipes = std::vector<Fn<void()>>();
	return wipes;
}

void WipeEncryptionKeys() {
	for (const auto &wipe : EncryptionKeysWipes()) {
		wipe();
	}
}

} // namespace

PasscodeManager::Kind PasscodeManager::Verify(const QString &code) {
	const auto records = ReadRecords().value_or(Records());
	// Both codes are always derived, so that a wrong code, a passcode and each
	// duress code all take the same time to reject.
	const auto panic = Matches(ForKind(records, Kind::Panic), code);
	const auto mega = Matches(ForKind(records, Kind::MegaPanic), code);
	return panic
		? Kind::Panic
		: mega
		? Kind::MegaPanic
		: Kind::None;
}

bool PasscodeManager::IsSet(Kind kind) {
	const auto records = ReadRecords();
	return records ? !ForKind(*records, kind).empty() : false;
}

bool PasscodeManager::CodesSet() {
	return IsSet(Kind::Panic) || IsSet(Kind::MegaPanic);
}

void PasscodeManager::SetCode(Kind kind, const QString &code) {
	auto records = ReadRecords().value_or(Records());
	ForKind(records, kind) = code.isEmpty() ? Record() : MakeRecord(code);
	WriteRecords(records);
}

void PasscodeManager::ClearAll() {
	WriteRecords(Records());
}

void PasscodeManager::Panic() {
	WipeEncryptionKeys();
	LogoutSessionsOnServer();
	WipeStoragePayload();
}

void PasscodeManager::MegaPanic() {
	Panic();
	ErasePath(BasePath());
}

void PasscodeManager::Trigger(Kind kind) {
	if (kind == Kind::MegaPanic) {
		MegaPanic();
	} else {
		Panic();
	}
}

void RegisterEncryptionKeysWipe(Fn<void()> wipe) {
	EncryptionKeysWipes().push_back(std::move(wipe));
}

} // namespace Novagram