/*
This file is part of Novagram Desktop Client.
*/
#include "novagram/novagram_pangu.h"

#include "base/options.h"
#include "novagram/novagram_options.h"

#include <QtCore/QRegularExpression>
#include <QtCore/QStringList>

namespace Novagram::Pangu {
namespace {

base::options::toggle OptionZalgoFilter({
	.id = "zalgo-filter",
	.name = "Zalgo filter",
	.description = "Limits consecutive combining diacritic marks in incoming messages.",
});

[[nodiscard]] bool IsCombiningMark(QChar ch) {
	const auto cat = ch.category();
	return (cat == QChar::Mark_NonSpacing)
		|| (cat == QChar::Mark_SpacingCombining)
		|| (cat == QChar::Mark_Enclosing);
}

[[nodiscard]] QString StripZalgo(const QString &text) {
	constexpr auto kMaxMarksPerChar = 2;
	QString out;
	out.reserve(text.size());
	int marks = 0;
	bool changed = false;
	for (const auto ch : text) {
		if (IsCombiningMark(ch)) {
			if (marks < kMaxMarksPerChar) {
				out.append(ch);
				++marks;
			} else {
				changed = true;
			}
		} else {
			marks = 0;
			out.append(ch);
		}
	}
	return changed ? out : text;
}

// The CJK character classes the original spells out as \p{InHiragana} and
// friends. Qt understands the script names, which cover the same range and
// stay readable.
const auto kCjk = u"[\\p{Hiragana}\\p{Katakana}\\p{Bopomofo}"
	"\\p{Han}]"_q;

const auto kAns = u"[a-z0-9`~!$%^&*\\-_+=|\\\\;:,.\\/?]"_q;
const auto kAnsNoPunct = u"[a-z0-9`~@$%^&*\\-_+=|\\\\/]"_q;

[[nodiscard]] QRegularExpression Rx(const QString &pattern) {
	return QRegularExpression(
		pattern,
		QRegularExpression::CaseInsensitiveOption);
}

[[nodiscard]] QString Replace(const QString &text, const QRegularExpression &rx,
		const QString &replacement) {
	return QString(text).replace(rx, replacement);
}

} // namespace

QString Spacing(const QString &text) {
	if (text.isEmpty()) {
		return text;
	}
	const auto cleaned = OptionZalgoFilter.value() ? StripZalgo(text) : text;
	if (!OptionPanguOnReceive.value() && !OptionPanguOnSend.value()) {
		return cleaned;
	}
	// Fast path: nothing to do unless there is at least one CJK character.
	static const auto hasCjk = QRegularExpression(kCjk);
	if (!hasCjk.match(cleaned).hasMatch()) {
		return cleaned;
	}

	static const auto cjkAns = Rx(u"(" + kCjk + ")(" + kAnsNoPunct + ")"_q);
	static const auto ansCjk = Rx(u"(" + kAns + ")(" + kCjk + ")"_q);
	static const auto cjkQuote = Rx(u"(" + kCjk + ")([\"'])"_q);
	static const auto quoteCjk = Rx(u"([\"'])(" + kCjk + ")"_q);
	static const auto fixQuote = Rx(u"([\"'])(\\s*)(.+?)(\\s*)([\"'])"_q);
	static const auto cjkBracketCjk = Rx(
		u"(" + kCjk + ")([\\({\\[]+(.*?)[\\)}\\]]+)(" + kCjk + ")"_q);
	static const auto cjkBracket = Rx(u"(" + kCjk + ")([\\(\\){}\\[\\]<>])"_q);
	static const auto bracketCjk = Rx(u"([\\(\\){}\\[\\]<>])(" + kCjk + ")"_q);
	static const auto fixBracket = Rx(u"([(\\({\\[)]+)(\\s*)(.+?)(\\s*)([\\)}\\]]+)"_q);
	static const auto cjkHash = Rx(u"(" + kCjk + ")(#(\\S+))"_q);
	static const auto hashCjk = Rx(u"((\\S+)#)(" + kCjk + ")"_q);
	// Split the text into URL and non-URL runs and only space the latter.
	auto parts = QStringList();
	auto plain = QString();
	if (!cleaned.contains(u"://"_q)) {
		plain = cleaned;
	} else {
		auto offset = 0;
		auto from = 0;
		while ((offset = cleaned.indexOf(u"://"_q, from)) >= 0) {
			// Walk left to the start of the word holding the scheme.
			auto start = offset;
			while (start > 0 && !cleaned.at(start - 1).isSpace()) {
				--start;
			}
			// Walk right to the end of the address.
			auto end = offset + 3;
			while (end < cleaned.size() && !cleaned.at(end).isSpace()) {
				++end;
			}
			if (start > from) {
				parts.append(cleaned.mid(from, start - from));
			}
			parts.append(QString()); // marks the URL slot
			parts.append(cleaned.mid(start, end - start));
			from = end;
		}
		if (from < cleaned.size()) {
			parts.append(cleaned.mid(from));
		}
	}

	const auto cook = [](QString result) {
		result = Replace(result, cjkQuote, u"\\1 \\2"_q);
		result = Replace(result, quoteCjk, u"\\1 \\2"_q);
		result = Replace(result, fixQuote, u"\\1\\3\\5"_q);

		const auto before = result;
		const auto brackets = Replace(
			result,
			cjkBracketCjk,
			u"\\1 \\2 \\4"_q);
		result = brackets;
		if (before == brackets) {
			result = Replace(result, cjkBracket, u"\\1 \\2"_q);
			result = Replace(result, bracketCjk, u"\\1 \\2"_q);
		}
		result = Replace(result, fixBracket, u"\\1\\3\\5"_q);

		result = Replace(result, cjkHash, u"\\1 \\2"_q);
		result = Replace(result, hashCjk, u"\\1 \\3"_q);
		result = Replace(result, cjkAns, u"\\1 \\2"_q);
		result = Replace(result, ansCjk, u"\\1 \\2"_q);
		return result;
	};

	if (parts.isEmpty()) {
		return cook(plain);
	}

	// parts alternate plain / marker / url. A marker is an empty string right
	// before a URL, so index parity tells them apart reliably.
	auto result = QString();
	auto nextIsUrl = false;
	for (const auto &part : parts) {
		if (nextIsUrl) {
			result += part;
			nextIsUrl = false;
		} else if (part.isEmpty()) {
			nextIsUrl = true;
		} else {
			result += cook(part);
		}
	}
	return result;
}

} // namespace Novagram::Pangu
