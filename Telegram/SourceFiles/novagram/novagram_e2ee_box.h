/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "ui/layers/box_content.h"
#include "data/data_peer_id.h"

namespace Main {
class Session;
} // namespace Main

namespace Ui {
class FlatLabel;
class InputField;
class LinkButton;
class VerticalLayout;
} // namespace Ui

namespace Novagram::E2ee {

// The single place where a chat gets paired, checked and forgotten.
void ShowSetupBox(not_null<Main::Session*> session, PeerId peer);

// Entry point for the chat context menu: names the current state in the menu.
[[nodiscard]] QString MenuLabel(
	not_null<Main::Session*> session,
	PeerId peer);

} // namespace Novagram::E2ee
