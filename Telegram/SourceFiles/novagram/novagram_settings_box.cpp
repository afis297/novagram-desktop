/*
This file is part of Novagram Desktop Client.
*/
#include "novagram/novagram_settings_box.h"
#include "novagram/novagram_options.h"
#include "novagram/novagram_theme.h"
#include "novagram/novagram_adblock.h"
#include "novagram/novagram_keep.h"
#include "novagram/novagram_privacy.h"
#include "novagram/novagram_tags_box.h"
#include "novagram/novagram_filters.h"

#include "base/options.h"
#include "core/application.h"
#include "core/core_settings.h"
#include "lang/lang_keys.h"
#include "lang/lang_instance.h"
#include "settings/settings_common.h"
#include "ui/layers/generic_box.h"
#include "ui/vertical_list.h"
#include "ui/widgets/checkbox.h"
#include "ui/widgets/continuous_sliders.h"
#include "ui/widgets/labels.h"
#include "ui/widgets/scroll_area.h"
#include "window/window_session_controller.h"
#include "window/window_controller.h"
#include "window/themes/window_theme.h"
#include "styles/style_layers.h"
#include "styles/style_settings.h"


namespace Novagram {

void NovaGramSettingsBox(
		not_null<Ui::GenericBox*> box,
		not_null<Window::SessionController*> controller) {
	const auto isRu = Lang::GetInstance().id().startsWith(u"ru"_q);
	box->setStyle(st::layerBox);
	box->setTitle(rpl::single(isRu ? u"Настройки NovaGram"_q : u"NovaGram Settings"_q));
	box->setWidth(st::boxWideWidth);

	const auto container = box->verticalLayout();
	const auto window = &controller->window();

	const auto addOptionToggle = [&](
			base::options::toggle &opt,
			const QString &titleRu,
			const QString &titleEn) {
		const auto cb = container->add(
			object_ptr<Ui::Checkbox>(
				container,
				isRu ? titleRu : titleEn,
				opt.value(),
				st::settingsCheckbox),
			st::settingsCheckboxPadding);
		cb->checkedChanges(
		) | rpl::on_next([&opt](bool checked) {
			opt.set(checked);
			Core::App().saveSettingsDelayed();
		}, cb->lifetime());
		return cb;
	};

	// 1. Chat & Media
	Ui::AddSubsectionTitle(
		container,
		rpl::single(isRu ? u"Чат и медиа"_q : u"Chat & Media"_q));

	addOptionToggle(
		OptionShowPollVotes,
		u"Показывать голоса в опросах до ответа"_q,
		u"Show poll results before voting"_q);

	addOptionToggle(
		OptionShowForwardsCount,
		u"Показывать число пересылок сообщений"_q,
		u"Show message forwards count"_q);

	addOptionToggle(
		OptionHidePremiumStar,
		u"Скрывать Premium и эмодзи-статусы"_q,
		u"Hide Premium star and emoji status"_q);

	addOptionToggle(
		OptionHidePremium,
		u"Скрывать Premium в настройках"_q,
		u"Hide Premium mentions in settings"_q);

	addOptionToggle(
		OptionDisableVideoAvatars,
		u"Отключить анимацию видео-аватаров"_q,
		u"Disable animated video avatars"_q);

	addOptionToggle(
		OptionDisableChannelWallpapers,
		u"Отключить обои в каналах"_q,
		u"Disable custom channel wallpapers"_q);

	addOptionToggle(
		OptionAllowCopyProtected,
		u"Копирование в защищённых чатах"_q,
		u"Allow copy in protected chats"_q);

	addOptionToggle(
		OptionLocalPremium,
		u"Локальный Telegram Premium"_q,
		u"Local Telegram Premium"_q);

	addOptionToggle(
		OptionDeletedGhostIcon,
		u"Призрак у удалённых аккаунтов"_q,
		u"Ghost icon on deleted accounts"_q);

	addOptionToggle(
		OptionUnlimitedLocalFolders,
		u"Локальные папки без лимитов"_q,
		u"Unlimited local folders & pins"_q);

	Ui::AddSkip(container);
	Ui::AddDivider(container);
	Ui::AddSkip(container);

	// 2. Scrolling
	Ui::AddSubsectionTitle(
		container,
		rpl::single(isRu ? u"Прокрутка"_q : u"Scrolling"_q));

	const auto addBaseOptionToggle = [&](
			const char optionId[],
			const QString &titleRu,
			const QString &titleEn) {
		auto &opt = base::options::lookup<bool>(optionId);
		const auto cb = container->add(
			object_ptr<Ui::Checkbox>(
				container,
				isRu ? titleRu : titleEn,
				opt.value(),
				st::settingsCheckbox),
			st::settingsCheckboxPadding);
		cb->checkedChanges(
		) | rpl::on_next([optionId](bool checked) {
			base::options::lookup<bool>(optionId).set(checked);
			Core::App().saveSettingsDelayed();
		}, cb->lifetime());
	};

	addBaseOptionToggle(
		Ui::kOptionSmoothScroll,
		u"Плавный скролл колёсиком мыши"_q,
		u"Smooth mouse wheel scrolling"_q);

	addBaseOptionToggle(
		Ui::kOptionSmoothScrollJuicy,
		u"Повышенная плавность"_q,
		u"Extra smooth scrolling"_q);

	{
		auto &stepOpt = base::options::lookup<int>(Ui::kOptionSmoothScrollStepPercent);
		const auto initialPercent = std::clamp(
			stepOpt.value() > 0
				? stepOpt.value()
				: (base::options::lookup<bool>(Ui::kOptionSmoothScrollFast).value() ? 30 : 0),
			0,
			500);

		container->add(
			object_ptr<Ui::FlatLabel>(
				container,
				isRu ? u"Увеличение шага скролла"_q : u"Scroll step boost"_q,
				st::defaultFlatLabel),
			st::settingsCheckboxPadding);

		auto sliderWithLabel = Settings::MakeSliderWithLabel(
			container,
			st::settingsScale,
			st::settingsScaleLabel,
			st::normalFont->spacew * 2,
			st::settingsScaleLabel.style.font->width("+500%"),
			true);
		container->add(
			std::move(sliderWithLabel.widget),
			st::settingsBigScalePadding);

		const auto slider = sliderWithLabel.slider;
		const auto label = sliderWithLabel.label;
		const auto updateLabel = [=](int percent) {
			label->setText(u"+%1%"_q.arg(percent));
		};
		updateLabel(initialPercent);

		slider->setPseudoDiscrete(
			51,
			[](int index) { return index * 10; },
			initialPercent,
			[=](int percent) {
				updateLabel(percent);
				base::options::lookup<int>(Ui::kOptionSmoothScrollStepPercent).set(percent);
				base::options::lookup<bool>(Ui::kOptionSmoothScrollFast).set(false);
				Core::App().saveSettingsDelayed();
			});
	}

	Ui::AddSkip(container);
	Ui::AddDivider(container);
	Ui::AddSkip(container);

	// 3. Security & Privacy
	Ui::AddSubsectionTitle(
		container,
		rpl::single(isRu ? u"Безопасность и приватность"_q : u"Security & Privacy"_q));

	addOptionToggle(
		OptionSaveDeletedMessages,
		u"Сохранять удалённые сообщения"_q,
		u"Save deleted messages"_q);

	addOptionToggle(
		OptionSaveEditedMessages,
		u"Сохранять изменённые сообщения"_q,
		u"Save edited messages"_q);

	const auto keepConfig = container->add(
		object_ptr<Ui::SettingsButton>(
			container,
			rpl::single(isRu
				? u"Настройки по типам чатов"_q
				: u"Settings per chat type"_q),
			st::settingsButtonNoIcon));
	keepConfig->setClickedCallback([=] {
		Novagram::Keep::ShowConfigBox(controller);
	});

	addOptionToggle(
		OptionGhostReadMessages,
		u"Призрак: не читать сообщения"_q,
		u"Ghost: don't read messages"_q);

	addOptionToggle(
		OptionGhostReadStories,
		u"Призрак: не читать истории"_q,
		u"Ghost: don't read stories"_q);

	addOptionToggle(
		OptionGhostTyping,
		u"Призрак: скрывать «печатает»"_q,
		u"Ghost: hide typing status"_q);

	addOptionToggle(
		OptionGhostOnline,
		u"Призрак: скрывать статус «в сети»"_q,
		u"Ghost: hide online status"_q);

	addOptionToggle(
		OptionGhostReadOnReply,
		u"Призрак: читать при ответе"_q,
		u"Ghost: mark read on reply"_q);

	addOptionToggle(
		OptionGhostUsers,
		u"Призрак в личных чатах"_q,
		u"Ghost Mode in private chats"_q);

	addOptionToggle(
		OptionGhostGroups,
		u"Призрак в группах"_q,
		u"Ghost Mode in groups"_q);

	addOptionToggle(
		OptionGhostChannels,
		u"Призрак в каналах"_q,
		u"Ghost Mode in channels"_q);

	addOptionToggle(
		OptionConfirmCalls,
		u"Подтверждение исходящих звонков"_q,
		u"Confirm outgoing calls"_q);

	addOptionToggle(
		OptionConfirmSticker,
		u"Подтверждение отправки стикеров"_q,
		u"Confirm sending stickers"_q);

	addOptionToggle(
		OptionConfirmGif,
		u"Подтверждение отправки GIF"_q,
		u"Confirm sending GIFs"_q);

	addOptionToggle(
		OptionPanguOnSend,
		u"Пробелы между иероглифами и латиницей при отправке"_q,
		u"Space between CJK and Latin on sending"_q);

	addOptionToggle(
		OptionPanguOnReceive,
		u"Пробелы в полученных сообщениях"_q,
		u"Space between CJK and Latin in incoming"_q);

	addOptionToggle(
		OptionBlockBotWebApps,
		u"Блокировать Mini Apps ботов"_q,
		u"Block Bot Mini Apps"_q);

	addOptionToggle(
		OptionBlockBotHtmlWidgets,
		u"Блокировать Web-виджеты ботов"_q,
		u"Block Bot HTML Widgets"_q);

	const auto adblock = container->add(
		object_ptr<Ui::Checkbox>(
			container,
			isRu ? u"Блокировать рекламу и промо"_q : u"Block ads and sponsored channels"_q,
			Novagram::AdBlock::IsEnabled(),
			st::settingsCheckbox),
		st::settingsCheckboxPadding);
	adblock->checkedChanges(
	) | rpl::on_next([](bool checked) {
		Novagram::AdBlock::SetEnabled(checked);
	}, adblock->lifetime());

	const auto screenshotMode = container->add(
		object_ptr<Ui::Checkbox>(
			container,
			isRu
				? u"Режим скриншотов (скрывать чат)"_q
				: u"Screenshot mode (hide chat)"_q,
			Novagram::Privacy::IsScreenshotMode(),
			st::settingsCheckbox),
		st::settingsCheckboxPadding);
	screenshotMode->checkedChanges(
	) | rpl::on_next([=](bool checked) {
		Novagram::Privacy::SetScreenshotMode(checked);
		window->widget()->update();
	}, screenshotMode->lifetime());

	Ui::AddSkip(container);
	Ui::AddDivider(container);
	Ui::AddSkip(container);

	Ui::AddSkip(container);
	Ui::AddDivider(container);
	Ui::AddSkip(container);

	// 4. Message filters
	Ui::AddSubsectionTitle(
		container,
		rpl::single(isRu ? u"Фильтры сообщений"_q : u"Message filters"_q));

	addOptionToggle(
		OptionFiltersEnabled,
		u"Скрывать сообщения по шаблонам"_q,
		u"Hide messages by pattern"_q);

	addOptionToggle(
		OptionFiltersInChats,
		u"Применять и в группах"_q,
		u"Apply in groups too"_q);

	addOptionToggle(
		OptionFiltersCaseInsensitive,
		u"Не учитывать регистр"_q,
		u"Ignore case"_q);

	{
		const auto count = Novagram::Filters::PatternsCount();
		const auto editFilters = container->add(
			object_ptr<Ui::SettingsButton>(
				container,
				rpl::single(isRu
					? u"Шаблоны (%1)"_q.arg(count)
					: u"Patterns (%1)"_q.arg(count)),
				st::settingsButtonNoIcon));
		editFilters->setClickedCallback([=] {
			Novagram::Filters::ShowPatternsBox(controller);
		});
	}

	Ui::AddSkip(container);
	Ui::AddDivider(container);
	Ui::AddSkip(container);

	// 5. Themes & Fonts
	Ui::AddSubsectionTitle(
		container,
		rpl::single(isRu ? u"Темы и шрифты"_q : u"Themes & Fonts"_q));

	if (Novagram::End4Available()) {
		const auto end4Toggle = container->add(
			object_ptr<Ui::Checkbox>(
				container,
				isRu
					? u"Системная тема (Material You)"_q
					: u"System colour theme (Material You)"_q,
				Novagram::End4SyncEnabled(),
				st::settingsCheckbox),
			st::settingsCheckboxPadding);
		end4Toggle->checkedChanges(
		) | rpl::on_next([=](bool checked) {
			Novagram::SetEnd4SyncEnabled(checked);
			if (checked) {
				Novagram::GenerateAndApplyEnd4Theme();
			} else if (Window::Theme::IsNightMode()) {
				Window::Theme::ApplyDefaultWithPath(Window::Theme::NightThemePath());
				Window::Theme::KeepApplied();
			} else {
				Window::Theme::ApplyDefaultWithPath(u":/gui/day-blue.tdesktop-theme"_q);
				Window::Theme::KeepApplied();
			}
		}, end4Toggle->lifetime());
	}

	const auto darkToggle = container->add(
		object_ptr<Ui::Checkbox>(
			container,
			tr::lng_settings_novagram_theme(tr::now),
			Novagram::NightThemeApplied(),
			st::settingsCheckbox),
		st::settingsCheckboxPadding);
	darkToggle->checkedChanges(
	) | rpl::on_next([=](bool checked) {
		if (checked == Novagram::NightThemeApplied()) {
			return;
		}
		const auto applyPath = [=](const QString &path, bool night) {
			if (Window::Theme::IsNightMode() == night) {
				Window::Theme::ApplyDefaultWithPath(path);
				Window::Theme::KeepApplied();
			} else {
				Window::Theme::ToggleNightModeWithConfirmation(window, [=] {
					Window::Theme::ToggleNightMode(path);
					Window::Theme::KeepApplied();
				});
			}
		};
		if (checked) {
			applyPath(Novagram::NightThemePath(), true);
		} else if (Window::Theme::IsNightMode()) {
			applyPath(Window::Theme::NightThemePath(), true);
		} else {
			applyPath(u":/gui/day-blue.tdesktop-theme"_q, false);
		}
	}, darkToggle->lifetime());

	const auto blackGreenToggle = container->add(
		object_ptr<Ui::Checkbox>(
			container,
			isRu
				? u"Чёрно-зелёная тема"_q
				: u"Black and green theme"_q,
			Novagram::BlackGreenThemeApplied(),
			st::settingsCheckbox),
		st::settingsCheckboxPadding);
	blackGreenToggle->checkedChanges(
	) | rpl::on_next([=](bool checked) {
		if (checked == Novagram::BlackGreenThemeApplied()) {
			return;
		}
		const auto applyPath = [=](const QString &path, bool night) {
			if (Window::Theme::IsNightMode() == night) {
				Window::Theme::ApplyDefaultWithPath(path);
				Window::Theme::KeepApplied();
			} else {
				Window::Theme::ToggleNightModeWithConfirmation(window, [=] {
					Window::Theme::ToggleNightMode(path);
					Window::Theme::KeepApplied();
				});
			}
		};
		if (checked) {
			applyPath(Novagram::BlackGreenThemePath(), true);
		} else if (Window::Theme::IsNightMode()) {
			applyPath(Window::Theme::NightThemePath(), true);
		} else {
			applyPath(u":/gui/day-blue.tdesktop-theme"_q, false);
		}
	}, blackGreenToggle->lifetime());

	box->addButton(
		rpl::single(isRu ? u"Синхронизация с телефоном"_q : u"Sync with phone"_q),
		[=] { Novagram::Tags::ShowTagsBox(controller); });
	box->addButton(tr::lng_box_ok(), [=] { box->closeBox(); });
}

} // namespace Novagram
