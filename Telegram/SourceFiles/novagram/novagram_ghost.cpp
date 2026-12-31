/*
This file is part of Novagram Desktop Client.
*/
#include "novagram/novagram_keep.h"
#include "novagram/novagram_keep_util.h"
#include "novagram/novagram_options.h"
#include "novagram/novagram_paths.h"

#include "base/unixtime.h"
#include "core/application.h"
#include "data/data_msg_id.h"
#include "data/data_peer.h"
#include "data/data_session.h"
#include "history/history.h"
#include "history/history_item.h"
#include "main/main_session.h"
#include "lang/lang_instance.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "ui/layers/generic_box.h"
#include "ui/vertical_list.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/checkbox.h"
#include "ui/widgets/labels.h"
#include "ui/wrap/vertical_layout.h"
#include "window/window_session_controller.h"
#include "styles/style_boxes.h"
#include "styles/style_layers.h"
#include "styles/style_settings.h"
#include "tgw/tgw_storage.h"

#include <QtCore/QDateTime>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QHash>
#include <QtCore/QSaveFile>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QJsonArray>
#include <QtGui/QClipboard>
#include <QtGui/QGuiApplication>

#include <algorithm>
#include <map>
#include <set>


using namespace Novagram::KeepDetail;

namespace Novagram::Ghost {
namespace {

QSet<quint64> &AlwaysRef() {
	static QSet<quint64> set;
	return set;
}

QSet<quint64> &NeverRef() {
	static QSet<quint64> set;
	return set;
}

QSet<quint64> &AccountsAlwaysRef() {
	static QSet<quint64> set;
	return set;
}

QSet<quint64> &AccountsNeverRef() {
	static QSet<quint64> set;
	return set;
}

bool &LoadedRef() {
	static bool loaded = false;
	return loaded;
}

QString ConfigFilePath() {
	return DataFilePath(u"novagram_ghost.json"_q);
}

void Load() {
	if (LoadedRef()) {
		return;
	}
	LoadedRef() = true;
	auto file = QFile(ConfigFilePath());
	if (!file.open(QIODevice::ReadOnly)) {
		return;
	}
	const auto doc = QJsonDocument::fromJson(file.readAll());
	if (!doc.isObject()) {
		return;
	}
	const auto obj = doc.object();
	AlwaysRef() = FromArray(obj.value(u"always"_q).toArray());
	NeverRef() = FromArray(obj.value(u"never"_q).toArray());
	AccountsAlwaysRef() = FromArray(obj.value(u"accounts_always"_q).toArray());
	AccountsNeverRef() = FromArray(obj.value(u"accounts_never"_q).toArray());
}

void Save() {
	QJsonObject obj;
	obj.insert(u"always"_q, ToArray(AlwaysRef()));
	obj.insert(u"never"_q, ToArray(NeverRef()));
	obj.insert(u"accounts_always"_q, ToArray(AccountsAlwaysRef()));
	obj.insert(u"accounts_never"_q, ToArray(AccountsNeverRef()));
	QSaveFile file(ConfigFilePath());
	if (file.open(QIODevice::WriteOnly)) {
		file.write(QJsonDocument(obj).toJson(QJsonDocument::Compact));
		file.commit();
	}
}

} // namespace

bool ShouldGhost(quint64 dialogId, Keep::Scope scope, quint64 accountId) {
	Load();
	if (NeverRef().contains(dialogId)) {
		return false;
	}
	if (AlwaysRef().contains(dialogId)) {
		return true;
	}
	const auto selfId = accountId
		? accountId
		: (Core::App().maybePrimarySession()
			? Core::App().maybePrimarySession()->userId().bare
			: quint64(0));
	if (selfId) {
		if (AccountsNeverRef().contains(selfId)) {
			return false;
		}
		if (AccountsAlwaysRef().contains(selfId)) {
			return true;
		}
	}
	switch (scope) {
	case Keep::Scope::User: return OptionGhostUsers.value();
	case Keep::Scope::Group: return OptionGhostGroups.value();
	case Keep::Scope::Channel: return OptionGhostChannels.value();
	}
	return true;
}

Keep::Mode GetAccountMode(quint64 userId) {
	Load();
	if (AccountsAlwaysRef().contains(userId)) {
		return Keep::Mode::Always;
	}
	if (AccountsNeverRef().contains(userId)) {
		return Keep::Mode::Never;
	}
	return Keep::Mode::Inherit;
}

void SetAccountMode(quint64 userId, Keep::Mode mode) {
	Load();
	AccountsAlwaysRef().remove(userId);
	AccountsNeverRef().remove(userId);
	if (mode == Keep::Mode::Always) {
		AccountsAlwaysRef().insert(userId);
	} else if (mode == Keep::Mode::Never) {
		AccountsNeverRef().insert(userId);
	}
	Save();
}

Keep::Mode GetMode(quint64 dialogId) {
	Load();
	if (AlwaysRef().contains(dialogId)) {
		return Keep::Mode::Always;
	}
	if (NeverRef().contains(dialogId)) {
		return Keep::Mode::Never;
	}
	return Keep::Mode::Inherit;
}

void SetMode(quint64 dialogId, Keep::Mode mode) {
	Load();
	AlwaysRef().remove(dialogId);
	NeverRef().remove(dialogId);
	if (mode == Keep::Mode::Always) {
		AlwaysRef().insert(dialogId);
	} else if (mode == Keep::Mode::Never) {
		NeverRef().insert(dialogId);
	}
	Save();
}

QByteArray ExportJson() {
	Load();
	QJsonObject obj;
	obj.insert(u"always"_q, ToWireArray(AlwaysRef()));
	obj.insert(u"never"_q, ToWireArray(NeverRef()));
	return QJsonDocument(obj).toJson(QJsonDocument::Compact);
}

int MergeJson(const QByteArray &json) {
	Load();
	const auto doc = QJsonDocument::fromJson(json);
	if (!doc.isObject()) {
		return 0;
	}
	const auto obj = doc.object();
	int changed = 0;
	for (const auto id : FromArray(obj.value(u"always"_q).toArray())) {
		if (!NeverRef().contains(id) && !AlwaysRef().contains(id)) {
			AlwaysRef().insert(id);
			++changed;
		}
	}
	for (const auto id : FromArray(obj.value(u"never"_q).toArray())) {
		if (!AlwaysRef().contains(id) && !NeverRef().contains(id)) {
			NeverRef().insert(id);
			++changed;
		}
	}
	if (changed > 0) {
		Save();
	}
	return changed;
}

} // namespace Novagram::Ghost
