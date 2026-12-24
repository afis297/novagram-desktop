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
#include <QtCore/QUrl>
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

[[nodiscard]] QString ChannelFilePath() {
	return DataFilePath(u"novagram_update_channel.txt"_q);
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

[[nodiscard]] QList<int> ParseVersionParts(const QString &version) {
	QList<int> parts;
	const auto core = NormalizeTag(version).split('-').first().split('+').first();
	for (const auto &seg : core.split('.')) {
		bool ok = false;
		const auto num = seg.toInt(&ok);
		if (!ok) {
			break;
		}
		parts.append(num);
	}
	return parts;
}

[[nodiscard]] int ParseSuffixNumber(const QString &normTag, const QString &prefix) {
	const auto dash = normTag.indexOf('-');
	if (dash < 0) {
		return 0;
	}
	const auto suffix = normTag.mid(dash + 1).toLower();
	if (!suffix.startsWith(prefix)) {
		return 0;
	}
	bool ok = false;
	const auto num = suffix.mid(prefix.size()).toInt(&ok);
	return ok ? num : 0;
}

[[nodiscard]] bool IsNewerTag(
		const QString &remoteTag,
		bool remotePrerelease,
		const QString &localVersion,
		const QString &localCommit) {
	const auto r = ParseVersionParts(remoteTag);
	const auto l = ParseVersionParts(localVersion);
	const auto count = std::max(r.size(), l.size());
	for (auto i = 0; i < count; ++i) {
		const auto rv = (i < r.size()) ? r[i] : 0;
		const auto lv = (i < l.size()) ? l[i] : 0;
		if (rv != lv) {
			return rv > lv;
		}
	}
	const auto normRemote = NormalizeTag(remoteTag);
	const auto normLocal = NormalizeTag(localVersion);
	const auto remoteNg = ParseSuffixNumber(normRemote, u"ng"_q);
	const auto localNg = ParseSuffixNumber(normLocal, u"ng"_q);
	if (remoteNg > 0 && remoteNg > localNg) {
		return true;
	}
	if (remotePrerelease) {
		if (!localCommit.isEmpty()
			&& localCommit.size() >= 7
			&& normRemote.contains(localCommit.left(7), Qt::CaseInsensitive)) {
			return false;
		}
		return normRemote.compare(normLocal, Qt::CaseInsensitive) != 0;
	}
	return normRemote.compare(normLocal, Qt::CaseInsensitive) != 0
		&& !normRemote.isEmpty();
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

[[nodiscard]] QString Sha256File(const QString &path) {
	QFile f(path);
	if (!f.open(QIODevice::ReadOnly)) {
		return {};
	}
	QCryptographicHash hash(QCryptographicHash::Sha256);
	QByteArray buf(256 * 1024, Qt::Uninitialized);
	while (true) {
		const auto n = f.read(buf.data(), buf.size());
		if (n < 0) {
			return {};
		}
		if (n == 0) {
			break;
		}
		hash.addData(QByteArrayView(buf.constData(), n));
	}
	return QString::fromLatin1(hash.result().toHex()).toLower();
}

void LaunchAurUpgrade(Fn<void(bool ok, QString message)> done) {
	const auto hasParu = !QStandardPaths::findExecutable(u"paru"_q).isEmpty();
	const auto hasYay = !QStandardPaths::findExecutable(u"yay"_q).isEmpty();
	const auto cmd = hasParu
		? u"paru -Syu novagram-desktop-bin"_q
		: hasYay
		? u"yay -Syu novagram-desktop-bin"_q
		: u"paru -Syu novagram-desktop-bin"_q;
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

		const auto tmpPath = appImagePath + u".novagram-update.tmp"_q;
		auto *outFile = new QFile(tmpPath);
		if (!outFile->open(QIODevice::WriteOnly | QIODevice::Truncate)) {
			delete outFile;
			nam->deleteLater();
			if (done) done(false, u"Нет прав на запись рядом с AppImage"_q);
			return;
		}
		auto *imgReply = nam->get(MakeRequest(imageUrl));
		auto written = std::make_shared<qint64>(0);
		auto aborted = std::make_shared<bool>(false);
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
			}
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
			outFile->close();
			delete outFile;
			const auto cleanup = [&] { QFile::remove(tmpPath); };
			if (*aborted
				|| imgReply->error() != QNetworkReply::NoError
				|| !IsHttpsUrl(imgReply->url())) {
				cleanup();
				nam->deleteLater();
				if (done) done(false, u"Ошибка загрузки AppImage"_q);
				return;
			}
			const auto actualHash = Sha256File(tmpPath);
			if (actualHash.isEmpty() || actualHash != expectedHash) {
				cleanup();
				nam->deleteLater();
				if (done) done(false, u"Ошибка проверки SHA-256 AppImage"_q);
				return;
			}
			QFile::setPermissions(
				tmpPath,
				QFileDevice::ReadOwner
					| QFileDevice::WriteOwner
					| QFileDevice::ExeOwner
					| QFileDevice::ReadGroup
					| QFileDevice::ExeGroup
					| QFileDevice::ReadOther
					| QFileDevice::ExeOther);
			const auto backupPath = appImagePath + u".novagram-old.tmp"_q;
			QFile::remove(backupPath);
			QFile::rename(appImagePath, backupPath);
			if (!QFile::rename(tmpPath, appImagePath)) {
				QFile::rename(backupPath, appImagePath);
				cleanup();
				nam->deleteLater();
				if (done) done(false, u"Не удалось заменить AppImage"_q);
				return;
			}
			QFile::remove(backupPath);
			nam->deleteLater();
			if (done) done(true, u"Обновлено, перезапуск…"_q);
			QProcess::startDetached(
				appImagePath,
				QCoreApplication::arguments().mid(1));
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
	case InstallMode::Aur:
		return u"AUR (paru)"_q;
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
			res.error = u"Response too large"_q;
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
		for (const auto &v : doc.array()) {
			const auto obj = v.toObject();
			if (obj.value(u"draft"_q).toBool()) {
				continue;
			}
			const auto prerelease = obj.value(u"prerelease"_q).toBool();
			if (!beta && prerelease) {
				continue;
			}
			UpdateInfo info;
			info.tag = obj.value(u"tag_name"_q).toString();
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
			break;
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
