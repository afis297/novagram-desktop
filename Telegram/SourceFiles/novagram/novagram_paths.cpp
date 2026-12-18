/*
This file is part of Novagram Desktop Client.
*/
#include "novagram/novagram_paths.h"

#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>

#include <algorithm>

namespace Novagram {

QString DataFilePath(const QString &name) {
	const auto dir = cWorkingDir() + u"tdata/"_q;
	const auto path = dir + name;
	if (QFileInfo::exists(path)) {
		return path;
	}
	// One-time migration from the pre-rename file names: the fork used to
	// write "owpengram*" and existing users must not lose their settings.
	if (!name.startsWith(u"novagram"_q)) {
		return path;
	}
	const auto legacyName = u"owpengram"_q + name.mid(8);
	const auto legacyPath = dir + legacyName;
	if (QFileInfo::exists(legacyPath)) {
		if (QFile::copy(legacyPath, path)) {
			QFile::remove(legacyPath);
		}
	}
	return path;
}

void EraseFileSecure(const QString &path, qint64 maxOverwriteBytes) {
	auto file = QFile(path);
	if (file.open(QIODevice::ReadWrite)) {
		const auto size = file.size();
		if (size > 0 && (maxOverwriteBytes < 0 || size <= maxOverwriteBytes)) {
			auto zeros = QByteArray(64 * 1024, char(0));
			auto left = size;
			file.seek(0);
			while (left > 0) {
				const auto part = int(std::min<qint64>(left, zeros.size()));
				file.write(zeros.constData(), part);
				left -= part;
			}
			file.flush();
		}
		file.close();
	}
	QFile::remove(path);
}

bool ConstantTimeEquals(const QByteArray &a, const QByteArray &b) {
	if (a.size() != b.size()) {
		return false;
	}
	auto diff = uchar(0);
	for (auto i = 0; i != a.size(); ++i) {
		diff |= uchar(a[i] ^ b[i]);
	}
	return !diff;
}

} // namespace Novagram
