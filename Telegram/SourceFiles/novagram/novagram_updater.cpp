/*
This file is part of Novagram Desktop Client.
*/
#include "novagram/novagram_updater.h"

#include "novagram/novagram_build_info.h"
#include "novagram/novagram_paths.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QCryptographicHash>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QProcess>
#include <QtCore/QRegularExpression>
#include <QtCore/QSaveFile>
#include <QtCore/QStandardPaths>
#include <QtCore/QTimer>
#include <QtCore/QUrl>
#include <rpl/event_stream.h>
#include <QtGui/QClipboard>
#include <QtGui/QDesktopServices>
#include <QtGui/QGuiApplication>
#include <QtNetwork/QNetworkAccessManager>
#include <QtNetwork/QNetworkReply>
#include <QtNetwork/QNetworkRequest>

namespace Novagram::Updater {
namespace {

constexpr auto kReleasesApiUrl =
	"https://api.github.com/repos/afis297/novagram-desktop/releases?per_page=10";
constexpr auto kMaxApiBytes = 2 * 1024 * 1024;
constexpr auto kMaxShaSumsBytes = 256 * 1024;
constexpr qint64 kMaxAppImageBytes = 500LL * 1024 * 1024;
constexpr auto kAutoCheckDelayMs = 5 * 1000;
constexpr auto kAutoCheckIntervalMs = 6 * 60 * 60 * 1000;

std::optional<UpdateInfo> &CachedUpdateRef() {
	static auto *value = new std::optional<UpdateInfo>();
	return *value;
}

rpl::event_stream<> &UpdatesChangedStream() {
	static auto *stream = new rpl::event_stream<>();
	return *stream;
}

bool gAutoCheckStarted = false;

[[nodiscard]] QString ChannelFilePath() {
	return DataFilePath(u"novagram_update_channel.txt"_q);
}

[[nodiscard]] QString HiddenTagFilePath() {
	return DataFilePath(u"novagram_update_hidden.txt"_q);
}

[[nodiscard]] QString ReadHiddenTag() {
	QFile f(HiddenTagFilePath());
	if (!f.open(QIODevice::ReadOnly)) {
		return {};
	}
	return QString::fromUtf8(f.readAll()).trimmed();
}

[[nodiscard]] bool IsHttpsUrl(const QUrl &url) {
	return url.isValid()
		&& url.scheme().compare(u"https"_q, Qt::CaseInsensitive) == 0;
}

[[nodiscard]] QString NormalizeTag(const QString &tag) {
	auto s = tag.trimmed();
	if (s.startsWith('v') || s.startsWith('V')) {
		s = s.mid(1);
	}
	return s;
}

[[nodiscard]] QString StripTestSuffix(const QString &version) {
	auto s = version.trimmed();
	if (s.endsWith(u"t"_q, Qt::CaseInsensitive)) {
		s.chop(1);
	}
	return s;
}

[[nodiscard]] bool IsNightlyTag(const QString &tag) {
	return tag.contains(u"-nightly-"_q, Qt::CaseInsensitive)
		|| tag.endsWith(u"-nightly"_q, Qt::CaseInsensitive);
}

[[nodiscard]] bool IsTestVersion(const QString &version) {
	return version.trimmed().endsWith(u"t"_q, Qt::CaseInsensitive);
}

struct ParsedVersion {
	QList<int> parts;
	int ng = 0; // legacy -ng<N> suffix, >0 when present
	bool prerelease = false;
	bool nightly = false;
	QString normalized;
};

[[nodiscard]] ParsedVersion ParseVersion(const QString &tag, bool ghPrerelease) {
	ParsedVersion out;
	const auto norm = NormalizeTag(tag);
	const auto stripped = StripTestSuffix(norm);
	out.normalized = stripped;
	out.nightly = IsNightlyTag(norm);
	out.prerelease = ghPrerelease || IsTestVersion(norm) || out.nightly;
	const auto dash = stripped.indexOf('-');
	const auto core = (dash >= 0 ? stripped.left(dash) : stripped)
		.split('+').first();
	for (const auto &seg : core.split('.')) {
		bool ok = false;
		const auto num = seg.toInt(&ok);
		if (!ok) {
			break;
		}
		out.parts.append(num);
	}
	if (dash >= 0) {
		static const auto kNgRe = QRegularExpression(
			u"^-ng(\\d+)(?:[^\\d]|$)"_q,
			QRegularExpression::CaseInsensitiveOption);
		const auto m = kNgRe.match(stripped.mid(dash));
		if (m.hasMatch()) {
			out.ng = m.captured(1).toInt();
		}
	}
	return out;
}

// Release rank on the same 3-part upstream base:
// legacy -ng<N> (0) < bare upstream (1) < <upstream>.<N> (2).
[[nodiscard]] int VersionGroup(const ParsedVersion &v) {
	if (v.ng > 0) {
		return 0;
	}
	return (v.parts.size() > 3) ? 2 : 1;
}

[[nodiscard]] int CompareParsedVersions(
		const ParsedVersion &a,
		const ParsedVersion &b) {
	for (auto i = 0; i < 3; ++i) {
		const auto av = (i < a.parts.size()) ? a.parts[i] : 0;
		const auto bv = (i < b.parts.size()) ? b.parts[i] : 0;
		if (av != bv) {
			return (av > bv) ? 1 : -1;
		}
	}
	const auto ga = VersionGroup(a);
	const auto gb = VersionGroup(b);
	if (ga != gb) {
		return (ga > gb) ? 1 : -1;
	}
	if (ga == 0 && a.ng != b.ng) {
		return (a.ng > b.ng) ? 1 : -1;
	}
	if (ga == 2) {
		const auto count = std::max(a.parts.size(), b.parts.size());
		for (auto i = 3; i < count; ++i) {
			const auto av = (i < a.parts.size()) ? a.parts[i] : 0;
			const auto bv = (i < b.parts.size()) ? b.parts[i] : 0;
			if (av != bv) {
				return (av > bv) ? 1 : -1;
			}
		}
	}
	if (a.prerelease != b.prerelease) {
		return a.prerelease ? -1 : 1;
	}
	return 0;
}

[[nodiscard]] bool IsNewerTag(
		const QString &remoteTag,
		bool remotePrerelease,
		const QString &localVersion,
		const QString &localCommit) {
	const auto r = ParseVersion(remoteTag, remotePrerelease);
	const auto l = ParseVersion(localVersion, false);
	const auto cmp = CompareParsedVersions(r, l);
	if (cmp != 0) {
		return cmp > 0;
	}
	if (r.prerelease) {
		if (!localCommit.isEmpty()
			&& localCommit.size() >= 7
			&& r.normalized.contains(localCommit.left(7), Qt::CaseInsensitive)) {
			return false;
		}
		return r.nightly
			&& r.normalized.compare(l.normalized, Qt::CaseInsensitive) != 0;
	}
	return false;
}

[[nodiscard]] QString ParseExpectedSha256(
		const QByteArray &sums,
		const QString &fileName) {
	const auto text = QString::fromUtf8(sums);
	for (const auto &rawLine : text.split('\n')) {
		const auto line = rawLine.trimmed();
		if (line.isEmpty()) {
			continue;
		}
		static const auto kRe = QRegularExpression(
			u"^([0-9a-fA-F]{64})\\s+\\*?(.+)$"_q);
		const auto m = kRe.match(line);
		if (!m.hasMatch()) {
			continue;
		}
		const auto name = QFileInfo(m.captured(2).trimmed()).fileName();
		if (name == fileName) {
			return m.captured(1).toLower();
		}
	}
	return {};
}

[[nodiscard]] QNetworkRequest MakeRequest(const QUrl &url) {
	QNetworkRequest req(url);
	req.setAttribute(
		QNetworkRequest::RedirectPolicyAttribute,
		QNetworkRequest::NoLessSafeRedirectPolicy);
	req.setHeader(
		QNetworkRequest::UserAgentHeader,
		u"NovaGram-Desktop/"_q + BuildInfo::Version());
	req.setRawHeader("Accept", "application/vnd.github+json");
	req.setTransferTimeout(15000);
	return req;
}

[[nodiscard]] QString FindAurHelper() {
	if (!QStandardPaths::findExecutable(u"paru"_q).isEmpty()) {
		return u"paru"_q;
	}
	if (!QStandardPaths::findExecutable(u"yay"_q).isEmpty()) {
		return u"yay"_q;
	}
	return {};
}

void LaunchAurUpgrade(Fn<void(bool ok, QString message)> done) {
	const auto helper = FindAurHelper();
	if (helper.isEmpty()) {
		if (done) {
			done(false, u"Не найден paru или yay для обновления из AUR"_q);
		}
		return;
	}
	const auto cmd = helper + u" -Syu novagram-desktop-bin"_q;
	const auto shellCmd = cmd
		+ u"; echo; read -r -p 'Press Enter to close...' _"_q;

	const std::vector<std::pair<QString, QStringList>> terminals = {
		{ u"konsole"_q, { u"-e"_q, u"bash"_q, u"-lc"_q, shellCmd } },
		{ u"kitty"_q, { u"bash"_q, u"-lc"_q, shellCmd } },
		{ u"alacritty"_q, { u"-e"_q, u"bash"_q, u"-lc"_q, shellCmd } },
		{ u"gnome-terminal"_q, { u"--"_q, u"bash"_q, u"-lc"_q, shellCmd } },
		{ u"xfce4-terminal"_q, { u"-e"_q, u"bash -lc \""_q + shellCmd + u"\""_q } },
		{ u"xterm"_q, { u"-e"_q, u"bash"_q, u"-lc"_q, shellCmd } },
	};
	for (const auto &[bin, args] : terminals) {
		const auto exe = QStandardPaths::findExecutable(bin);
		if (!exe.isEmpty() && QProcess::startDetached(exe, args)) {
			if (done) {
				done(true, u"Запущено в терминале: "_q + cmd);
			}
			return;
		}
	}
	if (auto *cb = QGuiApplication::clipboard()) {
		cb->setText(cmd);
	}
	if (done) {
		done(false, u"Терминал не найден. Команда скопирована: "_q + cmd);
	}
}

void DownloadAndReplaceAppImage(
		const UpdateInfo &info,
		Fn<void(int percent)> progress,
		Fn<void(bool ok, QString message)> done) {
	const auto appImagePath = qEnvironmentVariable("APPIMAGE");
	if (appImagePath.isEmpty()) {
		if (done) done(false, u"Переменная APPIMAGE не задана"_q);
		return;
	}
	const auto imageUrl = QUrl(info.appImageUrl);
	const auto sumsUrl = QUrl(info.sha256SumsUrl);
	if (!IsHttpsUrl(imageUrl) || !IsHttpsUrl(sumsUrl)) {
		if (done) done(false, u"Нужны HTTPS-ссылки на AppImage и SHA256SUMS"_q);
		return;
	}
	auto *nam = new QNetworkAccessManager(QCoreApplication::instance());
	auto *sumsReply = nam->get(MakeRequest(sumsUrl));
	QObject::connect(sumsReply, &QNetworkReply::finished, nam, [=] {
		sumsReply->deleteLater();
		if (sumsReply->error() != QNetworkReply::NoError
			|| !IsHttpsUrl(sumsReply->url())) {
			nam->deleteLater();
			if (done) done(false, u"Не удалось скачать SHA256SUMS"_q);
			return;
		}
		const auto sumsBytes = sumsReply->read(kMaxShaSumsBytes + 1);
		if (sumsBytes.size() > kMaxShaSumsBytes) {
			nam->deleteLater();
			if (done) done(false, u"SHA256SUMS слишком большой"_q);
			return;
		}
		const auto expectedHash = ParseExpectedSha256(sumsBytes, info.appImageName);
		if (expectedHash.isEmpty()) {
			nam->deleteLater();
			if (done) done(false, u"В SHA256SUMS нет хеша для AppImage"_q);
			return;
		}

		auto outFile = std::make_shared<QSaveFile>(appImagePath);
		outFile->setDirectWriteFallback(false);
		if (!outFile->open(QIODevice::WriteOnly | QIODevice::Truncate)) {
			outFile->cancelWriting();
			nam->deleteLater();
			if (done) done(false, u"Нет прав на запись рядом с AppImage"_q);
			return;
		}
		auto *imgReply = nam->get(MakeRequest(imageUrl));
		auto written = std::make_shared<qint64>(0);
		auto aborted = std::make_shared<bool>(false);
		auto hash = std::make_shared<QCryptographicHash>(QCryptographicHash::Sha256);
		QObject::connect(imgReply, &QNetworkReply::readyRead, nam, [=] {
			if (*aborted) return;
			const auto chunk = imgReply->readAll();
			*written += chunk.size();
			if (*written > kMaxAppImageBytes) {
				*aborted = true;
				imgReply->abort();
				return;
			}
			if (outFile->write(chunk) != chunk.size()) {
				*aborted = true;
				imgReply->abort();
				return;
			}
			hash->addData(chunk);
		});
		QObject::connect(
			imgReply,
			&QNetworkReply::downloadProgress,
			nam,
			[=](qint64 recv, qint64 total) {
				if (progress && total > 0) {
					progress(int(std::clamp<qint64>((recv * 100) / total, 0, 100)));
				}
			});
		QObject::connect(imgReply, &QNetworkReply::finished, nam, [=] {
			imgReply->deleteLater();
			if (*aborted
				|| imgReply->error() != QNetworkReply::NoError
				|| !IsHttpsUrl(imgReply->url())) {
				outFile->cancelWriting();
				nam->deleteLater();
				if (done) done(false, u"Ошибка загрузки AppImage"_q);
				return;
			}
			const auto actualHash = QString::fromLatin1(hash->result().toHex()).toLower();
			if (actualHash.isEmpty() || actualHash != expectedHash) {
				outFile->cancelWriting();
				nam->deleteLater();
				if (done) done(false, u"Ошибка проверки SHA-256 AppImage"_q);
				return;
			}
			outFile->setPermissions(
				QFileDevice::ReadOwner
					| QFileDevice::WriteOwner
					| QFileDevice::ExeOwner
					| QFileDevice::ReadGroup
					| QFileDevice::ExeGroup
					| QFileDevice::ReadOther
					| QFileDevice::ExeOther);
			if (!outFile->commit()) {
				outFile->cancelWriting();
				nam->deleteLater();
				if (done) done(false, u"Не удалось заменить AppImage"_q);
				return;
			}
			nam->deleteLater();
			if (done) done(true, u"Обновлено, перезапуск…"_q);
			// Preserve active profile (-workdir), since Qt args may drop it inside AppImage.
			QStringList restartArgs;
			const auto workdir = QDir::cleanPath(cWorkingDir());
			if (!workdir.isEmpty()) {
				restartArgs << u"-workdir"_q << workdir;
			}
			QProcess::startDetached(appImagePath, restartArgs);
			QCoreApplication::quit();
		});
	});
}

} // namespace

bool IsBetaChannel() {
	QFile f(ChannelFilePath());
	if (!f.open(QIODevice::ReadOnly)) {
		return false;
	}
	return f.readAll().trimmed().compare("beta", Qt::CaseInsensitive) == 0;
}

void SetBetaChannel(bool beta) {
	const auto path = ChannelFilePath();
	QDir().mkpath(QFileInfo(path).absolutePath());
	QSaveFile out(path);
	if (out.open(QIODevice::WriteOnly)) {
		out.write(beta ? "beta\n" : "stable\n");
		out.commit();
	}
	CachedUpdateRef().reset();
	SetHiddenTag({});
	UpdatesChangedStream().fire({});
	if (gAutoCheckStarted) {
		CheckForUpdates(beta, nullptr);
	}
}

std::optional<UpdateInfo> CachedUpdate() {
	return CachedUpdateRef();
}

rpl::producer<> UpdatesChanged() {
	return UpdatesChangedStream().events();
}

bool IsUpdateHidden(const QString &tag) {
	if (tag.isEmpty()) {
		return false;
	}
	return ReadHiddenTag() == tag.trimmed();
}

void SetHiddenTag(const QString &tag) {
	const auto path = HiddenTagFilePath();
	QDir().mkpath(QFileInfo(path).absolutePath());
	if (tag.trimmed().isEmpty()) {
		QFile::remove(path);
	} else {
		QSaveFile out(path);
		if (out.open(QIODevice::WriteOnly)) {
			out.write(tag.trimmed().toUtf8() + '\n');
			out.commit();
		}
	}
	UpdatesChangedStream().fire({});
}

void EnsureAutoCheck() {
	if (gAutoCheckStarted) {
		return;
	}
	gAutoCheckStarted = true;
	auto *app = QCoreApplication::instance();
	if (!app) {
		return;
	}
	QTimer::singleShot(kAutoCheckDelayMs, app, [] {
		CheckForUpdates(IsBetaChannel(), nullptr);
	});
	auto *timer = new QTimer(app);
	timer->setInterval(kAutoCheckIntervalMs);
	QObject::connect(timer, &QTimer::timeout, app, [] {
		CheckForUpdates(IsBetaChannel(), nullptr);
	});
	timer->start();
}

InstallMode DetectInstallMode() {
	static const auto cached = [] {
		if (!qEnvironmentVariable("APPIMAGE").isEmpty()) {
			return InstallMode::AppImage;
		}
#ifdef Q_OS_LINUX
		const auto exe = BuildInfo::ExecutablePath();
		if (!exe.isEmpty()
			&& !QStandardPaths::findExecutable(u"pacman"_q).isEmpty()
			&& QProcess::execute(u"pacman"_q, { u"-Qo"_q, exe }) == 0) {
			return InstallMode::Aur;
		}
#endif
		return InstallMode::Manual;
	}();
	return cached;
}

QString InstallModeLabel(InstallMode mode, bool isRu) {
	switch (mode) {
	case InstallMode::AppImage:
		return u"AppImage"_q;
	case InstallMode::Aur: {
		const auto helper = FindAurHelper();
		return helper.isEmpty()
			? u"AUR"_q
			: u"AUR (%1)"_q.arg(helper);
	}
	case InstallMode::Manual:
		return isRu ? u"Ручная установка"_q : u"Manual install"_q;
	}
	return {};
}

void CheckForUpdates(bool beta, Fn<void(CheckResult)> done) {
	auto *nam = new QNetworkAccessManager(QCoreApplication::instance());
	auto *reply = nam->get(MakeRequest(QUrl(QString::fromLatin1(kReleasesApiUrl))));
	QObject::connect(reply, &QNetworkReply::finished, nam, [=] {
		reply->deleteLater();
		nam->deleteLater();
		CheckResult res;
		if (reply->error() != QNetworkReply::NoError) {
			res.error = reply->errorString();
			if (done) done(res);
			return;
		}
		const auto raw = reply->read(kMaxApiBytes + 1);
		if (raw.size() > kMaxApiBytes) {
			res.error = u"Ответ сервера слишком большой"_q;
			if (done) done(res);
			return;
		}
		QJsonParseError err;
		const auto doc = QJsonDocument::fromJson(raw, &err);
		if (err.error != QJsonParseError::NoError || !doc.isArray()) {
			res.error = err.errorString();
			if (done) done(res);
			return;
		}
		res.ok = true;
		bool hasBest = false;
		ParsedVersion bestVersion;
		for (const auto &v : doc.array()) {
			const auto obj = v.toObject();
			if (obj.value(u"draft"_q).toBool()) {
				continue;
			}
			const auto tag = obj.value(u"tag_name"_q).toString();
			const auto prerelease = obj.value(u"prerelease"_q).toBool()
				|| IsTestVersion(tag)
				|| IsNightlyTag(tag);
			if (!beta && prerelease) {
				continue;
			}
			const auto parsed = ParseVersion(tag, prerelease);
			if (hasBest && CompareParsedVersions(parsed, bestVersion) <= 0) {
				continue;
			}
			UpdateInfo info;
			info.tag = tag;
			info.title = obj.value(u"name"_q).toString();
			info.prerelease = prerelease;
			const auto html = QUrl(obj.value(u"html_url"_q).toString());
			if (IsHttpsUrl(html)) {
				info.htmlUrl = html.toString();
			}
			for (const auto &av : obj.value(u"assets"_q).toArray()) {
				const auto a = av.toObject();
				const auto name = a.value(u"name"_q).toString();
				const auto url = QUrl(a.value(u"browser_download_url"_q).toString());
				if (!IsHttpsUrl(url)) {
					continue;
				}
				if (info.appImageUrl.isEmpty()
					&& name.endsWith(u".AppImage"_q, Qt::CaseInsensitive)) {
					info.appImageUrl = url.toString();
					info.appImageName = name;
				} else if (info.sha256SumsUrl.isEmpty()
					&& name == u"SHA256SUMS"_q) {
					info.sha256SumsUrl = url.toString();
				}
			}
			info.available = IsNewerTag(
				info.tag,
				prerelease,
				BuildInfo::Version(),
				BuildInfo::Commit());
			res.info = info;
			bestVersion = parsed;
			hasBest = true;
		}
		if (beta == IsBetaChannel()) {
			if (res.info.available) {
				CachedUpdateRef() = res.info;
			} else {
				CachedUpdateRef().reset();
			}
			UpdatesChangedStream().fire({});
		}
		if (done) done(res);
	});
}

void ApplyUpdate(
		const UpdateInfo &info,
		Fn<void(int percent)> progress,
		Fn<void(bool ok, QString message)> done) {
	switch (DetectInstallMode()) {
	case InstallMode::Aur:
		LaunchAurUpgrade(std::move(done));
		return;
	case InstallMode::AppImage:
		DownloadAndReplaceAppImage(info, std::move(progress), std::move(done));
		return;
	case InstallMode::Manual:
		if (IsHttpsUrl(QUrl(info.htmlUrl))) {
			QDesktopServices::openUrl(QUrl(info.htmlUrl));
			if (done) done(true, u"Открыта страница релиза"_q);
		} else {
			if (done) done(false, u"Нет ссылки на релиз"_q);
		}
		return;
	}
}

} // namespace Novagram::Updater
