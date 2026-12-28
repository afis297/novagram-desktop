/*
This file is part of Novagram Desktop Client.
*/
#include "novagram/novagram_options.h"

#include "lang/lang_instance.h"

#include <QtCore/QString>
#include <QtCore/QStringList>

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

base::options::toggle OptionGhostUsers({
	.id = "ghost-users",
	.name = "Ghost Mode in private chats",
	.defaultValue = true,
});

base::options::toggle OptionGhostGroups({
	.id = "ghost-groups",
	.name = "Ghost Mode in groups",
	.defaultValue = true,
});

base::options::toggle OptionGhostChannels({
	.id = "ghost-channels",
	.name = "Ghost Mode in channels",
	.defaultValue = true,
});

base::options::toggle OptionLocalPremium({
	.id = "local-premium",
	.name = "Local Telegram Premium",
	.defaultValue = true,
});

base::options::toggle OptionToSWarningAcknowledged({
	.id = "tos-warning-acknowledged",
	.name = "Outside Telegram rules warning acknowledged",
});

base::options::option<QString> OptionLocalEmojiStatus({
	.id = "local-emoji-status",
	.name = "Local Premium emoji status",
	.description = "Document id of the emoji status chosen with Local Premium.",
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

base::options::toggle OptionUnlimitedSavedGifs({
	.id = "unlimited-saved-gifs",
	.name = "Unlimited saved GIFs (local, above Telegram limit)",
	.defaultValue = true,
});

base::options::toggle OptionFiltersEnabled({
	.id = "filters-enabled",
	.name = "Message filters",
});

base::options::toggle OptionFiltersInChats({
	.id = "filters-in-chats",
	.name = "Apply message filters in groups too",
});

base::options::toggle OptionFiltersCaseInsensitive({
	.id = "filters-case-insensitive",
	.name = "Message filters ignore case",
	.defaultValue = true,
});

base::options::toggle OptionConfirmSticker({
	.id = "confirm-sticker",
	.name = "Confirm sending stickers",
});

base::options::toggle OptionConfirmGif({
	.id = "confirm-gif",
	.name = "Confirm sending GIFs",
});

base::options::toggle OptionPanguOnSend({
	.id = "pangu-on-send",
	.name = "Add spaces between CJK and Latin on sending",
});

base::options::toggle OptionPanguOnReceive({
	.id = "pangu-on-receive",
	.name = "Add spaces between CJK and Latin in incoming messages",
});

base::options::toggle OptionShowMessageId({
	.id = "show-message-id",
	.name = "Show message ID in the time label",
});

base::options::toggle OptionShowServiceTime({
	.id = "show-service-time",
	.name = "Show time on service messages",
});

base::options::toggle OptionHideFolderCounters({
	.id = "hide-folder-counters",
	.name = "Hide unread counters on folders",
});

base::options::toggle OptionRemoveMessageTail({
	.id = "remove-message-tail",
	.name = "Remove message bubble tail",
});

base::options::toggle OptionSimpleQuotes({
	.id = "simple-quotes",
	.name = "Simple quote and reply backgrounds",
});

base::options::toggle OptionDisableStories({
	.id = "disable-stories",
	.name = "Disable stories",
});

base::options::option<QString> OptionEditedMark({
	.id = "edited-mark",
	.name = "Custom edited message mark",
	.description = "Empty keeps the stock pencil icon.",
});

base::options::option<QString> OptionDeletedMark({
	.id = "deleted-mark",
	.name = "Custom deleted message mark",
	.description = "Empty keeps the stock trash icon.",
});

base::options::toggle OptionTgWsProxyEnabled({
	.id = "tg-ws-proxy-enabled",
	.name = "Local WebSocket proxy (tg-ws-proxy)",
});

base::options::option<int> OptionTgWsProxyPort({
	.id = "tg-ws-proxy-port",
	.name = "tg-ws-proxy port",
	.defaultValue = 1080,
});

base::options::option<QString> OptionTgWsDcMap({
	.id = "tg-ws-dc-map",
	.name = "tg-ws-proxy DC IP map or domain",
});

base::options::option<QString> OptionEmergencyProxy({
	.id = "emergency-proxy",
	.name = "Emergency proxy",
});

base::options::toggle OptionHideShareButton({
	.id = "hide-share-button",
	.name = "Hide share button on messages",
});

base::options::toggle OptionHideStickerTime({
	.id = "hide-sticker-time",
	.name = "Hide time on stickers",
});

base::options::toggle OptionHideReactions({
	.id = "hide-reactions",
	.name = "Hide reactions on messages",
});

base::options::toggle OptionShowForwardDate({
	.id = "show-forward-date",
	.name = "Show forward date",
});

base::options::toggle OptionOpenLinksWithoutConfirm({
	.id = "open-links-without-confirm",
	.name = "Open links without confirmation",
});

base::options::toggle OptionStripBotLinkParams({
	.id = "strip-bot-link-params",
	.name = "Strip bot link parameters",
});

base::options::toggle OptionAnonymizeFilenames({
	.id = "anonymize-filenames",
	.name = "Anonymize sent filenames",
});

base::options::toggle OptionSendLinksWithoutPreview({
	.id = "send-links-without-preview",
	.name = "Send links without webpage preview",
});

base::options::toggle OptionQuickRepeat({
	.id = "quick-repeat",
	.name = "Quick repeat message action",
});

base::options::toggle OptionGoToFirstMessage({
	.id = "go-to-first-message",
	.name = "Go to first message in chat menu",
	.defaultValue = true,
});

base::options::toggle OptionSkipOwnVoiceAutoplay({
	.id = "skip-own-voice-autoplay",
	.name = "Skip own voice messages on autoplay",
});

base::options::toggle OptionShowIdAndDcInProfile({
	.id = "show-id-and-dc-in-profile",
	.name = "Show ID and DC in profile",
	.defaultValue = true,
});

base::options::toggle OptionShowSecondsInMessages({
	.id = "show-seconds-in-messages",
	.name = "Show seconds in message timestamps",
});

base::options::toggle OptionShowVoiceFileSize({
	.id = "show-voice-file-size",
	.name = "Show voice message file size",
});

base::options::toggle OptionAddCommaAfterMention({
	.id = "add-comma-after-mention",
	.name = "Add comma after @mention",
});

base::options::toggle OptionRevealSpoilersImmediately({
	.id = "reveal-spoilers-immediately",
	.name = "Reveal spoilers immediately",
});

base::options::toggle OptionHideSendAsButton({
	.id = "hide-send-as-button",
	.name = "Hide Send As button",
});

base::options::toggle OptionHideSendGiftButton({
	.id = "hide-send-gift-button",
	.name = "Hide Send Gift button",
});

base::options::toggle OptionDisableGreetingSticker({
	.id = "disable-greeting-sticker",
	.name = "Disable greeting sticker in empty chats",
});

base::options::toggle OptionHideSimilarChannels({
	.id = "hide-similar-channels",
	.name = "Hide similar channels",
});

base::options::toggle OptionDisableNumberRounding({
	.id = "disable-number-rounding",
	.name = "Disable number rounding (12.3K -> 12 345)",
});

base::options::toggle OptionStripExifOnSend({
	.id = "strip-exif-on-send",
	.name = "Strip EXIF/GPS metadata from sent photos",
});

base::options::toggle OptionDisableQuickReaction({
	.id = "disable-quick-reaction",
	.name = "Disable double-click quick reaction",
});

base::options::toggle OptionHidePhoneNumber({
	.id = "hide-phone-number",
	.name = "Hide phone number in profile and menus",
});

base::options::toggle OptionShareWithoutSound({
	.id = "share-without-sound",
	.name = "Share and forward without sound by default",
});

base::options::option<int> OptionBubbleRadius({
	.id = "bubble-radius",
	.name = "Message bubble corner radius (-1 = default)",
	.defaultValue = -1,
});

base::options::option<int> OptionAvatarRadius({
	.id = "avatar-radius",
	.name = "Avatar corner radius percent (100 = circle)",
	.defaultValue = 100,
});

base::options::toggle OptionRecentOnlineDots({
	.id = "recent-online-dots",
	.name = "Show yellow dot for recently online users (3h)",
});

base::options::toggle OptionTrackLastSeenLocally({
	.id = "track-last-seen-locally",
	.name = "Record last seen time locally when users appear online",
});

base::options::toggle OptionDisableCloudDrafts({
	.id = "disable-cloud-drafts",
	.name = "Disable cloud draft synchronization",
});

base::options::toggle OptionDisableGlobalSearch({
	.id = "disable-global-search",
	.name = "Disable global peer search",
});

base::options::toggle OptionOpenAsJson({
	.id = "open-as-json",
	.name = "Show Open as JSON in message context menu",
});

base::options::toggle OptionLocalTranslate({
	.id = "local-translate",
	.name = "Show free client-side Translate in message menu",
	.defaultValue = true,
});

base::options::toggle OptionHideOnlineCounter({
	.id = "hide-online-counter",
	.name = "Hide online members counter in groups",
});

base::options::toggle OptionHideBlockedMessages({
	.id = "hide-blocked-messages",
	.name = "Hide messages from blocked users in groups",
});

base::options::toggle OptionHideSavedTags({
	.id = "hide-saved-tags",
	.name = "Hide tags bar in Saved Messages",
});

base::options::toggle OptionShowOwnAvatarInGroups({
	.id = "show-own-avatar-in-groups",
	.name = "Show own avatar on outgoing messages in groups",
});

base::options::toggle OptionAutoArchiveNonContacts({
	.id = "auto-archive-non-contacts",
	.name = "Auto-archive new incoming chats from non-contacts",
});

base::options::toggle OptionCfProxyEnabled({
	.id = "cf-proxy-enabled",
	.name = "Enable Cloudflare Proxy",
});

base::options::toggle OptionCfProxyHttp2({
	.id = "cf-proxy-http2",
	.name = "Cloudflare Proxy HTTP/2 media multiplexing",
	.defaultValue = true,
});

base::options::toggle OptionCfProxyCustomDomain({
	.id = "cf-proxy-custom-domain",
	.name = "Use custom Cloudflare Proxy domain",
});

base::options::option<QString> OptionCfProxyDomain({
	.id = "cf-proxy-domain",
	.name = "Custom Cloudflare Proxy domain",
});

base::options::toggle OptionCfWorkerEnabled({
	.id = "cf-worker-enabled",
	.name = "Enable Cloudflare Worker domains",
});

base::options::option<QString> OptionCfWorkerDomains({
	.id = "cf-worker-domains",
	.name = "Comma-separated Cloudflare Worker domains",
});

base::options::toggle OptionHideAllChatsTab({
	.id = "hide-all-chats-tab",
	.name = "Hide All Chats folder tab",
});

base::options::toggle OptionHideNews({
	.id = "hide-news",
	.name = "Hide News",
});

base::options::toggle OptionChannelsToChatsFirst({
	.id = "channels-to-chats-first",
	.name = "Add channels to Chats first",
	.description = "Join broadcast channels to Chats instead of News.",
	.defaultValue = true,
});

base::options::toggle OptionBottomFolderTabs({
	.id = "bottom-folder-tabs",
	.name = "Folder tabs at the bottom",
	.description = "Show horizontal folder tabs below the chat list.",
});

base::options::toggle OptionClassicUi({
	.id = "classic-ui",
	.name = "Classic UI (no blur and new effects)",
	.description = "Disable wallpaper blur, ripples and hover animations.",
});

base::options::toggle OptionDisableAnimations({
	.id = "disable-animations",
	.name = "Disable animations (reduce motion)",
	.description = "Make transitions, ripples and hover animations instant.",
});

base::options::toggle OptionSendWithoutFormatting({
	.id = "send-without-formatting",
	.name = "Send messages without text formatting",
});

base::options::toggle OptionNextUnreadShortcut({
	.id = "next-unread-shortcut",
	.name = "Alt+Up/Down jumps to next unread chat",
});

base::options::toggle OptionBoostNetworkSpeed({
	.id = "boost-network-speed",
	.name = "Boost download speed (larger parallel window)",
});

base::options::option<int> OptionVoiceFilterMode({
	.id = "voice-filter-mode",
	.name = "Voice message filter mode (0=Normal..7=Telephone)",
	.defaultValue = 0,
});

base::options::option<int> OptionVoiceTranscribeMode({
	.id = "voice-transcribe-mode",
	.name = "Voice transcription mode (0=Built-in Telegram, 2=Online Whisper API)",
	.defaultValue = 0,
});

base::options::option<QString> OptionSttApiUrl({
	.id = "stt-api-url",
	.name = "Online STT Whisper API endpoint",
	.defaultValue = u"https://api.groq.com/openai/v1/audio/transcriptions"_q,
});

base::options::option<QString> OptionSttApiKey({
	.id = "stt-api-key",
	.name = "Online STT API key",
});

base::options::option<QString> OptionSttModel({
	.id = "stt-model",
	.name = "Online STT model name",
	.defaultValue = u"whisper-large-v3-turbo"_q,
});

base::options::option<int> OptionTranslateProvider({
	.id = "translate-provider",
	.name = "Translator provider (0=Google, 1=DeepL, 2=LLM)",
	.defaultValue = 0,
});

base::options::option<QString> OptionTranslateTargetLang({
	.id = "translate-target-lang",
	.name = "Translator target language",
	.defaultValue = u"ru"_q,
});

base::options::option<QString> OptionTranslateApiUrl({
	.id = "translate-api-url",
	.name = "Translator API URL (DeepL / OpenAI-compatible)",
	.defaultValue = u"https://api.openai.com/v1/chat/completions"_q,
});

base::options::option<QString> OptionTranslateApiKey({
	.id = "translate-api-key",
	.name = "Translator API key",
});

base::options::option<QString> OptionTranslateModel({
	.id = "translate-model",
	.name = "Translator LLM model",
	.defaultValue = u"gpt-4o-mini"_q,
});

base::options::option<QString> OptionTranslatePrompt({
	.id = "translate-prompt",
	.name = "Translator AI system prompt",
	.defaultValue = u"Translate the following message into {lang}. Return only the translation without explanations."_q,
});

base::options::toggle OptionSyncTags({
	.id = "sync-tags",
	.name = "Sync Saved Messages tags",
	.defaultValue = true,
});

base::options::toggle OptionSyncKeep({
	.id = "sync-keep",
	.name = "Sync deleted/edited history & Ghost Mode",
	.defaultValue = true,
});

base::options::toggle OptionSyncSettings({
	.id = "sync-settings",
	.name = "Sync NovaGram settings",
	.defaultValue = true,
});

base::options::toggle OptionSyncAppearance({
	.id = "sync-appearance",
	.name = "Sync theme, radii & local emoji status",
	.defaultValue = true,
});

base::options::option<int> OptionSyncIntervalMinutes({
	.id = "sync-interval-minutes",
	.name = "Auto sync interval in minutes (0 = manual only)",
	.defaultValue = 60,
});

base::options::option<QString> OptionHiddenMessageMenuItems({
	.id = "hidden-message-menu-items",
	.name = "Comma-separated keys of hidden message context menu entries",
});

base::options::option<QString> OptionHiddenChatMenuItems({
	.id = "hidden-chat-menu-items",
	.name = "Comma-separated keys of hidden chat list context menu entries",
});

base::options::option<QString> OptionHiddenMainMenuItems({
	.id = "hidden-main-menu-items",
	.name = "Comma-separated keys of hidden main drawer menu entries",
});

QString EditedMark() {
	return OptionEditedMark.value().trimmed();
}

QString DeletedMark() {
	return OptionDeletedMark.value().trimmed();
}

bool ShowMessageId() {
	return OptionShowMessageId.value();
}

bool ShowServiceTime() {
	return OptionShowServiceTime.value();
}

bool HideFolderCounters() {
	return OptionHideFolderCounters.value();
}

bool RemoveMessageTail() {
	return OptionRemoveMessageTail.value();
}

bool SimpleQuotes() {
	return OptionSimpleQuotes.value();
}

bool DisableStories() {
	return OptionDisableStories.value();
}

bool ClassicUi() {
	return OptionClassicUi.value();
}

bool AnimationsDisabled() {
	return OptionDisableAnimations.value();
}

QString LocalFolderMark() {
	return Lang::GetInstance().id().startsWith(u"ru"_q)
		? u" (локальная)"_q
		: u" (local)"_q;
}

namespace {
bool GhostReadBypassed = false;
} // namespace

bool IsGhostReadBypassed() {
	return GhostReadBypassed;
}

void SetGhostReadBypassed(bool value) {
	GhostReadBypassed = value;
}

namespace {
[[nodiscard]] QStringList HiddenMenuItemsList(const base::options::option<QString> &opt) {
	return opt.value().split(',', Qt::SkipEmptyParts);
}

bool IsMenuItemHidden(const base::options::option<QString> &opt, const QString &key) {
	return !key.isEmpty() && HiddenMenuItemsList(opt).contains(key);
}

void SetMenuItemHidden(base::options::option<QString> &opt, const QString &key, bool hidden) {
	if (key.isEmpty()) {
		return;
	}
	auto items = HiddenMenuItemsList(opt);
	items.removeAll(key);
	if (hidden) {
		items.append(key);
	}
	items.sort();
	opt.set(items.join(','));
}

int HiddenMenuItemsCount(const base::options::option<QString> &opt) {
	auto items = HiddenMenuItemsList(opt);
	items.removeDuplicates();
	return items.size();
}
} // namespace

bool IsMessageMenuItemHidden(const QString &key) {
	return IsMenuItemHidden(OptionHiddenMessageMenuItems, key);
}

void SetMessageMenuItemHidden(const QString &key, bool hidden) {
	SetMenuItemHidden(OptionHiddenMessageMenuItems, key, hidden);
}

int HiddenMessageMenuItemsCount() {
	return HiddenMenuItemsCount(OptionHiddenMessageMenuItems);
}

bool IsChatMenuItemHidden(const QString &key) {
	return IsMenuItemHidden(OptionHiddenChatMenuItems, key);
}

void SetChatMenuItemHidden(const QString &key, bool hidden) {
	SetMenuItemHidden(OptionHiddenChatMenuItems, key, hidden);
}

int HiddenChatMenuItemsCount() {
	return HiddenMenuItemsCount(OptionHiddenChatMenuItems);
}

bool IsMainMenuItemHidden(const QString &key) {
	if (key == u"news"_q) {
		return OptionHideNews.value();
	}
	return IsMenuItemHidden(OptionHiddenMainMenuItems, key);
}

void SetMainMenuItemHidden(const QString &key, bool hidden) {
	if (key == u"news"_q) {
		OptionHideNews.set(hidden);
		return;
	}
	SetMenuItemHidden(OptionHiddenMainMenuItems, key, hidden);
}

int HiddenMainMenuItemsCount() {
	return HiddenMenuItemsCount(OptionHiddenMainMenuItems)
		+ (OptionHideNews.value() ? 1 : 0);
}

} // namespace Novagram
