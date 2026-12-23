/*
This file is part of Novagram Desktop Client.
*/
#include "novagram/novagram_build_info.h"

#include "core/version.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QCryptographicHash>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>

namespace Novagram::BuildInfo {

QString Version() {
	return QString::fromLatin1(AppVersionStr);
}

QString Commit() {
	return QString::fromLatin1(NOVAGRAM_GIT_COMMIT);
}

bool Dirty() {
	return NOVAGRAM_GIT_DIRTY != 0;
}

QString BuildTime() {
	return QString::fromLatin1(NOVAGRAM_BUILD_TIME);
}

QString ExecutablePath() {
	const auto path = QCoreApplication::applicationFilePath();
	const auto canonical = QFileInfo(path).canonicalFilePath();
	return canonical.isEmpty() ? path : canonical;
}

QString ExecutableSha256() {
	QFile file(ExecutablePath());
	if (!file.open(QIODevice::ReadOnly)) {
		return u"?"_q;
	}
	QCryptographicHash hash(QCryptographicHash::Sha256);
	QByteArray buffer(256 * 1024, Qt::Uninitialized);
	while (true) {
		const auto read = file.read(buffer.data(), buffer.size());
		if (read < 0) {
			return u"?"_q;
		}
		if (read == 0) {
			break;
		}
		hash.addData(QByteArrayView(buffer.constData(), read));
	}
	const auto result = hash.result();
	return result.isEmpty()
		? u"?"_q
		: QString::fromLatin1(result.toHex());
}

QString Report(const QString &executableSha256) {
	return u"NovaGram Desktop build report"_q
		+ u"\nversion="_q + Version()
		+ u"\ncommit="_q + Commit()
		+ u"\ndirty="_q + (Dirty() ? u"1"_q : u"0"_q)
		+ u"\nbuild_time="_q + BuildTime()
		+ u"\nexecutable="_q + ExecutablePath()
		+ u"\nexecutable_sha256="_q
		+ (executableSha256.isEmpty() ? u"?"_q : executableSha256);
}

} // namespace Novagram::BuildInfo
