/*
This file is part of Novagram Desktop Client.
*/
#include "novagram/novagram_settings_box.h"
#include "novagram/novagram_options.h"
#include "novagram/novagram_theme.h"
#include "novagram/novagram_adblock.h"
#include "novagram/novagram_privacy.h"

#include "base/options.h"
#include "core/application.h"
#include "core/core_settings.h"
#include "lang/lang_keys.h"
#include "lang/lang_instance.h"
#include "ui/layers/generic_box.h"
#include "ui/vertical_list.h"
#include "ui/widgets/checkbox.h"
#include "window/window_session_controller.h"
#include "window/window_controller.h"
#include "window/themes/window_theme.h"
#include "styles/style_layers.h"
#include "styles/style_settings.h"


namespace Novagram {

void NovaGramSettingsBox(
		not_null<Ui::GenericBox*> box,
		not_null<Window::SessionController*> controller) {
	box->setStyle(st::layerBox);
	box->setTitle(rpl::single(u"NovaGram Settings"_q));
	box->setWidth(st::boxWideWidth);

	const auto container = box->verticalLayout();
	const auto isRu = Lang::GetInstance().id().startsWith(u"ru"_q);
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

	// 1. General & Chat Enhancements
	Ui::AddSubsectionTitle(
		container,
		rpl::single(isRu ? u"Чат и интерфейс"_q : u"Chat & Interface"_q));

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
		u"Скрывать Premium звезду и эмодзи-статусы в чате"_q,
		u"Hide Premium star and emoji status in chat"_q);

	addOptionToggle(
		OptionHidePremium,
		u"Скрывать все упоминания Premium в настройках"_q,
		u"Hide Premium mentions in settings"_q);

	addOptionToggle(
		OptionDisableVideoAvatars,
		u"Отключить анимацию видео-аватаров"_q,
		u"Disable animated video avatars"_q);

	addOptionToggle(
		OptionDisableChannelWallpapers,
		u"Отключить пользовательские обои в каналах"_q,
		u"Disable custom channel wallpapers"_q);

	addOptionToggle(
		OptionAllowCopyProtected,
		u"Разрешить копирование и пересылку в защищенных чатах"_q,
		u"Allow copy & forward in protected chats"_q);

	addOptionToggle(
		OptionConfirmCalls,
		u"Подтверждение исходящих звонков"_q,
		u"Confirm outgoing calls"_q);

	addOptionToggle(
		OptionSaveDeletedMessages,
		u"Сохранять удаленные сообщения"_q,
		u"Save deleted messages"_q);

	addOptionToggle(
		OptionSaveEditedMessages,
		u"Сохранять измененные сообщения"_q,
		u"Save edited messages"_q);

	addOptionToggle(
		OptionBlockBotWebApps,
		u"Блокировать Web-виджеты и Mini Apps ботов (Защита RCE/JS)"_q,
		u"Block Bot Web Apps & Widgets (RCE/JS Protection)"_q);

	Ui::AddSkip(container);
	Ui::AddDivider(container);
	Ui::AddSkip(container);

	// Media sizes and smooth scroll are configured in Chat Settings > Stickers & Emoji and in
	// Advanced > Performance. They used to be duplicated here with different steps for the same
	// option id ("gif-size"), so a value set here was misreported by the other screen.



	// 3. Themes & Fonts
	Ui::AddSubsectionTitle(
		container,
		rpl::single(isRu ? u"Темы и шрифты"_q : u"Themes & Fonts"_q));

	if (Novagram::End4Available()) {
		const auto end4Toggle = container->add(
			object_ptr<Ui::Checkbox>(
				container,
				isRu
					? u"Тема по системным цветам (Material You)"_q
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

	Ui::AddSkip(container);
	Ui::AddDivider(container);
	Ui::AddSkip(container);

	// Privacy & protection. Both switches used to live in Advanced > Export, next to nothing related.
	Ui::AddSubsectionTitle(
		container,
		rpl::single(isRu ? u"Приватность и защита"_q : u"Privacy & Protection"_q));

	const auto adblock = container->add(
		object_ptr<Ui::Checkbox>(
			container,
			isRu ? u"Блокировать рекламу и спонсорские каналы"_q : u"Block ads and sponsored channels"_q,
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
				? u"Режим скриншотов (скрывать аватарки, имена и текст)"_q
				: u"Screenshot mode (hide avatars, names and text)"_q,
			Novagram::Privacy::IsScreenshotMode(),
			st::settingsCheckbox),
		st::settingsCheckboxPadding);
	screenshotMode->checkedChanges(
	) | rpl::on_next([=](bool checked) {
		Novagram::Privacy::SetScreenshotMode(checked);
		window->widget()->update();
	}, screenshotMode->lifetime());

	// The app font is chosen in Chat Settings > Font Family, the proxy scanner is in the connection
	// box next to the other network settings, and media sizes live in Chat Settings. Keeping a
	// second copy here meant two controls writing one option with different step values.

	box->addButton(tr::lng_box_ok(), [=] { box->closeBox(); });
}

} // namespace Novagram
