/*
This file is part of Novagram Desktop Client.
*/
#include "novagram/novagram_paths.h"

#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>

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

} // namespace Novagram
