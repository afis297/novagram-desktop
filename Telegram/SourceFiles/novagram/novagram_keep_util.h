/*
This file is part of Novagram Desktop Client.
*/
#pragma once

#include <QtCore/QJsonArray>
#include <QtCore/QJsonObject>
#include <QtCore/QJsonValue>
#include <QtCore/QSet>
#include <QtCore/QString>

namespace Novagram::KeepDetail {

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
