/*
This file is part of Novagram Desktop Client.
*/
#pragma once

#include "base/options.h"

namespace Novagram {

extern base::options::toggle OptionShowPollVotes;
extern base::options::toggle OptionShowForwardsCount;
extern base::options::toggle OptionHidePremium;
extern base::options::toggle OptionHidePremiumStar;
extern base::options::toggle OptionDisableVideoAvatars;
extern base::options::toggle OptionDisableChannelWallpapers;
extern base::options::toggle OptionAllowCopyProtected;
extern base::options::toggle OptionConfirmCalls;
extern base::options::toggle OptionBlockBotWebApps;
extern base::options::toggle OptionBlockBotHtmlWidgets;
extern base::options::toggle OptionSaveDeletedMessages;
extern base::options::toggle OptionSaveEditedMessages;
extern base::options::toggle OptionSaveDeletedUsers;
extern base::options::toggle OptionSaveDeletedGroups;
extern base::options::toggle OptionSaveDeletedChannels;
extern base::options::toggle OptionSaveEditedUsers;
extern base::options::toggle OptionSaveEditedGroups;
extern base::options::toggle OptionSaveEditedChannels;
extern base::options::toggle OptionGhostReadMessages;
extern base::options::toggle OptionGhostReadStories;
extern base::options::toggle OptionGhostTyping;
extern base::options::toggle OptionGhostOnline;
extern base::options::toggle OptionGhostReadOnReply;
extern base::options::toggle OptionGhostUsers;
extern base::options::toggle OptionGhostGroups;
extern base::options::toggle OptionGhostChannels;
extern base::options::toggle OptionLocalPremium;
extern base::options::toggle OptionDeletedGhostIcon;
extern base::options::toggle OptionUnlimitedLocalFolders;
extern base::options::toggle OptionFiltersEnabled;
extern base::options::toggle OptionFiltersInChats;
extern base::options::toggle OptionFiltersCaseInsensitive;
extern base::options::toggle OptionConfirmSticker;
extern base::options::toggle OptionConfirmGif;
extern base::options::toggle OptionPanguOnSend;
extern base::options::toggle OptionPanguOnReceive;

[[nodiscard]] bool IsGhostReadBypassed();
void SetGhostReadBypassed(bool value);

} // namespace Novagram
