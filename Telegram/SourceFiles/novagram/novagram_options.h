/*
This file is part of Novagram Desktop Client.
*/
#pragma once

#include "base/options.h"

#include <QtCore/QString>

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
extern base::options::toggle OptionToSWarningAcknowledged;
extern base::options::option<QString> OptionLocalEmojiStatus;
extern base::options::toggle OptionDeletedGhostIcon;
extern base::options::toggle OptionUnlimitedLocalFolders;
extern base::options::toggle OptionUnlimitedSavedGifs;
extern base::options::toggle OptionFiltersEnabled;
extern base::options::toggle OptionFiltersInChats;
extern base::options::toggle OptionFiltersCaseInsensitive;
extern base::options::toggle OptionConfirmSticker;
extern base::options::toggle OptionConfirmGif;
extern base::options::toggle OptionPanguOnSend;
extern base::options::toggle OptionPanguOnReceive;
extern base::options::toggle OptionShowMessageId;
extern base::options::toggle OptionShowServiceTime;
extern base::options::toggle OptionHideFolderCounters;
extern base::options::toggle OptionRemoveMessageTail;
extern base::options::toggle OptionSimpleQuotes;
extern base::options::toggle OptionDisableStories;
extern base::options::option<QString> OptionEditedMark;
extern base::options::option<QString> OptionDeletedMark;
extern base::options::option<QString> OptionHiddenMessageMenuItems;
extern base::options::option<QString> OptionHiddenChatMenuItems;
extern base::options::option<QString> OptionHiddenMainMenuItems;
extern base::options::toggle OptionTgWsProxyEnabled;
extern base::options::option<int> OptionTgWsProxyPort;
extern base::options::option<QString> OptionTgWsDcMap;
extern base::options::option<QString> OptionEmergencyProxy;
extern base::options::toggle OptionHideShareButton;
extern base::options::toggle OptionHideStickerTime;
extern base::options::toggle OptionHideReactions;
extern base::options::toggle OptionShowForwardDate;
extern base::options::toggle OptionOpenLinksWithoutConfirm;
extern base::options::toggle OptionStripBotLinkParams;
extern base::options::toggle OptionAnonymizeFilenames;
extern base::options::toggle OptionSendLinksWithoutPreview;
extern base::options::toggle OptionQuickRepeat;
extern base::options::toggle OptionGoToFirstMessage;
extern base::options::toggle OptionSkipOwnVoiceAutoplay;
extern base::options::toggle OptionShowIdAndDcInProfile;
extern base::options::toggle OptionShowSecondsInMessages;
extern base::options::toggle OptionShowVoiceFileSize;
extern base::options::toggle OptionAddCommaAfterMention;
extern base::options::toggle OptionRevealSpoilersImmediately;
extern base::options::toggle OptionHideSendAsButton;
extern base::options::toggle OptionHideSendGiftButton;
extern base::options::toggle OptionDisableGreetingSticker;
extern base::options::toggle OptionHideSimilarChannels;
extern base::options::toggle OptionDisableNumberRounding;
extern base::options::toggle OptionStripExifOnSend;
extern base::options::toggle OptionDisableQuickReaction;
extern base::options::toggle OptionHidePhoneNumber;
extern base::options::toggle OptionShareWithoutSound;
extern base::options::option<int> OptionBubbleRadius;
extern base::options::option<int> OptionAvatarRadius;
extern base::options::toggle OptionRecentOnlineDots;
extern base::options::toggle OptionTrackLastSeenLocally;
extern base::options::toggle OptionDisableCloudDrafts;
extern base::options::toggle OptionDisableGlobalSearch;
extern base::options::toggle OptionOpenAsJson;
extern base::options::toggle OptionLocalTranslate;
extern base::options::toggle OptionHideOnlineCounter;
extern base::options::toggle OptionHideBlockedMessages;
extern base::options::toggle OptionHideSavedTags;
extern base::options::toggle OptionShowOwnAvatarInGroups;
extern base::options::toggle OptionAutoArchiveNonContacts;
extern base::options::toggle OptionCfProxyEnabled;
extern base::options::toggle OptionCfProxyHttp2;
extern base::options::toggle OptionCfProxyCustomDomain;
extern base::options::option<QString> OptionCfProxyDomain;
extern base::options::toggle OptionCfWorkerEnabled;
extern base::options::option<QString> OptionCfWorkerDomains;
extern base::options::toggle OptionHideAllChatsTab;
extern base::options::toggle OptionHideNews;
extern base::options::toggle OptionChannelsToChatsFirst;
extern base::options::toggle OptionBottomFolderTabs;
extern base::options::toggle OptionClassicUi;
extern base::options::toggle OptionDisableAnimations;
extern base::options::toggle OptionSendWithoutFormatting;
extern base::options::toggle OptionNextUnreadShortcut;
extern base::options::toggle OptionBoostNetworkSpeed;
extern base::options::option<int> OptionVoiceFilterMode;
extern base::options::option<int> OptionVoiceTranscribeMode;
extern base::options::option<QString> OptionSttApiUrl;
extern base::options::option<QString> OptionSttApiKey;
extern base::options::option<QString> OptionSttModel;
extern base::options::option<int> OptionTranslateProvider;
extern base::options::option<QString> OptionTranslateTargetLang;
extern base::options::option<QString> OptionTranslateApiUrl;
extern base::options::option<QString> OptionTranslateApiKey;
extern base::options::option<QString> OptionTranslateModel;
extern base::options::option<QString> OptionTranslatePrompt;
extern base::options::toggle OptionSyncTags;
extern base::options::toggle OptionSyncKeep;
extern base::options::toggle OptionSyncSettings;
extern base::options::toggle OptionSyncAppearance;
extern base::options::option<int> OptionSyncIntervalMinutes;

[[nodiscard]] QString EditedMark();
[[nodiscard]] QString DeletedMark();
[[nodiscard]] bool ShowMessageId();
[[nodiscard]] bool ShowServiceTime();
[[nodiscard]] bool HideFolderCounters();
[[nodiscard]] bool RemoveMessageTail();
[[nodiscard]] bool SimpleQuotes();
[[nodiscard]] bool DisableStories();
[[nodiscard]] bool ClassicUi();
[[nodiscard]] bool AnimationsDisabled();
[[nodiscard]] QString LocalFolderMark();

[[nodiscard]] bool IsGhostReadBypassed();
void SetGhostReadBypassed(bool value);

[[nodiscard]] bool IsMessageMenuItemHidden(const QString &key);
void SetMessageMenuItemHidden(const QString &key, bool hidden);
[[nodiscard]] int HiddenMessageMenuItemsCount();

[[nodiscard]] bool IsChatMenuItemHidden(const QString &key);
void SetChatMenuItemHidden(const QString &key, bool hidden);
[[nodiscard]] int HiddenChatMenuItemsCount();

[[nodiscard]] bool IsMainMenuItemHidden(const QString &key);
void SetMainMenuItemHidden(const QString &key, bool hidden);
[[nodiscard]] int HiddenMainMenuItemsCount();

} // namespace Novagram
