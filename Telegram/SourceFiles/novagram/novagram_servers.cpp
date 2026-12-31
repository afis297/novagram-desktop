/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "novagram/novagram_servers.h"
#include "novagram/novagram_paths.h"

#include "core/application.h"
#include "crl/crl_on_main.h"
#include "lang/lang_keys.h"
#include "main/main_account.h"
#include "main/main_domain.h"
#include "mtproto/facade.h"
#include "mtproto/mtproto_config.h"
#include "mtproto/details/mtproto_rsa_public_key.h"
#include "mtproto/mtproto_dc_options.h"
#include "mtproto/facade.h"
#include "mtproto/mtp_instance.h"
#include "base/timer.h"
#include "storage/localstorage.h"
#include "storage/storage_account.h"
#include "base/qt/qt_common_adapters.h"
#include "ui/image/image.h"

#include <QtCore/QCryptographicHash>
#include <QtCore/QDir>
#include <QtCore/QElapsedTimer>
#include <QtGui/QImage>
#include <QtCore/QFile>
#include <QtCore/QSaveFile>
#include <QtCore/QFileInfo>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QUuid>
#include <QtNetwork/QTcpSocket>

namespace Novagram {
namespace {

const auto kServersFile = u"novagram_servers.json"_q;
const auto kServerLogosDir = u"novagram_server_logos"_q;
// Built-in servers are synthesized from compile-time constants by
// OfficialServer(), so unlike custom ones they have no entry in
// kServersFile to write a refreshed name/description/logo back into. This
// holds those cosmetic overrides for them, keyed by server id.
const auto kBuiltinIdentityFile = u"novagram_builtin_identity.json"_q;
constexpr auto kCheckTimeoutMs = 3000;
constexpr auto kConnectTimeoutMs = 30000;
const auto kOfficialDefaultHost = u"152.89.254.50"_q;
constexpr auto kOfficialDefaultPort = 2398;

// Default RSA public key for the built-in self-hosted Novagram server.
const auto kOfficialRsaPublicKey = u"\
-----BEGIN RSA PUBLIC KEY-----\n\
MIIBCgKCAQEAxUi0fsjiop7kTI+c+ATHwIs+XPcircj9WL/tNASH45/phiIvxhPU\n\
z4T6OgUfDVpQEC8SWCuq77aZAhnpZ0rfQ+h6vEv7X970wIAPT/hbyzekyWEFmH5Q\n\
RxSPrOMKF/V0wuTOVJcoHZW5r5cK7xsVe/otdYdOgt67kITS7pqoO1BlstRuOEHL\n\
jhaJ/40dXocrWpDQlJP2TZFwk5JF1Pbx/2mLr/asQapc/qbQP82b+iDLW8QIBT0f\n\
+xi4Js4k7Qo9kZSuUHUCDzmJt6Z0USBxxp/tSZRVjWRaT9ORDrdyfb/mKFSt9BtC\n\
B5VRJ1e0q7P/9/w21T0p9uV3eNXhnPnLFQIDAQAB\n\
-----END RSA PUBLIC KEY-----"_q;

[[nodiscard]] QString ServersFilePath() {
	return DataFilePath(kServersFile);
}

// Read on every account switch, so kept in memory; invalidated on write.
std::optional<QJsonArray> CustomServersJson;
std::optional<QJsonObject> BuiltinIdentityJson;

[[nodiscard]] QJsonArray ReadCustomServersJson() {
	if (CustomServersJson) {
		return *CustomServersJson;
	}
	const auto path = ServersFilePath();
	QFile file(path);
	if (!file.open(QIODevice::ReadOnly)) {
		CustomServersJson = QJsonArray();
		return {};
	}
	const auto document = QJsonDocument::fromJson(file.readAll());
	CustomServersJson = document.isArray() ? document.array() : QJsonArray();
	return *CustomServersJson;
}

// Single choke point every AddCustomServer/UpdateCustomServer/
// RemoveCustomServer writes through, so firing the change notification here
// (rather than separately in each of those three) can never drift out of
// sync with a future fourth mutator.
[[nodiscard]] rpl::event_stream<> &CustomServersChangedStream() {
	static auto stream = rpl::event_stream<>();
	return stream;
}

void WriteCustomServersJson(const QJsonArray &array) {
	const auto path = ServersFilePath();
	QDir().mkpath(QFileInfo(path).absolutePath());
	CustomServersJson = std::nullopt;
	auto file = QSaveFile(path);
	if (!file.open(QIODevice::WriteOnly)) {
		return;
	}
	file.write(QJsonDocument(array).toJson(QJsonDocument::Compact));
	if (file.commit()) {
		CustomServersChangedStream().fire({});
	}
}

// Cosmetic-only identity a built-in server reported over /novagram/server-info.
// Empty fields mean "nothing stored", which falls back to the compiled-in
// defaults rather than blanking them.
struct BuiltinIdentity {
	QString name;
	QString description;
	QString logoPath;
};

[[nodiscard]] QString BuiltinIdentityFilePath() {
	return DataFilePath(kBuiltinIdentityFile);
}

[[nodiscard]] QJsonObject ReadBuiltinIdentityJson() {
	if (BuiltinIdentityJson) {
		return *BuiltinIdentityJson;
	}
	QFile file(BuiltinIdentityFilePath());
	if (!file.open(QIODevice::ReadOnly)) {
		BuiltinIdentityJson = QJsonObject();
		return {};
	}
	const auto document = QJsonDocument::fromJson(file.readAll());
	BuiltinIdentityJson = document.isObject()
		? document.object()
		: QJsonObject();
	return *BuiltinIdentityJson;
}

[[nodiscard]] BuiltinIdentity ReadBuiltinIdentity(const QString &serverId) {
	const auto object = ReadBuiltinIdentityJson().value(serverId).toObject();
	auto result = BuiltinIdentity();
	result.name = object.value(u"name"_q).toString();
	result.description = object.value(u"description"_q).toString();
	result.logoPath = object.value(u"logoPath"_q).toString();
	return result;
}

void WriteBuiltinIdentity(
		const QString &serverId,
		const BuiltinIdentity &value) {
	auto root = ReadBuiltinIdentityJson();
	auto object = QJsonObject();
	if (!value.name.isEmpty()) {
		object.insert(u"name"_q, value.name);
	}
	if (!value.description.isEmpty()) {
		object.insert(u"description"_q, value.description);
	}
	if (!value.logoPath.isEmpty()) {
		object.insert(u"logoPath"_q, value.logoPath);
	}
	root.insert(serverId, object);

	const auto path = BuiltinIdentityFilePath();
	QDir().mkpath(QFileInfo(path).absolutePath());
	BuiltinIdentityJson = std::nullopt;
	auto file = QSaveFile(path);
	if (!file.open(QIODevice::WriteOnly)) {
		return;
	}
	file.write(QJsonDocument(root).toJson(QJsonDocument::Compact));
	file.commit();
}

[[nodiscard]] std::optional<Storage::NovagramServerSelection>
ReadSavedServerSelection(not_null<Main::Account*> account) {
	return account->local().readNovagramServer();
}

[[nodiscard]] bool SelectionEqualsServer(
		const Storage::NovagramServerSelection &selection,
		const Server &server) {
	return (selection.id == server.id)
		&& (selection.host == server.host)
		&& (selection.port == server.port);
}

[[nodiscard]] Server ServerFromJson(const QJsonObject &object) {
	auto result = Server();
	result.id = object.value(u"id"_q).toString();
	result.name = object.value(u"name"_q).toString();
	result.host = object.value(u"host"_q).toString();
	result.port = object.value(u"port"_q).toInt();
	result.description = object.value(u"description"_q).toString();
	result.rsaPublicKey = object.value(u"rsaPublicKey"_q).toString();
	result.logoPath = object.value(u"logoPath"_q).toString();
	result.isOfficial = false;
	result.multiDc = object.value(u"multiDc"_q).toBool(false);
	result.mainDcId = object.value(u"mainDcId"_q).toInt(0);
	return result;
}

[[nodiscard]] QJsonObject ServerToJson(const Server &server) {
	auto object = QJsonObject();
	object.insert(u"id"_q, server.id);
	object.insert(u"name"_q, server.name);
	object.insert(u"host"_q, server.host);
	object.insert(u"port"_q, server.port);
	object.insert(u"description"_q, server.description);
	if (!server.logoPath.isEmpty()) {
		object.insert(u"logoPath"_q, server.logoPath);
	}
	if (!server.rsaPublicKey.isEmpty()) {
		object.insert(u"rsaPublicKey"_q, server.rsaPublicKey);
	}
	if (server.multiDc) {
		object.insert(u"multiDc"_q, true);
	}
	if (server.mainDcId > 0) {
		object.insert(u"mainDcId"_q, server.mainDcId);
	}
	return object;
}

[[nodiscard]] MTP::DcId MainDcIdForServer(const Server &server) {
	if (server.mainDcId > 0) {
		return MTP::DcId(server.mainDcId);
	}
	// Auto: multi-DC servers (Telegram) default to DC 2, single-server backends
	// default to DC 1.
	return MTP::DcId(server.multiDc ? 2 : 1);
}

// For single-server backends every dc_id (files, migrations) must resolve to the
// one physical address, so we publish the same host:port for DC 1..kSingleServerDcs.
constexpr auto kSingleServerDcs = 5;

[[nodiscard]] bool EndpointMatchesServer(
		not_null<const MTP::Instance*> mtp,
		const Server &server) {
	const auto &options = mtp->dcOptions();
	const auto variants = options.lookup(
		MainDcIdForServer(server),
		MTP::DcType::Regular,
		false);
	for (auto address = 0; address != MTP::DcOptions::Variants::AddressTypeCount; ++address) {
		for (auto protocol = 0; protocol != MTP::DcOptions::Variants::ProtocolCount; ++protocol) {
			for (const auto &endpoint : variants.data[address][protocol]) {
				if (endpoint.ip == server.host.toStdString()
					&& endpoint.port == server.port) {
					return true;
				}
			}
		}
	}
	return false;
}

[[nodiscard]] QString CustomServerLogosDirectory() {
	return cWorkingDir() + u"tdata/"_q + kServerLogosDir;
}

[[nodiscard]] bool IsCustomServerLogoPath(const QString &logoPath) {
	if (!logoPath.startsWith(kServerLogosDir + u'/')
		|| logoPath.contains(u"..")) {
		return false;
	}
	const auto rel = logoPath.mid(kServerLogosDir.size() + 1);
	return !rel.isEmpty() && !rel.contains(u'/') && !rel.contains(u'\\');
}

// True only for files SaveFetchedServerLogo() wrote, which it names
// "<serverId>_<digest>.png". Distinguishes a logo this client pulled off the
// server from one the user picked from disk (saved as "<serverId>.png") or
// from bundled ":/gui/art" resources -- so dropping the icon on the server
// can clear the former without ever discarding the latter two.
[[nodiscard]] bool IsFetchedServerLogo(
		const QString &serverId,
		const QString &logoPath) {
	return IsCustomServerLogoPath(logoPath)
		&& logoPath.startsWith(
			kServerLogosDir + u"/"_q + serverId + u"_"_q);
}

// Centre-crops to a square, scales to 256x256 and writes PNG under
// kServerLogosDir. baseName carries no extension. Returns the tdata-relative
// path to store in Server::logoPath.
[[nodiscard]] std::optional<QString> SaveServerLogoImage(
		QImage image,
		const QString &baseName) {
	if (image.isNull()) {
		return std::nullopt;
	}
	const auto side = std::min(image.width(), image.height());
	if (side <= 0) {
		return std::nullopt;
	}
	image = image.copy(
		(image.width() - side) / 2,
		(image.height() - side) / 2,
		side,
		side);
	image = image.scaled(
		256,
		256,
		Qt::IgnoreAspectRatio,
		Qt::SmoothTransformation);
	const auto dir = CustomServerLogosDirectory();
	QDir().mkpath(dir);
	const auto relative = kServerLogosDir + u"/"_q + baseName + u".png"_q;
	const auto fullPath = cWorkingDir() + u"tdata/"_q + relative;
	if (!image.save(fullPath, "PNG")) {
		return std::nullopt;
	}
	return relative;
}

[[nodiscard]] std::optional<QString> SaveCustomServerLogo(
		const QString &serverId,
		const QString &sourcePath) {
	return SaveServerLogoImage(
		Images::Read({ .path = sourcePath, .forceOpaque = true }).image,
		serverId);
}

// Icon bytes straight off /novagram/server-icon. The file name carries a
// digest of the bytes so a changed icon lands on a NEW path: the previous
// one may still be held by an image cache keyed on the path, which is
// exactly how a stale logo survives a refresh. The caller deletes the
// superseded file once the new path is stored.
[[nodiscard]] std::optional<QString> SaveFetchedServerLogo(
		const QString &serverId,
		const QByteArray &data) {
	if (data.isEmpty()) {
		return std::nullopt;
	}
	const auto digest = QString::fromLatin1(
		QCryptographicHash::hash(data, QCryptographicHash::Md5)
			.toHex()
			.left(8));
	return SaveServerLogoImage(
		Images::Read({ .content = data, .forceOpaque = true }).image,
		serverId + u"_"_q + digest);
}

void RemoveCustomServerLogoFile(const QString &logoPath) {
	if (!IsCustomServerLogoPath(logoPath)) {
		return;
	}
	QFile::remove(cWorkingDir() + u"tdata/"_q + logoPath);
}

[[nodiscard]] std::vector<Server> ReadCustomServers() {
	auto result = std::vector<Server>();
	for (const auto &value : ReadCustomServersJson()) {
		if (!value.isObject()) {
			continue;
		}
		const auto server = ServerFromJson(value.toObject());
		if (server.valid()) {
			result.push_back(server);
		}
	}
	return result;
}

void ApplyServerToDcOptions(
		not_null<MTP::DcOptions*> dcOptions,
		const Server &server) {
	dcOptions->setOptionsLocked(false);

	if (server.multiDc) {
		// Multi-DC server: leave options unlocked so help.getConfig / the special
		// loader can discover the real alternate data-center addresses.
		if (server.isTelegram) {
			// Official Telegram: the built-in table already holds all 5 DCs.
			dcOptions->constructFromBuiltIn();
		} else {
			// Custom Telegram-compatible server: start from its main DC address;
			// help.getConfig will fill in the rest of its data centers.
			const auto dcId = MainDcIdForServer(server);
			dcOptions->setFromList(MTP_vector<MTPDcOption>(1, MTP_dcOption(
				MTP_flags(MTPDdcOption::Flag::f_static),
				MTP_int(dcId),
				MTP_string(server.host),
				MTP_int(server.port),
				MTPbytes())));
		}
		if (!server.rsaPublicKey.isEmpty()) {
			dcOptions->setPublicKeysFromPem(server.rsaPublicKey);
		} else {
			dcOptions->setBuiltInPublicKeys(true);
		}
		return;
	}

	// Single-server backend: publish the same host:port for DC 1..kSingleServerDcs
	// so any file/migration that references dc_id 2..5 still resolves to the one
	// physical server, then lock the options so nothing overwrites them.
	const auto flags = MTPDdcOption::Flag::f_static
		| MTPDdcOption::Flag::f_tcpo_only;
	auto list = QVector<MTPDcOption>();
	list.reserve(kSingleServerDcs);
	for (auto dcId = 1; dcId <= kSingleServerDcs; ++dcId) {
		list.push_back(MTP_dcOption(
			MTP_flags(flags),
			MTP_int(dcId),
			MTP_string(server.host),
			MTP_int(server.port),
			MTPbytes()));
	}
	if (!server.rsaPublicKey.isEmpty()) {
		dcOptions->setPublicKeysFromPem(server.rsaPublicKey);
	} else {
		// Single-server backends are NOT Telegram, so never fall back to the
		// built-in Telegram RSA keys (the server's fingerprint would never match).
		// Use the shared self-hosted default key instead.
		dcOptions->setPublicKeysFromPem(kOfficialRsaPublicKey);
	}
	dcOptions->setFromList(MTP_vector<MTPDcOption>(std::move(list)));
	dcOptions->setOptionsLocked(true);
}

// Stores the cosmetic fields a server just reported about itself. An empty
// name/description/logoPath means the operator has not set that field, so
// the existing value is kept rather than blanked.
//
// Returns without writing when nothing actually differs. That is load
// bearing, not an optimisation: writing fires CustomServersChangedStream,
// the visible server list rebuilds on it, and a rebuild is what triggers
// the next refresh -- so an unconditional write would spin forever.
void ApplyFetchedIdentity(
		const Server &server,
		const QString &name,
		const QString &description,
		const QString &logoPath,
		bool hasIcon) {
	auto supersededLogo = QString();

	// hasIcon == false is an explicit "this server has no icon", unlike an
	// empty name/description which only means the operator left the field
	// blank. So it has to actively clear a logo previously pulled from this
	// same server -- otherwise removing the icon there leaves the old one on
	// screen forever. Only ever clears a fetched file: a logo the user chose
	// from disk is theirs and survives.
	const auto clearFetchedLogo = [&](const QString &current) {
		return !hasIcon && IsFetchedServerLogo(server.id, current);
	};

	if (server.isOfficial) {
		const auto current = ReadBuiltinIdentity(server.id);
		auto next = current;
		if (!name.isEmpty()) {
			next.name = name;
		}
		if (!description.isEmpty()) {
			next.description = description;
		}
		if (!logoPath.isEmpty()) {
			next.logoPath = logoPath;
		} else if (clearFetchedLogo(current.logoPath)) {
			// Emptied here means the key is dropped on write, so
			// OfficialServer() falls back to its bundled DefaultLogoPath().
			next.logoPath = QString();
		}
		if (next.name == current.name
			&& next.description == current.description
			&& next.logoPath == current.logoPath) {
			return;
		}
		// Only when the stored path actually moved: a round that changed just
		// the name, while an icon fetch happened to fail, must not delete the
		// logo file the entry still points at.
		if (next.logoPath != current.logoPath) {
			supersededLogo = current.logoPath;
		}
		WriteBuiltinIdentity(server.id, next);
		CustomServersChangedStream().fire({});
	} else {
		auto array = ReadCustomServersJson();
		auto changed = false;
		for (auto i = 0; i != array.size(); ++i) {
			auto object = array.at(i).toObject();
			if (object.value(u"id"_q).toString() != server.id) {
				continue;
			}
			if (!name.isEmpty()
				&& object.value(u"name"_q).toString() != name) {
				object.insert(u"name"_q, name);
				changed = true;
			}
			if (!description.isEmpty()
				&& object.value(u"description"_q).toString() != description) {
				object.insert(u"description"_q, description);
				changed = true;
			}
			const auto stored = object.value(u"logoPath"_q).toString();
			if (!logoPath.isEmpty()) {
				if (stored != logoPath) {
					supersededLogo = stored;
					object.insert(u"logoPath"_q, logoPath);
					changed = true;
				}
			} else if (clearFetchedLogo(stored)) {
				// Dropping the key rather than storing "" keeps this
				// identical to a server that never had a logo, so the row
				// falls back to the coloured letter avatar.
				supersededLogo = stored;
				object.remove(u"logoPath"_q);
				changed = true;
			}
			if (changed) {
				array.replace(i, object);
			}
			break;
		}
		if (!changed) {
			return;
		}
		// Fires the change notification itself.
		WriteCustomServersJson(array);
	}

	// Set only where the stored path actually changed above, so this can
	// never delete a file an entry still points at. RemoveCustomServerLogoFile
	// additionally refuses anything outside our own logos directory, so a
	// user-picked path elsewhere on disk is left alone either way.
	if (!supersededLogo.isEmpty()) {
		RemoveCustomServerLogoFile(supersededLogo);
	}
}

} // namespace

[[nodiscard]] Server ServerFromStoredSelection(
		const Storage::NovagramServerSelection &selection) {
	if (const auto known = FindServer(selection.id)) {
		return *known;
	}
	// Fallback for built-in ids that aren't in the live list for some reason:
	// start from the full known profile (kind, keys, dc) and override address.
	auto result = Server();
	if (selection.id == QString::fromLatin1(kTelegramServerId)) {
		result = TelegramServer();
	} else if (selection.id == QString::fromLatin1(kOfficialServerId)) {
		result = OfficialServer();
	} else {
		// Unknown custom server: a single-server backend on dc 1 by default.
		result.name = selection.host;
		result.isOfficial = false;
	}
	result.id = selection.id;
	result.host = selection.host;
	result.port = selection.port;
	return result;
}

QString DefaultLogoPath() {
	return u":/gui/art/logo_owpengram.png"_q;
}

QString TelegramLogoPath() {
	return u":/gui/art/telegram_logo_256.png"_q;
}

Server TelegramServer() {
	auto result = Server();
	result.id = QString::fromLatin1(kTelegramServerId);
	result.name = tr::lng_novagram_server_telegram_name(tr::now);
	result.description = tr::lng_novagram_server_telegram_description(tr::now);
	result.host = u"149.154.167.51"_q;
	result.port = 443;
	result.logoPath = TelegramLogoPath();
	result.isOfficial = true;
	result.isTelegram = true;
	result.multiDc = true;
	result.mainDcId = 2;
	return result;
}

Server OfficialServer() {
	auto result = Server();
	result.id = QString::fromLatin1(kOfficialServerId);
	result.name = tr::lng_novagram_server_official_name(tr::now);
	result.description = tr::lng_novagram_server_official_description(tr::now);
	result.logoPath = DefaultLogoPath();
	// Whatever the operator has since set on the server itself wins over the
	// shipped defaults -- see RefreshServersInfo(). Only these three fields:
	// host/port/key below stay compiled-in on purpose.
	const auto identity = ReadBuiltinIdentity(result.id);
	if (!identity.name.isEmpty()) {
		result.name = identity.name;
	}
	if (!identity.description.isEmpty()) {
		result.description = identity.description;
	}
	if (!identity.logoPath.isEmpty()) {
		result.logoPath = identity.logoPath;
	}
	result.isOfficial = true;
	result.host = kOfficialDefaultHost;
	result.port = kOfficialDefaultPort;
	result.rsaPublicKey = kOfficialRsaPublicKey;
	result.multiDc = false;
	result.mainDcId = 1;
	return result;
}

QString FormatEndpoint(const Server &server) {
	return u"IP: %1\nPort: %2"_q.arg(
		server.host,
		server.port > 0 ? QString::number(server.port) : u"—"_q);
}

std::vector<Server> ListServers() {
	auto result = std::vector<Server>();
	result.push_back(TelegramServer());
	result.push_back(OfficialServer());
	for (const auto &custom : ReadCustomServers()) {
		result.push_back(custom);
	}
	return result;
}

std::optional<Server> FindServer(const QString &id) {
	for (const auto &server : ListServers()) {
		if (server.id == id) {
			return server;
		}
	}
	return std::nullopt;
}

std::optional<Server> AddCustomServer(
		const QString &name,
		const QString &host,
		int port,
		const QString &description,
		const QString &rsaPublicKey,
		const QString &logoSourcePath,
		bool multiDc,
		int mainDcId) {
	if (name.trimmed().isEmpty()
		|| host.trimmed().isEmpty()
		|| port <= 0
		|| port > 65535) {
		return std::nullopt;
	}
	auto server = Server();
	server.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
	server.name = name.trimmed();
	server.host = host.trimmed();
	server.port = port;
	server.description = description.trimmed();
	server.rsaPublicKey = rsaPublicKey.trimmed();
	server.isOfficial = false;
	server.multiDc = multiDc;
	server.mainDcId = (mainDcId > 0) ? mainDcId : 0;
	if (!logoSourcePath.isEmpty()) {
		if (const auto saved = SaveCustomServerLogo(server.id, logoSourcePath)) {
			server.logoPath = *saved;
		}
	}

	auto array = ReadCustomServersJson();
	array.push_back(ServerToJson(server));
	WriteCustomServersJson(array);
	return server;
}

std::optional<Server> UpdateCustomServer(
		const QString &id,
		const QString &name,
		const QString &host,
		int port,
		const QString &description,
		const QString &rsaPublicKey,
		const QString &logoSourcePath,
		bool multiDc,
		int mainDcId) {
	if (id.isEmpty()
		|| name.trimmed().isEmpty()
		|| host.trimmed().isEmpty()
		|| port <= 0
		|| port > 65535) {
		return std::nullopt;
	}
	auto array = ReadCustomServersJson();
	auto index = -1;
	for (auto i = 0; i != array.size(); ++i) {
		if (array.at(i).isObject()
			&& array.at(i).toObject().value(u"id"_q).toString() == id) {
			index = i;
			break;
		}
	}
	if (index < 0) {
		return std::nullopt;
	}

	auto server = Server();
	server.id = id;
	server.name = name.trimmed();
	server.host = host.trimmed();
	server.port = port;
	server.description = description.trimmed();
	server.rsaPublicKey = rsaPublicKey.trimmed();
	server.isOfficial = false;
	server.multiDc = multiDc;
	server.mainDcId = (mainDcId > 0) ? mainDcId : 0;
	const auto oldObj = array.at(index).toObject();
	const auto oldHost = oldObj.value(u"host"_q).toString();
	const auto oldPort = oldObj.value(u"port"_q).toInt();
	const auto oldLogoPath = oldObj.value(u"logoPath"_q).toString();
	const auto addressChanged = (oldHost != server.host || oldPort != server.port);
	server.logoPath = addressChanged ? QString() : oldLogoPath;
	if (!logoSourcePath.isEmpty()) {
		if (const auto saved = SaveCustomServerLogo(server.id, logoSourcePath)) {
			server.logoPath = *saved;
			if (oldLogoPath != server.logoPath
				&& IsFetchedServerLogo(server.id, oldLogoPath)) {
				RemoveCustomServerLogoFile(oldLogoPath);
			}
		}
	} else if (addressChanged && IsFetchedServerLogo(server.id, oldLogoPath)) {
		RemoveCustomServerLogoFile(oldLogoPath);
	}

	array[index] = ServerToJson(server);
	WriteCustomServersJson(array);
	return server;
}

bool IsRemovableServer(const Server &server) {
	return !server.isOfficial
		&& server.id != QString::fromLatin1(kTelegramServerId)
		&& server.id != QString::fromLatin1(kOfficialServerId);
}

bool RemoveCustomServer(const QString &id) {
	if (id == QString::fromLatin1(kOfficialServerId)
		|| id == QString::fromLatin1(kTelegramServerId)) {
		return false;
	}
	auto array = ReadCustomServersJson();
	auto changed = false;
	for (auto i = 0; i != array.size(); ++i) {
		if (!array.at(i).isObject()) {
			continue;
		}
		if (array.at(i).toObject().value(u"id"_q).toString() == id) {
			const auto logo = array.at(i).toObject().value(u"logoPath"_q).toString();
			RemoveCustomServerLogoFile(logo);
			array.removeAt(i);
			changed = true;
			break;
		}
	}
	if (changed) {
		WriteCustomServersJson(array);
	}
	return changed;
}

rpl::producer<> CustomServersChanges() {
	return CustomServersChangedStream().events();
}

void RestoreServerToConfig(
		not_null<Main::Account*> account,
		not_null<MTP::Config*> config) {
	const auto selection = ReadSavedServerSelection(account);
	if (!selection) {
		// No saved server means server selection hasn't happened yet.
		// If the config somehow has locked options (inherited from an novagram
		// fallback config), unlock it so the new account doesn't silently talk
		// to novagram before the user picks a server.
		if (config->dcOptions().optionsLocked()) {
			config->dcOptions().setOptionsLocked(false);
		}
		return;
	}
	const auto server = ServerFromStoredSelection(*selection);
	if (!server.valid()) {
		return;
	}
	if (server.isTelegram) {
		// A locked config means the account was previously on a single-server
		// backend (novagram/custom), which force-maps every dc_id
		// 1..5 onto that one non-Telegram host (see the single-server branch
		// of ApplyServerToDcOptions below). In that case DC1/3/4/5 are
		// poisoned with the wrong address and must be fully reset, not
		// preserved — otherwise the client silently keeps talking to the old
		// server on those DCs while believing it's connected to Telegram
		// (this was the actual cause of "new account can't connect" after a
		// prior novagram login: AuthKey/RSA and empty dc_options errors).
		//
		// When the config was NOT locked (a genuine prior Telegram session),
		// keep the existing optimization: restore RSA keys and unlock, but
		// don't overwrite the full saved DC option list (DC1-DC5 from the
		// previous session). Using setFromList (overwrite) would replace them
		// with only DC2, causing download failures for media on DC3/DC4/DC5
		// until help.getConfig responds (~1-3 seconds). Instead use
		// addFromList so DC2 is present but no saved DCs are discarded.
		const auto wasLocked = config->dcOptions().optionsLocked();
		config->dcOptions().setBuiltInPublicKeys(true);
		config->dcOptions().setOptionsLocked(false);
		if (wasLocked) {
			config->dcOptions().constructFromBuiltIn();
		} else {
			config->dcOptions().addFromList(MTP_vector<MTPDcOption>(1, MTP_dcOption(
				MTP_flags(MTPDdcOption::Flag::f_static),
				MTP_int(MTP::DcId(2)),
				MTP_string(server.host),
				MTP_int(server.port),
				MTPbytes())));
		}
	} else {
		ApplyServerToDcOptions(&config->dcOptions(), server);
	}
}

void RestoreServerToAccount(not_null<Main::Account*> account) {
	const auto selection = ReadSavedServerSelection(account);
	if (!selection) {
		// No saved server: ensure the live MTP instance isn't locked either.
		auto &mtp = account->mtp();
		if (mtp.dcOptions().optionsLocked()) {
			mtp.dcOptions().setOptionsLocked(false);
		}
		return;
	}
	const auto server = ServerFromStoredSelection(*selection);
	if (!server.valid()) {
		return;
	}
	auto &mtp = account->mtp();
	if (server.isTelegram) {
		// Same reasoning as RestoreServerToConfig above: a locked instance is
		// coming from a single-server backend, so DC1/3/4/5 may be poisoned
		// even if DC2 happens to already match (e.g. RestoreServerToConfig
		// just added it) — never take the "already matches" shortcut in that
		// case, always force the full built-in-table reset.
		const auto wasLocked = mtp.dcOptions().optionsLocked();
		mtp.dcOptions().setOptionsLocked(false);
		if (!wasLocked && EndpointMatchesServer(&mtp, server)) {
			return;
		}
		const auto dcId = mtp.mainDcId();
		ApplyServerToDcOptions(&mtp.dcOptions(), server);
		mtp.reInitConnection(dcId);
		return;
	}
	const auto dcId = MainDcIdForServer(server);
	ApplyServerToDcOptions(&mtp.dcOptions(), server);
	mtp.setMainDcId(dcId);
	mtp.reInitConnection(dcId);
}

Server CurrentServerForAccount(not_null<Main::Account*> account) {
	if (const auto selection = ReadSavedServerSelection(account)) {
		const auto server = ServerFromStoredSelection(*selection);
		if (server.valid()) {
			return server;
		}
	}
	return OfficialServer();
}

std::vector<not_null<Main::Account*>> AccountsUsingServer(
		const QString &serverId) {
	auto result = std::vector<not_null<Main::Account*>>();
	if (serverId.isEmpty()) {
		return result;
	}
	for (const auto &account : Core::App().domain().orderedAccounts()) {
		if (CurrentServerForAccount(account).id == serverId) {
			result.push_back(account);
		}
	}
	return result;
}

QString ServerScopeKeyForAccount(not_null<Main::Account*> account) {
	const auto server = CurrentServerForAccount(account);
	if (server.isTelegram || server.host.isEmpty()) {
		return QString();
	}
	return server.host.toLower();
}

bool ShouldUseCloudLangPack() {
	return true;
}

QString ResolveServerLogoPath(const QString &logoPath) {
	if (logoPath.isEmpty()) {
		return QString();
	}
	if (logoPath.startsWith(u":/"_q) || QFileInfo(logoPath).isAbsolute()) {
		return logoPath;
	}
	return cWorkingDir() + u"tdata/"_q + logoPath;
}

bool IsValidRsaPublicKeyPem(const QString &pem) {
	const auto trimmed = pem.trimmed();
	if (trimmed.isEmpty()) {
		return true;
	}
	const auto utf8 = trimmed.toUtf8();
	return MTP::details::RSAPublicKey(bytes::make_span(utf8)).valid();
}

void ApplyServerToAccount(
		not_null<Main::Account*> account,
		const Server &server) {
	Expects(server.valid());

	const auto previous = ReadSavedServerSelection(account);
	if (previous && SelectionEqualsServer(*previous, server)) {
		return;
	}
	account->local().writeNovagramServer(
		server.id,
		server.host,
		server.port);
	account->resetAuthorizationKeysForServerSwitch();
	if (account->local().peekLegacyLocalKey()) {
		account->local().writeMtpConfig();
	}
}

Fn<void()> WaitForServerConnection(
		not_null<Main::Account*> account,
		const Server &server,
		Fn<void(bool ok)> done) {
	const auto timer = std::make_shared<base::Timer>();
	const auto started = crl::now();
	const auto cancelled = std::make_shared<bool>(false);
	const auto rawAccount = account.get();
	const auto weakTimer = std::weak_ptr<base::Timer>(timer);
	timer->setCallback([weakTimer, cancelled, rawAccount, server, started, done = std::move(done)]() {
		const auto timer = weakTimer.lock();
		if (!timer || *cancelled || !Core::App().domain().started()) {
			return;
		}
		auto accountAlive = false;
		for (const auto &[idx, acc] : Core::App().domain().accounts()) {
			if (acc.get() == rawAccount) {
				accountAlive = true;
				break;
			}
		}
		if (!accountAlive) {
			return;
		}
		auto &mtp = rawAccount->mtp();
		const auto dcId = mtp.mainDcId();
		const auto connected = (mtp.dcstate(dcId) == MTP::ConnectedState)
			&& EndpointMatchesServer(&mtp, server);
		if (connected) {
			done(true);
			return;
		} else if (crl::now() - started > kConnectTimeoutMs) {
			done(false);
			return;
		}
		timer->callOnce(100);
	});
	timer->callOnce(100);
	return [=] {
		*cancelled = true;
		timer->cancel();
	};
}

void CheckServerOnline(
		const Server &server,
		Fn<void(bool online, int latencyMs)> done) {
	if (!server.valid()) {
		done(false, -1);
		return;
	}
	const auto host = server.host;
	const auto port = server.port;
	crl::async([=, done = std::move(done)]() mutable {
		QTcpSocket socket;
		const auto begin = crl::now();
		socket.connectToHost(host, port);
		const auto connected = socket.waitForConnected(kCheckTimeoutMs);
		const auto latency = int(crl::now() - begin);
		if (connected) {
			socket.disconnectFromHost();
			if (socket.state() != QAbstractSocket::UnconnectedState) {
				socket.waitForDisconnected(1000);
			}
		}
		crl::on_main([=, done = std::move(done)]() mutable {
			done(connected, connected ? latency : -1);
		});
	});
}

// RawHttpGetBody performs a blocking plain-HTTP GET and returns the response
// body on a 200 status, or std::nullopt on any failure (connect/write/read
// timeout, non-200, malformed response). Must run off the main thread (see
// callers, always inside crl::async) -- waitForConnected/waitForReadyRead
// block the calling thread. Shared by FetchServerInfo and FetchServerIcon
// so the same-port HTTP endpoints they hit only need one socket dance.
[[nodiscard]] std::optional<QByteArray> RawHttpGetBody(
		const QString &host,
		int port,
		const QByteArray &path) {
	if (port <= 0 || port > 65535) {
		return std::nullopt;
	}
	auto cleanHost = host.trimmed();
	cleanHost.remove(u'\r');
	cleanHost.remove(u'\n');
	if (cleanHost.isEmpty()) {
		return std::nullopt;
	}
	QTcpSocket socket;
	socket.connectToHost(cleanHost, port);
	if (!socket.waitForConnected(kCheckTimeoutMs)) {
		return std::nullopt;
	}
	const auto request = "GET " + path + " HTTP/1.1\r\n"
		"Host: " + cleanHost.toUtf8() + "\r\n"
		"Connection: close\r\n"
		"\r\n";
	socket.write(request);
	if (!socket.waitForBytesWritten(kCheckTimeoutMs)) {
		return std::nullopt;
	}

	constexpr auto kMaxHttpBodySize = 4 * 1024 * 1024; // 4 MB cap
	constexpr auto kMaxHttpReadMs = 10000;
	QElapsedTimer deadline;
	deadline.start();
	QByteArray raw;
	while (true) {
		const auto remaining = kMaxHttpReadMs - int(deadline.elapsed());
		if (remaining <= 0) {
			socket.abort();
			return std::nullopt;
		}
		if (!socket.waitForReadyRead(std::min(kCheckTimeoutMs, remaining))) {
			break;
		}
		raw += socket.readAll();
		if (raw.size() > kMaxHttpBodySize) {
			socket.abort();
			return std::nullopt;
		}
	}
	raw += socket.readAll();
	if (raw.size() > kMaxHttpBodySize) {
		socket.abort();
		return std::nullopt;
	}
	socket.disconnectFromHost();

	const auto headerEnd = raw.indexOf("\r\n\r\n");
	if (headerEnd < 0) {
		return std::nullopt;
	}
	const auto headers = raw.left(headerEnd);
	const auto statusLine = headers.left(headers.indexOf("\r\n"));
	if (!statusLine.contains(" 200 ")) {
		return std::nullopt;
	}
	auto body = raw.mid(headerEnd + 4);
	if (headers.toLower().contains("transfer-encoding: chunked")) {
		QByteArray decoded;
		int pos = 0;
		while (pos < body.size()) {
			const auto lineEnd = body.indexOf("\r\n", pos);
			if (lineEnd < 0) {
				break;
			}
			auto sizeHex = body.mid(pos, lineEnd - pos).trimmed();
			const auto semi = sizeHex.indexOf(';');
			if (semi >= 0) {
				sizeHex = sizeHex.left(semi);
			}
			bool ok = false;
			const auto chunkSize = sizeHex.toInt(&ok, 16);
			if (!ok || chunkSize < 0) {
				return std::nullopt;
			}
			pos = lineEnd + 2;
			if (chunkSize == 0) {
				break;
			}
			if (pos > body.size() || chunkSize > body.size() - pos) {
				return std::nullopt;
			}
			decoded.append(body.constData() + pos, chunkSize);
			pos += chunkSize + 2;
		}
		return decoded;
	}
	return body;
}

void FetchServerInfo(
		const QString &host,
		int port,
		Fn<void(std::optional<ServerInfoFetchResult> result)> done) {
	if (host.trimmed().isEmpty() || port <= 0 || port > 65535) {
		done(std::nullopt);
		return;
	}
	crl::async([=, done = std::move(done)]() mutable {
		const auto body = RawHttpGetBody(host, port, "/novagram/server-info");
		if (!body) {
			crl::on_main([=]() mutable { done(std::nullopt); });
			return;
		}
		const auto document = QJsonDocument::fromJson(*body);
		if (!document.isObject()) {
			crl::on_main([=]() mutable { done(std::nullopt); });
			return;
		}
		const auto object = document.object();
		const auto pem = object.value("rsa_public_key_pem").toString();
		if (!IsValidRsaPublicKeyPem(pem)) {
			crl::on_main([=]() mutable { done(std::nullopt); });
			return;
		}
		const auto result = ServerInfoFetchResult{
			.rsaPublicKeyPem = pem,
			.dcId = object.value("dc_id").toInt(),
			.name = object.value("name").toString(),
			.description = object.value("description").toString(),
			.hasIcon = object.value("has_icon").toBool(),
		};
		crl::on_main([=]() mutable { done(result); });
	});
}

void FetchServerIcon(
		const QString &host,
		int port,
		Fn<void(QByteArray data)> done) {
	if (host.trimmed().isEmpty() || port <= 0 || port > 65535) {
		done(QByteArray());
		return;
	}
	crl::async([=, done = std::move(done)]() mutable {
		const auto body = RawHttpGetBody(host, port, "/novagram/server-icon");
		crl::on_main([=]() mutable { done(body.value_or(QByteArray())); });
	});
}

void RefreshServersInfo() {
	// Both are plain statics rather than captured state because every
	// FetchServerInfo/FetchServerIcon callback lands back on the main
	// thread, so this needs no synchronisation -- and a round left
	// half-finished by an unreachable server must not wedge the flag, hence
	// the counter is decremented on every outcome including failure.
	static auto running = false;
	static auto remaining = 0;
	if (running) {
		return;
	}

	auto targets = std::vector<Server>();
	for (const auto &server : ListServers()) {
		// Telegram is not an Novagram backend and serves no
		// /novagram/server-info -- asking would just time out.
		if (server.isTelegram || !server.valid()) {
			continue;
		}
		targets.push_back(server);
	}
	if (targets.empty()) {
		return;
	}

	running = true;
	remaining = int(targets.size());
	const auto finished = [] {
		if (--remaining <= 0) {
			running = false;
		}
	};
	for (const auto &server : targets) {
		const auto host = server.host;
		const auto port = server.port;
		FetchServerInfo(host, port, [=](
				std::optional<ServerInfoFetchResult> result) {
			if (!result) {
				finished();
				return;
			}
			const auto stillMatches = [=] {
				if (server.isOfficial) {
					return true;
				}
				const auto cur = FindServer(server.id);
				return cur && cur->host == host && cur->port == port;
			};
			if (!stillMatches()) {
				finished();
				return;
			}
			// result->rsaPublicKeyPem and result->dcId are deliberately
			// ignored: this path must never be able to move a server or
			// change the key its handshake is checked against.
			const auto name = result->name;
			const auto description = result->description;
			if (!result->hasIcon) {
				// Explicit "no icon" -- clears one previously fetched from
				// this server, so deleting it there deletes it here.
				ApplyFetchedIdentity(
					server,
					name,
					description,
					QString(),
					false);
				finished();
				return;
			}
			FetchServerIcon(host, port, [=](QByteArray data) {
				if (!stillMatches()) {
					finished();
					return;
				}
				auto logoPath = QString();
				if (const auto saved = SaveFetchedServerLogo(
						server.id,
						data)) {
					logoPath = *saved;
				}
				// hasIcon stays true even when the download failed and
				// logoPath is empty: the server does have an icon, this
				// round just did not get it, so keep the stored one.
				ApplyFetchedIdentity(
					server,
					name,
					description,
					logoPath,
					true);
				finished();
			});
		});
	}
}

} // namespace Novagram
