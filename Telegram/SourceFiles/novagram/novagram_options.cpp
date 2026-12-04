/*
This file is part of Novagram Desktop Client.
*/
#include "novagram/novagram_options.h"

namespace Novagram {

base::options::toggle OptionShowPollVotes({
	.id = "show-poll-votes",
	.name = "Show poll results before voting",
});

base::options::toggle OptionShowForwardsCount({
	.id = "show-forwards-count",
	.name = "Show forwards count on messages",
});

base::options::toggle OptionHidePremium({
	.id = "hide-premium",
	.name = "Hide Premium in settings",
});

base::options::toggle OptionHidePremiumStar({
	.id = "hide-premium-star",
	.name = "Hide Premium star in chat",
});

base::options::toggle OptionDisableVideoAvatars({
	.id = "disable-video-avatars",
	.name = "Disable video avatars",
});

base::options::toggle OptionDisableChannelWallpapers({
	.id = "disable-channel-wallpapers",
	.name = "Disable custom channel wallpapers",
});

base::options::toggle OptionAllowCopyProtected({
	.id = "allow-copy-protected",
	.name = "Allow copy & forward in protected chats",
});

base::options::toggle OptionConfirmCalls({
	.id = "confirm-calls",
	.name = "Confirm outgoing calls",
});

base::options::toggle OptionBlockBotWebApps({
	.id = "block-bot-webapps",
	.name = "Block Bot Mini Apps",
});

base::options::toggle OptionBlockBotHtmlWidgets({
	.id = "block-bot-html-widgets",
	.name = "Block Bot HTML Widgets",
});

base::options::toggle OptionSaveDeletedMessages({
	.id = "save-deleted-messages",
	.name = "Save deleted messages",
	.defaultValue = true,
});

base::options::toggle OptionSaveEditedMessages({
	.id = "save-edited-messages",
	.name = "Save edited messages",
	.defaultValue = true,
});

base::options::toggle OptionSaveDeletedUsers({
	.id = "save-deleted-users",
	.name = "Save deleted messages in private chats",
	.defaultValue = true,
});

base::options::toggle OptionSaveDeletedGroups({
	.id = "save-deleted-groups",
	.name = "Save deleted messages in groups",
	.defaultValue = true,
});

base::options::toggle OptionSaveDeletedChannels({
	.id = "save-deleted-channels",
	.name = "Save deleted messages in channels",
	.defaultValue = true,
});

base::options::toggle OptionSaveEditedUsers({
	.id = "save-edited-users",
	.name = "Save edited messages in private chats",
	.defaultValue = true,
});

base::options::toggle OptionSaveEditedGroups({
	.id = "save-edited-groups",
	.name = "Save edited messages in groups",
	.defaultValue = true,
});

base::options::toggle OptionSaveEditedChannels({
	.id = "save-edited-channels",
	.name = "Save edited messages in channels",
	.defaultValue = true,
});

base::options::toggle OptionGhostReadMessages({
	.id = "ghost-read-messages",
	.name = "Ghost Mode: don't send read receipts",
});

base::options::toggle OptionGhostReadStories({
	.id = "ghost-read-stories",
	.name = "Ghost Mode: don't mark stories as viewed",
});

base::options::toggle OptionGhostTyping({
	.id = "ghost-typing",
	.name = "Ghost Mode: hide typing status",
});

base::options::toggle OptionGhostOnline({
	.id = "ghost-online",
	.name = "Ghost Mode: hide online status",
});

base::options::toggle OptionGhostReadOnReply({
	.id = "ghost-read-on-reply",
	.name = "Ghost Mode: mark read on reply",
});

base::options::toggle OptionLocalPremium({
	.id = "local-premium",
	.name = "Local Telegram Premium",
	.defaultValue = true,
});

base::options::toggle OptionDeletedGhostIcon({
	.id = "deleted-ghost-icon",
	.name = "Show ghost icon on deleted accounts",
	.defaultValue = true,
});

base::options::toggle OptionUnlimitedLocalFolders({
	.id = "unlimited-local-folders",
	.name = "Unlimited local folders & pins",
	.defaultValue = true,
});

namespace {
bool GhostReadBypassed = false;
} // namespace

bool IsGhostReadBypassed() {
	return GhostReadBypassed;
}

void SetGhostReadBypassed(bool value) {
	GhostReadBypassed = value;
}

} // namespace Novagram
