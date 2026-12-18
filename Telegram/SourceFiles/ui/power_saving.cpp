/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "ui/power_saving.h"

namespace PowerSaving {
namespace {

Flags Data/* = {}*/;
rpl::event_stream<> Events;
bool AllForced/* = false*/;
bool AnimationsForced/* = false*/;

void UpdateAnimationsDisabled() {
	anim::SetDisabled(AnimationsForced || On(kAnimations));
}

} // namespace

void Set(Flags flags) {
	if (const auto diff = Data ^ flags) {
		Data = flags;
		if (!AllForced) {
			if (diff & kAnimations) {
				UpdateAnimationsDisabled();
			}
			Events.fire({});
		}
	}
}

Flags Current() {
	return Data;
}

void SetForceAll(bool force) {
	if (AllForced == force) {
		return;
	}
	AllForced = force;
	if (const auto diff = Data ^ kAll) {
		if (diff & kAnimations) {
			UpdateAnimationsDisabled();
		}
		Events.fire({});
	}
}

bool ForceAll() {
	return AllForced;
}

void SetForceAnimationsDisabled(bool disabled) {
	if (AnimationsForced == disabled) {
		return;
	}
	AnimationsForced = disabled;
	UpdateAnimationsDisabled();
	Events.fire({});
}

bool ForceAnimationsDisabled() {
	return AnimationsForced;
}

rpl::producer<> Changes() {
	return Events.events();
}

} // namespace PowerSaving
