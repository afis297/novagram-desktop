/*
This file is part of Novagram Desktop Client.
*/
#pragma once

#include <QtCore/QJsonArray>
#include <QtCore/QJsonObject>
#include <QtCore/QJsonValue>
#include <QtCore/QSet>
#include <QtCore/QString>
#include <QtCore/QStringList>

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>

namespace Novagram::KeepDetail {

[[nodiscard]] inline qint64 JsonInt64(const QJsonValue &value) {
	if (value.isString()) {
		return value.toString().toLongLong();
	} else if (value.isDouble()) {
		const auto number = value.toDouble();
		constexpr auto kInt64Limit = 9223372036854775808.0;
		if (!std::isfinite(number)) {
			return 0;
		} else if (number >= kInt64Limit) {
			return std::numeric_limits<qint64>::max();
		} else if (number <= -kInt64Limit) {
			return std::numeric_limits<qint64>::min();
		}
		return qint64(number);
	} else if (value.isBool()) {
		return value.toBool() ? 1 : 0;
	}
	return 0;
}

[[nodiscard]] inline bool IsDigitsOnly(const QString &value) {
	return !value.isEmpty() && std::all_of(value.begin(), value.end(), [](QChar ch) {
		return ch >= u'0' && ch <= u'9';
	});
}

// Per-account local emoji status encoded in OptionLocalEmojiStatus as
// "<userId>:<docId>;..." where docId == 0 records an explicit clear.
// Legacy bare "<docId>" (no ':') is still accepted on read.
[[nodiscard]] inline std::optional<quint64> ParseLocalEmojiStatus(
		const QString &raw,
		quint64 userId) {
	const auto trimmed = raw.trimmed();
	if (trimmed.isEmpty()) {
		return std::nullopt;
	}
	if (!trimmed.contains(':')) {
		if (IsDigitsOnly(trimmed)) {
			bool ok = false;
			const auto id = trimmed.toULongLong(&ok);
			if (ok && id > 0) {
				return id;
			}
		}
		return std::nullopt;
	}
	const auto prefix = QString::number(userId) + u':';
	for (const auto &entry : trimmed.split(';', Qt::SkipEmptyParts)) {
		if (!entry.startsWith(prefix)) {
			continue;
		}
		const auto val = entry.mid(prefix.size()).trimmed();
		if (val.isEmpty() || val == u"0"_q) {
			return 0ULL;
		}
		if (IsDigitsOnly(val)) {
			bool ok = false;
			const auto id = val.toULongLong(&ok);
			if (ok) {
				return id;
			}
		}
		return std::nullopt;
	}
	return std::nullopt;
}

[[nodiscard]] inline QString UpdateLocalEmojiStatus(
		const QString &raw,
		quint64 userId,
		quint64 docId) {
	const auto prefix = QString::number(userId) + u':';
	QStringList out;
	if (raw.contains(':')) {
		for (const auto &entry : raw.split(';', Qt::SkipEmptyParts)) {
			const auto trimmed = entry.trimmed();
			if (!trimmed.isEmpty() && !trimmed.startsWith(prefix)) {
				out.append(trimmed);
			}
		}
	}
	out.append(prefix + QString::number(docId));
	return out.join(';');
}

[[nodiscard]] inline QString ToWirePeerId(quint64 id) {
	const auto shift = id >> 48;
	const auto bare = id & 0xFFFFFFFFFFFFULL;
	if (shift == 2) {
		return QString::number(-1000000000000LL - qint64(bare));
	} else if (shift == 1) {
		return QString::number(-qint64(bare));
	}
	return QString::number(id);
}

[[nodiscard]] inline quint64 FromWireValue(const QJsonValue &value) {
	bool ok = false;
	if (value.isString()) {
		const auto s = value.toString();
		if (s.startsWith('-')) {
			const auto signedId = s.toLongLong(&ok);
			if (ok && signedId < 0) {
				return (signedId <= -1000000000000LL)
					? (quint64(-signedId - 1000000000000LL) | (quint64(2) << 48))
					: (quint64(-signedId) | (quint64(1) << 48));
			}
			return 0;
		}
		const auto id = s.toULongLong(&ok);
		return ok ? id : 0;
	}
	const auto num = value.toDouble();
	if (num < 0) {
		const auto signedId = qint64(num);
		return (signedId <= -1000000000000LL)
			? (quint64(-signedId - 1000000000000LL) | (quint64(2) << 48))
			: (quint64(-signedId) | (quint64(1) << 48));
	}
	return (num > 0) ? quint64(num) : 0;
}

inline QJsonArray ToArray(const QSet<quint64> &set) {
	QJsonArray arr;
	for (const auto id : set) {
		arr.append(QString::number(id));
	}
	return arr;
}

inline QSet<quint64> FromArray(const QJsonArray &arr) {
	QSet<quint64> set;
	for (const auto &value : arr) {
		if (const auto id = FromWireValue(value)) {
			set.insert(id);
		}
	}
	return set;
}

inline QJsonArray ToWireArray(const QSet<quint64> &set) {
	QJsonArray arr;
	for (const auto id : set) {
		arr.append(ToWirePeerId(id));
	}
	return arr;
}

} // namespace Novagram::KeepDetail
