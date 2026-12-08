/*
This file is part of Novagram Desktop Client.
*/
#pragma once

#include <rpl/producer.h>

#include <QtCore/QString>
#include <QtCore/QStringList>

class PeerData;
class HistoryItem;

namespace Data {
class Session;
} // namespace Data

namespace Window {
class SessionController;
} // namespace Window

namespace Novagram::Filters {

// Message filters, ported from AyuGram: a list of regular expressions that
// hide matching messages from the chat view instead of deleting them.
//
// Unlike AyuGram this keeps the patterns in a plain JSON file next to the
// other Novagram state and matches with QRegularExpression, so no extra
// dependency (ICU, sqlite_orm) is pulled into the build.

// Bumped whenever the pattern list changes, so open lists rebuild their views.
[[nodiscard]] rpl::producer<> Updates();

void Load();
void Save();

[[nodiscard]] QStringList Patterns();

// Cheaper than
// Patterns().size() when only the number is shown in a label.
[[nodiscard]] int PatternsCount();

void SetPatterns(const QStringList &patterns);

// Recompiles the cached expressions. Called on load and after SetPatterns.
void Rebuild();

[[nodiscard]] bool IsEnabled();
void SetEnabled(bool value);

// When off, filters apply to channels only.
[[nodiscard]] bool IsEnabledInChats();
void SetEnabledInChats(bool value);

[[nodiscard]] bool IsCaseInsensitive();
void SetCaseInsensitive(bool value);

// Whether this particular message matches any pattern.
[[nodiscard]] bool Matches(not_null<HistoryItem*> item);

// Whether this chat is subject to filtering at all.
[[nodiscard]] bool AppliesTo(not_null<PeerData*> peer);

// Convenience for the view layer: matches() && appliesTo(chat).
// Caches the verdict per message; see Observe().
[[nodiscard]] bool ShouldHide(not_null<HistoryItem*> item);

// Subscribes once per session so edited or removed messages drop their
// cached verdict. Safely called many times.
void Observe(not_null<Data::Session*> data);

// Exposed for debugging and tests.
[[nodiscard]] int CachedVerdicts();

void ShowPatternsBox(Window::SessionController *controller);

} // namespace Novagram::Filters
