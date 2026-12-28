/*
This file is part of Novagram Desktop Client.
*/
#pragma once

#include "base/basic_types.h"

#include <optional>
#include <QtCore/QString>
#include <rpl/producer.h>

namespace Novagram::Updater {

enum class InstallMode {
	AppImage,
	Aur,
	Manual,
};

struct UpdateInfo {
	bool available = false;
	bool prerelease = false;
	QString tag;
	QString title;
	QString htmlUrl;
	QString appImageUrl;
	QString appImageName;
	QString sha256SumsUrl;
};

struct CheckResult {
	bool ok = false;
	QString error;
	UpdateInfo info;
};

[[nodiscard]] bool IsBetaChannel();
void SetBetaChannel(bool beta);

[[nodiscard]] std::optional<UpdateInfo> CachedUpdate();
[[nodiscard]] rpl::producer<> UpdatesChanged();
[[nodiscard]] bool IsUpdateHidden(const QString &tag);
void SetHiddenTag(const QString &tag);
void EnsureAutoCheck();

[[nodiscard]] InstallMode DetectInstallMode();
[[nodiscard]] QString InstallModeLabel(InstallMode mode, bool isRu);

void CheckForUpdates(bool beta, Fn<void(CheckResult)> done);
void ApplyUpdate(
	const UpdateInfo &info,
	Fn<void(int percent)> progress,
	Fn<void(bool ok, QString message)> done);

} // namespace Novagram::Updater
