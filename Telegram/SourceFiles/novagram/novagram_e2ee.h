/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "base/basic_types.h"
#include "data/data_peer_id.h"

#include <QtCore/QByteArray>
#include <QtCore/QString>

#include <vector>

class PeerData;

namespace Main {
class Session;
} // namespace Main

namespace Novagram::E2ee {

// Messages are ordinary Telegram text messages that carry a marker followed by
// the ephemeral X25519 public key, a random AES-GCM nonce and the ciphertext:
//
//     owp_e2ee_v1:<eph_pub>:<nonce>:<ciphertext>
//
// The keys themselves never travel through the network. A pair of users first
// exchange an invitation code out-of-band (QR or copy-paste): it holds the
// initiator's static X25519 public key and a random 32-byte pairing secret. The
// invited side answers with the same kind of code holding only its own static
// public key. After that each message derives a fresh key from
// X25519(ephemeral, peer static), salted with the pairing secret, so a traffic
// dump stays useless without the out-of-band step.
//
// The state lives outside tdata, in a file wrapped with the local storage key,
// so a local passcode protects it and a panic wipe erases it (the passcode
// module owns that hook). Losing the state makes the history unreadable, since
// plaintext is never written into the message cache.

enum class State {
	None,
	Pending,
	Ready,
};

struct AcceptResult {
	enum class Kind {
		Invalid,
		ReplyRequired,
		Ready,
	};

	Kind kind = Kind::Invalid;
	QString reply;
};

// True for a body that looks like an encrypted message of this fork, even if
// it can't be decrypted with the currently known keys.
[[nodiscard]] bool LooksEncrypted(const QString &text);

[[nodiscard]] State PeerState(
	not_null<Main::Session*> session,
	PeerId peer);

[[nodiscard]] bool IsEnabled(
	not_null<Main::Session*> session,
	PeerId peer);

[[nodiscard]] bool IsActive(
	not_null<Main::Session*> session,
	not_null<PeerData*> peer);

[[nodiscard]] bool IsVerified(
	not_null<Main::Session*> session,
	PeerId peer);

void SetVerified(
	not_null<Main::Session*> session,
	PeerId peer,
	bool verified);

void SetEnabled(
	not_null<Main::Session*> session,
	PeerId peer,
	bool enabled);

// True when this side accepted the peer's invitation, so its reply code still
// has to reach the initiator once.
[[nodiscard]] bool IsInvited(
	not_null<Main::Session*> session,
	PeerId peer);

// Creates the state for a new pair and returns the invitation code to transfer
// out-of-band. A ready pair keeps its keys.
[[nodiscard]] QString CreateInvite(
	not_null<Main::Session*> session,
	PeerId peer);

// Accepts either an invitation code of the peer (the reply code is returned) or
// the reply to our own invitation (the pair becomes ready).
[[nodiscard]] AcceptResult AcceptCode(
	not_null<Main::Session*> session,
	PeerId peer,
	const QString &code);

[[nodiscard]] QString ReplyCode(
	not_null<Main::Session*> session,
	PeerId peer);

// Short forms for manual comparison, and the long hex one for a careful check.
[[nodiscard]] QString FingerprintEmoji(
	not_null<Main::Session*> session,
	PeerId peer);
[[nodiscard]] QString FingerprintText(
	not_null<Main::Session*> session,
	PeerId peer);

// Empty on failure, which the caller must treat as "do not send plaintext".
[[nodiscard]] QString Encrypt(
	not_null<Main::Session*> session,
	PeerId peer,
	const QString &text);

// Plaintext for display only. The returned value is never cached in tdata.
// Falls back to a marker line when the keys are gone or the blob is broken.
// |outgoing| must be true only for messages sent by the current account so a
// peer/server cannot reflect our own ciphertext back as an incoming message.
[[nodiscard]] QString DecryptForDisplay(
	not_null<Main::Session*> session,
	PeerId peer,
	const QString &text,
	bool outgoing = false);

void Forget(not_null<Main::Session*> session, PeerId peer);
void ForgetAll();

// Incremented whenever the decrypted-plaintext cache is dropped (keys reset,
// pairing changed), so per-item display caches can be invalidated.
[[nodiscard]] quint64 CacheEpoch();

// Registers the panic wipe. Called once, from a static initializer in the
// translation unit, so a panic can't run before the hook exists.
void Initialize();

} // namespace Novagram::E2ee
