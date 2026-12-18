/*
This file is part of Novagram Desktop Client.
*/
#pragma once

#include "base/basic_types.h"
#include <QtCore/QObject>
#include <QtCore/QString>

namespace Novagram::TgWs {

void Start();
void Stop();
void Restart();
[[nodiscard]] bool IsRunning();
[[nodiscard]] int ActivePort();

void ApplyProxyToTelegram(bool enable);
void AutoEnableIfBlockedBeforeLogin();
void TestDomain(
	const QString &domain,
	Fn<void(bool ok, int ms, QString msg)> done);

[[nodiscard]] QString LogsText();
void ClearLogs();

} // namespace Novagram::TgWs
