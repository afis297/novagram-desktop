/*
This file is part of Novagram Desktop Client.
*/
#pragma once

class HistoryItem;

namespace Window {
class SessionController;
} // namespace Window

namespace Novagram {

void ShowMessageDetails(
	Window::SessionController *controller,
	HistoryItem *item);

void CopyMessageShot(HistoryItem *item);

void TranslateMessage(
	Window::SessionController *controller,
	const QString &srcText);

} // namespace Novagram
