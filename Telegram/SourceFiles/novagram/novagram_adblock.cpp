/*
This file is part of Novagram Desktop Client.
*/
#include "novagram/novagram_adblock.h"
#include "novagram/novagram_paths.h"

#include "core/application.h"

#include <QtCore/QFile>
#include <QtCore/QSaveFile>
#include <QtCore/QDir>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QJsonArray>
#include <QtCore/QSet>

namespace Novagram::AdBlock {
namespace {

struct Config {
	bool enabled = true;
	QSet<uint64> whitelist;
};

QString ConfigFilePath() {
	return DataFilePath(u"novagram_adblock.json"_q);
}

Config &Data() {
	static Config instance = []() {
		Config c;
		auto file = QFile(ConfigFilePath());
		if (file.open(QIODevice::ReadOnly)) {
			const auto doc = QJsonDocument::fromJson(file.readAll());
			if (doc.isObject()) {
				const auto obj = doc.object();
				if (obj.contains(u"enabled"_q)) {
					c.enabled = obj[u"enabled"_q].toBool();
				}
				if (obj.contains(u"whitelist"_q)) {
					for (const auto &val : obj[u"whitelist"_q].toArray()) {
						c.whitelist.insert(static_cast<uint64>(val.toVariant().toULongLong()));
					}
				}
			}
		}
		return c;
	}();
	return instance;
}

void Save() {
	const auto &c = Data();
	auto obj = QJsonObject();
	obj[u"enabled"_q] = c.enabled;

	auto arr = QJsonArray();
	for (const auto id : c.whitelist) {
		arr.append(static_cast<qint64>(id));
	}
	obj[u"whitelist"_q] = arr;

	const auto path = ConfigFilePath();
	QDir().mkpath(QFileInfo(path).absolutePath());
	auto file = QSaveFile(path);
	if (file.open(QIODevice::WriteOnly)) {
		file.write(QJsonDocument(obj).toJson());
		file.commit();
	}
}

} // namespace

bool IsEnabled() {
	return Data().enabled;
}

void SetEnabled(bool enabled) {
	if (Data().enabled != enabled) {
		Data().enabled = enabled;
		Save();
	}
}

bool IsWhitelisted(uint64 peerBareId) {
	return Data().whitelist.contains(peerBareId);
}

const QSet<uint64> &Whitelist() {
	return Data().whitelist;
}

void AddToWhitelist(uint64 peerBareId) {
	if (!Data().whitelist.contains(peerBareId)) {
		Data().whitelist.insert(peerBareId);
		Save();
	}
}

void RemoveFromWhitelist(uint64 peerBareId) {
	if (Data().whitelist.remove(peerBareId)) {
		Save();
	}
}

void ToggleWhitelist(uint64 peerBareId) {
	if (IsWhitelisted(peerBareId)) {
		RemoveFromWhitelist(peerBareId);
	} else {
		AddToWhitelist(peerBareId);
	}
}

bool ShouldHideSponsored(uint64 peerBareId) {
	return IsEnabled() && !IsWhitelisted(peerBareId);
}

bool ShouldHidePromoProxy() {
	return IsEnabled();
}

} // namespace Novagram::AdBlock
