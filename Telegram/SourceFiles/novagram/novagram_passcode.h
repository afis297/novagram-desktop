/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "base/basic_types.h"

#include <QtCore/QString>

namespace Novagram {

// Duress codes are typed on the local passcode lock screen instead of the real
// passcode. The codes themselves are never stored: tdata/passlock_<data> holds
// one salted PBKDF2-HMAC-SHA512 derivation per code, readable before the
// passcode-protected storage key is unlocked.
//
// Panic() logs every account out on the server when the storage was already
// unlocked, and drops the local chats, keeping the passcode itself intact, so
// that the real passcode later opens an empty client. MegaPanic() additionally
// drops the passcode and the whole tdata directory.
class PasscodeManager final {
public:
	enum class Kind : uchar {
		None,
		Panic,
		MegaPanic,
	};

	// Which duress code, if any, this input matches. Always takes the same
	// time, whether or not any duress code is set.
	[[nodiscard]] static Kind Verify(const QString &code);

	[[nodiscard]] static bool IsSet(Kind kind);
	[[nodiscard]] static bool CodesSet();

	// An empty code clears that duress code.
	static void SetCode(Kind kind, const QString &code);

	// Forgets both duress codes. They are only meaningful together with a
	// passcode, so the passcode going away takes them with it.
	static void ClearAll();

	// Both erase the whole local storage synchronously, and are meant to run
	// once the lock screen has already answered the entered code.
	static void Panic();
	static void MegaPanic();

	// Panic() or MegaPanic(), whichever the kind names.
	static void Trigger(Kind kind);

	[[nodiscard]] static bool IsPanicked();

};

// Registered by the encryption key storage (PC-02), which keeps its keys
// outside tdata and therefore can not be reached by the lock screen wipe.
void RegisterEncryptionKeysWipe(Fn<void()> wipe);

} // namespace Novagram