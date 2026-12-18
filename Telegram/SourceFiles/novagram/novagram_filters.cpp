/*
This file is part of Novagram Desktop Client.
*/
#include "novagram/novagram_filters.h"

#include "novagram/novagram_options.h"
#include "novagram/novagram_paths.h"

#include "data/data_peer.h"
#include "data/data_session.h"
#include "history/history_item.h"
#include "history/history.h"
#include "main/main_session.h"

#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QRegularExpression>
#include <QtCore/QSaveFile>

#include <unordered_map>
#include <vector>

namespace Novagram::Filters {
namespace {

// Filtering runs once per item on every list rebuild, so the work per item
// has to stay tiny: two flag checks and one hash lookup in the common case.
// The verdict is cached until the message changes, which is what Observe()
// below watches for.
constexpr auto kMaxCachedVerdicts = 50000;

struct Key {
	const Data::Session *owner = nullptr;
	FullMsgId id;

	friend bool operator==(const Key &, const Key &) = default;
};

struct KeyHash {
	[[nodiscard]] size_t operator()(const Key &value) const {
		const auto owner = std::hash<const void*>{}(value.owner);
		const auto id = std::hash<FullMsgId>{}(value.id);
		return owner ^ (id * 0x9e3779b97f4a7c15ULL);
	}
};

struct State {
	QStringList patterns;
	std::vector<QRegularExpression> compiled;
	std::unordered_map<Key, bool, KeyHash> cache;
	std::unordered_map<const Data::Session*, rpl::lifetime> observed;
	rpl::event_stream<> updates;

	// Mirrors of the base::options values. Reading an option goes through a
	// string lookup, far too slow to repeat for every single message.
	bool enabled = false;
	bool inChats = false;

	bool loaded = false;
};

[[nodiscard]] State &Current() {
	static auto result = State();
	return result;
}

[[nodiscard]] QString FilePath() {
	return DataFilePath(u"novagram_filters.json"_q);
}

void RefreshFlags(State &state) {
	state.enabled = OptionFiltersEnabled.value();
	state.inChats = OptionFiltersInChats.value();
}

void WriteToDisk(State &state) {
	auto root = QJsonObject();
	root.insert(u"patterns"_q, QJsonArray::fromStringList(state.patterns));
	const auto path = FilePath();
	QDir().mkpath(QFileInfo(path).absolutePath());
	auto file = QSaveFile(path);
	if (!file.open(QIODevice::WriteOnly)) {
		return;
	}
	file.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
	file.commit();
}

void Compile(State &state) {
	state.compiled.clear();
	state.compiled.reserve(state.patterns.size());
	auto options = QRegularExpression::PatternOptions(
		QRegularExpression::NoPatternOption);
	if (OptionFiltersCaseInsensitive.value()) {
		options |= QRegularExpression::CaseInsensitiveOption;
	}
	for (const auto &pattern : state.patterns) {
		if (pattern.trimmed().isEmpty() || pattern.size() > 512) {
			continue;
		}
		auto expression = QRegularExpression(pattern, options);
		// A broken expression must not take the whole chat down, it is just
		// skipped until the user fixes it.
		if (expression.isValid()) {
			state.compiled.push_back(std::move(expression));
		}
	}
	state.cache.clear();
}

void Forget(State &state, Key key) {
	if (!state.cache.empty()) {
		state.cache.erase(key);
	}
}

} // namespace

void Load() {
	auto &state = Current();
	if (state.loaded) {
		return;
	}
	state.loaded = true;

	auto file = QFile(FilePath());
	if (file.open(QIODevice::ReadOnly)) {
		const auto doc = QJsonDocument::fromJson(file.readAll());
		if (doc.isObject()) {
			for (const auto &entry : doc.object().value(u"patterns"_q).toArray()) {
				const auto value = entry.toString();
				if (!value.isEmpty()) {
					state.patterns.append(value);
				}
			}
		}
	}
	RefreshFlags(state);
	Compile(state);
}

void Save() {
	Load();
	WriteToDisk(Current());
}

QStringList Patterns() {
	Load();
	return Current().patterns;
}

int PatternsCount() {
	Load();
	return int(Current().patterns.size());
}

void SetPatterns(const QStringList &patterns) {
	Load();
	auto &state = Current();
	state.patterns = patterns;
	state.patterns.removeAll(QString());
	Compile(state);
	WriteToDisk(state);
	state.updates.fire({});
}

void Rebuild() {
	Load();
	auto &state = Current();
	RefreshFlags(state);
	Compile(state);
	state.updates.fire({});
}

void Observe(not_null<Data::Session*> data) {
	auto &state = Current();
	const auto key = data.get();
	if (state.observed.contains(key)) {
		return;
	}
	auto &lifetime = state.observed[key];
	data->session().lifetime().add([key] {
		auto &st = Current();
		st.observed.erase(key);
		for (auto it = st.cache.begin(); it != st.cache.end();) {
			if (it->first.owner == key) {
				it = st.cache.erase(it);
			} else {
				++it;
			}
		}
	});
	// Edited messages may start or stop matching, so their cached verdict is
	// dropped instead of being trusted until restart.
	data->itemDataChanges(
	) | rpl::on_next([key](not_null<HistoryItem*> item) {
		Forget(Current(), Key{ key, item->fullId() });
	}, lifetime);

	data->itemRemoved(
	) | rpl::on_next([key](not_null<const HistoryItem*> item) {
		Forget(Current(), Key{ key, item->fullId() });
	}, lifetime);
}

int CachedVerdicts() {
	return int(Current().cache.size());
}

rpl::producer<> Updates() {
	return Current().updates.events();
}

bool IsEnabled() {
	Load();
	return Current().enabled;
}

void SetEnabled(bool value) {
	OptionFiltersEnabled.set(value);
	Rebuild();
}

bool IsEnabledInChats() {
	Load();
	return Current().inChats;
}

void SetEnabledInChats(bool value) {
	OptionFiltersInChats.set(value);
	Rebuild();
}

bool IsCaseInsensitive() {
	return OptionFiltersCaseInsensitive.value();
}

void SetCaseInsensitive(bool value) {
	OptionFiltersCaseInsensitive.set(value);
	Rebuild();
}

bool AppliesTo(not_null<PeerData*> peer) {
	Load();
	const auto &state = Current();
	if (!state.enabled) {
		return false;
	}
	// AyuGram only filters channels unless the user asks for chats as well;
	// private conversations are never touched so a filter cannot silently
	// swallow a personal dialogue.
	if (peer->isBroadcast()) {
		return true;
	}
	return state.inChats && (peer->isChat() || peer->isMegagroup());
}

bool Matches(not_null<HistoryItem*> item) {
	Load();
	const auto &state = Current();
	if (state.compiled.empty()) {
		return false;
	}
	// Own messages are never filtered, otherwise a user cannot see what they
	// posted in a channel they moderate.
	if (item->out()) {
		return false;
	}
	// originalText() returns a reference: binding by const& avoids a deep
	// QString copy for every message on every list rebuild.
	const auto &text = item->originalText().text;
	if (text.isEmpty()) {
		return false;
	}
	for (const auto &expression : state.compiled) {
		// NoMatchOption skips capture bookkeeping we never read.
		const auto match = expression.match(
			text,
			0,
			QRegularExpression::NormalMatch,
			QRegularExpression::NoMatchOption);
		if (match.hasMatch()) {
			return true;
		}
	}
	return false;
}

bool ShouldHide(not_null<HistoryItem*> item) {
	auto &state = Current();
	if (!state.loaded) {
		Load();
	}
	if (!state.enabled || state.compiled.empty()) {
		return false;
	}
	const auto peer = item->history()->peer;
	if (!peer->isBroadcast()
		&& !(state.inChats && (peer->isChat() || peer->isMegagroup()))) {
		return false;
	}

	const auto key = Key{ &peer->owner(), item->fullId() };
	if (const auto i = state.cache.find(key); i != state.cache.end()) {
		return i->second;
	}
	const auto result = Matches(item);
	if (state.cache.size() >= kMaxCachedVerdicts) {
		state.cache.clear();
	}
	state.cache.emplace(key, result);
	return result;
}

} // namespace Novagram::Filters
