/*
This file is part of Novagram Desktop Client.
*/
#pragma once

#include <QtCore/QString>

namespace Novagram::Pangu {

// Pangu spacing, ported from Nagram (ws.vinta.pangu): inserts a space between
// CJK characters and Latin letters, digits, symbols, quotes and brackets, so
// mixed Chinese/Japanese/Korean and English text stays readable.
//
// Like the original, URLs are cut out first and left untouched, otherwise
// "https://example.com/路径" would be broken into a non-working link.

[[nodiscard]] QString Spacing(const QString &text);

} // namespace Novagram::Pangu
