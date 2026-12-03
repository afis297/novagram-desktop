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

} // namespace Novagram
