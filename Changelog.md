# Changelog

Кратко: что и зачем изменили. Новое сверху. Одна строка на изменение, без воды.

## [Unreleased]

## 2027-01-01 — `v7.5.4.5`

- Стабильный релиз на базе Telegram Desktop `v7.5.4`, объединяющий проверенную тестовую сборку `v7.5.4.5t` (полный пакет фиксов аудита безопасности, E2EE, мультиаккаунта, panic-режима, `tg-ws-proxy`, серверов, истории и UI), а также добавление отдельного workflow сборки под Windows x64 (`.github/workflows/novagram-windows.yml`).

## 2026-12-31 — `v7.5.4.5t` (prerelease)

- Улучшен экран «Удалённые сообщения» / «История правок» (`novagram/novagram_history_ui.cpp`): поиск доступен и в истории правок, добавлена кнопка «Копировать всё» (с учётом поиска), подтверждение очистки удалённых, понятные пустые состояния с подсказками и пометка «Удалено» в заголовках; текущая версия скрывается, если не подходит под поиск.
- Ещё фиксы Desktop (2, локально не собиралось — каталог `out` отсутствует):
  - `history/view/history_view_list_widget.cpp`: открытый чат перестраивается при изменении шаблонов фильтрации (`Filters::Updates()`).
  - `novagram/novagram_edit_history.cpp`: слияние ревизий дедуплицируется по всем существующим ревизиям сообщения и учитывает `entities`/`mediaKind`/`mediaTitle`/`mimeType`.
  - `novagram/novagram_deleted.cpp`: восстановленные удалённые сообщения сохраняют reply-заголовок, `grouped_id` и `post_author`; сохранение медиа увеличено до 100 МБ и окно ожидания загрузки — до 10 минут.
  - `boxes/novagram_add_server_box.*`: `mainDcId` по умолчанию 0 (авто), проверка порта 1..65535 и DC 0..5, ошибка при отказе сохранения, временные файлы иконок удаляются после сохранения/закрытия.
  - `novagram/novagram_settings_box.cpp`: счётчик шаблонов фильтрации обновляется сразу после редактирования.
- Ещё фиксы Desktop (локально не собиралось — каталог `out` отсутствует):
  - `novagram/novagram_e2ee.cpp`: приём приглашения при уже существующей записи (pending/ready) отклоняется — встречные приглашения больше не перезаписывают ключи и не ломают пару.
  - `novagram/novagram_edit_history.cpp`: версии медиа-сообщений с пустой подписью сохраняются (проверка содержимого учитывает `mediaType`/`mediaKind`/`mediaTitle`/`entities`/размеры/длительность).
  - `novagram/novagram_theme.cpp`: watcher'ы End4/Noctalia запускаются, даже если файлы палитры ещё не созданы (следят за ближайшим существующим каталогом), синхронизация темы подхватывает их при появлении.
  - `novagram/novagram_settings_box.cpp`: устаревший ответ проверки обновлений игнорируется (счётчик поколений), повторный запуск обновления из переоткрытых настроек блокируется общим флагом.
  - `novagram/novagram_tags.cpp`: частые неудачные попытки авторизации LAN-sync не пишут лог на диск и не шлют уведомления чаще раза в 5 с.
  - `novagram/novagram_tgws.cpp`: встроенный tg-ws-proxy не применяется и не авто-включается, если выбран self-hosted сервер (трафик больше не уводится в Telegram).
- Дополнительные фиксы Desktop (локально не собиралось — каталог `out` отсутствует):
  - `history/history_item.*`: кэш расшифровки E2EE сбрасывается по исходному шифртексту, правка сообщения больше не показывает старый текст.
  - `history/history_widget.cpp`, `history/view/history_view_chat_section.cpp`, `history/view/history_view_scheduled_section.cpp`: `OptionPanguOnSend` и `OptionSendWithoutFormatting` теперь работают в современном чате и запланированных сообщениях; Pangu пропускается при наличии тегов/entities, чтобы не сдвигать форматирование.
  - `novagram/novagram_filters_box.cpp`: невалидные regex и строки >512 символов отклоняются с ошибкой, а не сохраняются молча.
  - `novagram/novagram_scanner.cpp`: ручные прокси (`source == 0`) не удаляются автоочисткой даже как невалидные; дедупликация учитывает тип, secret/пароль и web-путь.
- Аудит безопасности и стабильности (Desktop):
  - `novagram/novagram_e2ee.*`, `api/api_sending.cpp`, `api/api_editing.cpp`, `apiwrap.cpp`, `storage/localimageloader.cpp`: исправлен баг `Seal`/`Open` при пустом тексте (`written` после AAD), `LoadOnce` переведён на карантин повреждённого файла вместо вечного read-only, синхронное сохранение своих E2EE-ключей без лимита 4096; добавлен helper `E2ee::IsActive`, шифрование подписей в `SendMedia`/музыке/альбомах, блокировка пересылки и inline-ботов в E2EE-чате, `report(false)` при ошибке шифрования.
  - `novagram/novagram_passcode.*`, `window/window_lock_widgets.cpp`: после ввода Panic/MegaPanic выставляется `IsPanicked()` (обычный passcode больше не открывает сессии из RAM) и процесс завершается через 400 мс (после окна для `auth.logOut`).
  - `novagram/novagram_keep.h`, `novagram/novagram_history_ui.cpp`, `window/window_peer_menu.cpp`, `core/application.cpp`: `topicId = -1` по умолчанию (исправлен пустой список/очистка сохранённых удалённых для обычных чатов), передача `_accountId` в `MarkLocalDeleted`, вызов `Deleted::Apply` для всех аккаунтов.
  - `data/data_session.cpp`, `data/data_histories.cpp`, `data/data_chat_filters.cpp`, `novagram/novagram_ghost.cpp`, `api/api_send_progress.cpp`, `data/data_replies_list.cpp`, `apiwrap.cpp`: изоляция мультиаккаунта для deleted/tombstones/ghost/локальных папок (`novagram_local_folders_<accountId>.json` с fallback на старый файл).
  - `history/view/history_view_context_menu.cpp`: устранён use-after-free в пунктах контекстного меню (переход на `FullMsgId` + `crl::guard`).
  - `novagram/novagram_tgws.*`: `Start()` возвращает `bool` со сбросом порта при ошибке, `ApplyProxyToTelegram(true)` не меняет прокси при неудаче старта, усилена проверка SOCKS5 greeting (защита от `0x05` в случайном MTProto init), убран принудительный fallback на `kws*.web.telegram.org` при наличии пользовательских кандидатов.
  - `novagram/novagram_servers.cpp`: `ServerFromStoredSelection` не перезаписывает актуальные host/port старыми значениями; `UpdateCustomServer` и `RefreshServersInfo` проверяют совпадение адреса и не переносят старое лого при смене host/port.
  - `history/history_widget.*`, `novagram/novagram_confirm.cpp`, `novagram/novagram_tags_box.cpp`: устранён бесконечный цикл подтверждения стикеров/GIF (`confirmed`), `Confirm::Ask` закрывает диалог при подтверждении, защита от пустого QR в `RenderQr`, сохранение черновика при ошибке E2EE-отправки.
  - `.github/workflows/novagram-release.yml`: добавлены `persist-credentials: false`, проверка совпадения тега с `Telegram/build/version`, все `uses:` закреплены по полным commit SHA, `publish-release` вынесен в отдельный job.
  - `novagram/novagram_history.cpp`, `novagram/novagram_deleted.cpp`, `novagram/novagram_scanner.cpp`, `novagram/novagram_theme.cpp`, `novagram/novagram_settings_box.cpp`, `data/data_stories.cpp`: защита живых медиа в `PruneDeletedMediaDir` (и перенос вызова после `UpdateDeletedMediaPath`), исправлен `MergeJson` через `SnapshotHasContent`, DNS-проверка SSRF в сканере с `QHostInfo::lookupHost` и отменой, `KeepApplied()` и Day-ветка в `ApplySyncThemeName`, валидация `OptionEmergencyProxy` до сохранения, вырезание секретов при экспорте настроек в буфер, блокировка `stories.incrementStoryViews` при `OptionGhostReadStories`.
- `data/data_premium_limits.cpp`: лимиты длины сообщения (`messageLengthCurrent`) и подписи (`captionLengthCurrent`) теперь проверяют реальный серверный флаг `UserDataFlag::Premium`, а не локальный `OptionLocalPremium` — длинные сообщения снова корректно режутся по 4096 символов вместо отклонения сервером (`MESSAGE_TOO_LONG`).

## 2026-12-29 — `v7.5.4.4`

- Стабильный релиз на базе Telegram Desktop `v7.5.4`, объединяющий проверенные тестовые сборки `v7.5.4.1t`–`v7.5.4.4t`: встроенный апдейтер с нижней кнопкой и скрытием, фикс краша и пустой вкладки настроек NovaGram, переработанный WSOLA-фильтр голоса, `TinyASR`/Groq STT, фикс «Сначала добавлять каналы в чаты», регистрация `tg://`/`tonsite://`, сохранение `-workdir` при самообновлении AppImage и порты фиксов OwpenGram.

## 2026-12-28 — `v7.5.4.4t` (prerelease)

- `history/view/controls/history_view_channel_bar.cpp`: учтена настройка `OptionChannelsToChatsFirst` («Сначала добавлять каналы в чаты») в нижней кнопке канала — вместо `+ ДОБАВИТЬ В НОВОСТИ` показывается `ПРИСОЕДИНИТЬСЯ` и канал добавляется сразу в чаты.
- `novagram/novagram_updater.*`, `dialogs/dialogs_widget.cpp`: скрытие нижней кнопки обновления по долгому нажатию (550 мс) или ПКМ до следующего тега; при перезапуске AppImage после самообновления теперь явно передаётся `-workdir <cWorkingDir()>`, чтобы не открывалось второе окно по `tg://`.
- `.github/workflows/novagram-release.yml`: добавлены `%U`, `Terminal=false`, `MimeType=x-scheme-handler/tg;x-scheme-handler/tonsite;` и `Keywords` в `.desktop` внутри AppImage.
- `novagram/novagram_settings_box.cpp`: создание первой вкладки «Основные» перенесено в `showEvent` после `relayout()` с явным `_page->show()` (фикс пустого окна при открытии настроек); убран дубль «Режим скриншотов» (остался в боковом меню); уточнены подписи «Точка недавнего онлайна» и «Перевод сообщений без Premium» (Google / DeepL / LLM онлайн).
- `README.md`, `README-RU.md`, `FEATURES.md`: синхронизирован полный список функций с `docs/FUNCTION_MAP.md` (добавлены E2EE, Panic-коды, WSOLA, `TinyASR` + Groq/Whisper, перевод, сканер прокси, пользовательские серверы).
- Перенесены фиксы OwpenGram: открытие `owpg://addserver` на холодном старте без аккаунтов (`application.*`, `mainwindow.cpp`), кэширование списка/выбранного сервера при переключении аккаунтов (`novagram_servers.cpp`, `storage_account.*`), отключение фоновых проверок скрытого экрана выбора сервера (`intro_server_select.cpp`).

## 2026-12-28 — `v7.5.4.3t` (prerelease)

- `novagram/novagram_voice_filter.*`: переработан DSP фильтров голоса — WSOLA питч-шифтер с корреляционным выравниванием фазы, 2-полюсный Butterworth HPF/LPF, плавный шумодав, единичный лимитер, формантный EQ и фазовая диффузия (All-Pass), добавлены режимы `Студийный` и `Радио` (итого 9 режимов).
- `history/view/controls/history_view_voice_record_bar.*`: живая диктовка `TinyASR` больше не запускается автоматически при фиксации записи на замочек (кроме чатов с запретом голосовых) — открывается и закрывается кнопкой `Текст`.
- `settings/sections/settings_main.cpp`, `novagram/novagram_settings_box.cpp`, `api/api_transcribes.*`, `settings/sections/settings_dictation.cpp`: добавлен прямой пункт «Расшифровка» (`TinyASR`), удалена дублирующая обёртка `transcribeOffline()` (из кастомного STT оставлен только онлайн API Groq / Whisper); Groq больше не перехватывает `TinyASR` при пустом ключе или после выбора режима в настройках Telegram.
- `.github/workflows/novagram-release.yml`: `ccache` привязан к `ENV_TAG` с прогревом на `main`.

## 2026-12-28 — `v7.5.4.2t` (prerelease)

- `novagram/novagram_settings_box.cpp`: фикс use-after-free SIGSEGV при закрытии настроек NovaGram (`RealChatPreview` переведён с фиксированных `MsgId` на `nextNonHistoryEntryId()` и пропущен при `buildSearchCatalog()`).

## 2026-12-27 — `v7.5.4.1t` (prerelease)

- Слияние с апстримом **Telegram Desktop `v7.5.4`**; в `dialogs/dialogs_widget.cpp` нативная нижняя кнопка обновления подключена к `Novagram::Updater` с автопроверкой (через 5 с и каждые 6 ч).
- `boxes/about_box.cpp`: убран устаревший суффикс `_O7`.

## 2026-12-27 — `v7.5.2.2t` (prerelease)

- `window/window_main_menu.cpp`: исправлена ссылка `NovaGram Desktop` в футере бокового меню (`desktop.telegram.org` → `afis297/novagram-desktop`).

## 2026-12-25 — числовые версии и настройки новостей

- `novagram/novagram_updater.cpp`: сравнение версий `<upstream>.<N>[t]` по числовым частям, хвостовая `t` (тест) младше стабильной сборки того же номера; убрана логика `-ngN`.
- `novagram/novagram_options.h/.cpp`, `novagram/novagram_settings_box.cpp`, `api/api_news_feed.cpp`: тумблеры «Сначала добавлять каналы в чаты» (по умолчанию вкл.) и «Скрыть «Новости»»; скрытие убирает пункт Newsfeed через `NewsAvailableValue`.
- `window/window_session_controller.cpp`, `info/profile/*`, `iv/iv_instance.cpp`: вступление в вещательный канал по ссылке/профилю/IV идёт в чаты, пока включён `OptionChannelsToChatsFirst`; явные кнопки «Добавить в новости» не затронуты.
- `Resources/qrc/telegram/telegram.qrc`, `Resources/Novagram/icons/logo_qr_novagram.png`: в центре QR-кода входа теперь актуальный логотип NovaGram вместо старого «>».
- `lang.strings`, `novagram/novagram_servers.cpp`, `qrc/telegram/telegram.qrc`: унаследованный тестовый сервер `152.89.254.50:2398` подписан «OwpenGram (тест)» с логотипом OwpenGram, чтобы не выдавать его за сервер NovaGram.
- `novagram/novagram_settings_box.cpp`: исправлен SIGSEGV при смене темы в настройках — `RealChatPreview` больше не пересоздаёт `HistoryView::Element` внутри `BackgroundUpdate`, а перекрашивает `ChatStyle` на месте.
- `novagram/novagram_theme.cpp`: подписи вертикальных вкладок папок (`sideBarTextFg`/`sideBarTextFgActive`) в темах NovaGram теперь цвета `s.fg` (для NovaGold — тёплый `#fff8dc`); `Telegram/lib_ui` `side_bar_button.cpp`: цвет цифр бейджа подбирается по контрасту с фоном (тёмный/светлый), чтобы не читались чёрным на тёмно-золотом.
- `novagram/novagram_tags.cpp`: sync-сервер при занятом порту 24545 подбирает следующий свободный порт (до 16 попыток) и отдаёт его в QR/строке подключения — раньше вторая копия NovaGram показывала QR с чужим портом и телефон получал 403.
- `data/data_emoji_statuses.cpp`: выбор эмодзи-статуса при включённом локальном Premium сохраняется в `OptionLocalEmojiStatus` и через LAN-синк уезжает на телефон, без запроса к серверу Telegram (`403 PREMIUM_ACCOUNT_REQUIRED`).

## 2026-12-19 — настройки NovaGram и раздел «Вне правил Telegram»

- `novagram/novagram_settings_box.cpp`, `novagram/novagram_options.h/.cpp`: окно настроек переделано в сайдбар с поиском и отдельными страницами; ToS-рискованные функции (ghost, сохранение удалённых/правок, правила чатов, копирование protected, AdBlock, локальный Premium) вынесены на страницу «Вне правил Telegram» с заметкой о рисках и одноразовым предупреждением при первом входе (флаг `OptionToSWarningAcknowledged`, отмена возвращает на прежнюю страницу).
- `novagram/novagram_settings_box.cpp`: страница «Чат и медиа» группирует настройки вокруг живого превью чата на нативном `HistoryView::Element`; убраны пустой футер и лишние разделители, поправлена прокрутка.
- `history/history_view_context_menu.cpp`, `novagram/novagram_ghost.cpp`, `novagram/novagram_pangu.cpp`, `novagram/novagram_keep.h`: в меню чата/профиля добавлено подменю исключений keep/ghost и правило ghost на аккаунт, добавлены Zalgo-фильтр и ответы на удалённые, расширен выбор SVG-иконок приложения.
- `novagram/novagram_settings_box.cpp` и синхронизация: экспорт/импорт настроек не переносит чувствительные и прокси-ключи, но включает AdBlock и режим скриншотов; `data/data_premium_limits.cpp`, `data/stickers/data_stickers.cpp`: лимит локальных сохранённых GIF и избранных стикеров поднят до 10 000.

## 2026-12-18 — доверие и версия сборки

- `CMakeLists.txt`, `Telegram/CMakeLists.txt`, `novagram/novagram_build_info.h/.cpp`: в бинарник вшиваются git-коммит, признак изменённого дерева и время сборки (UTC, с поддержкой `SOURCE_DATE_EPOCH`); `BuildInfo` отдаёт версию, путь к исполняемому файлу, SHA-256 файла и текстовый отчёт о сборке.
- `novagram_settings_box.cpp`: в «Синхронизация и бэкап» добавлен раздел «Доверие и версия» с окном проверки: версия, коммит, время сборки, путь, кнопки «Проверить SHA-256 файла» и «Скопировать отчёт о сборке».

## 2026-12-18 — правила сохранения для топиков и фикс краша отправки GIF

- `novagram/novagram_keep.h/.cpp`: per-chat/per-topic правила `KeepDeleted`/`KeepEdited` (`dialogId:topicId`) с приоритетом топик → чат → глобальный переключатель; отдельные always/off-наборы для удалённых и правок, синхронизация по `/api/keep` и экспорт/импорт JSON поддерживают topic-наборы (старые данные совместимы).
- `data/data_session.cpp`, `window/window_peer_menu.cpp`: удаление/правка сообщений и меню «Сохранение сообщений» учитывают `topicRootId()` открытого топика; в окне настроек показаны topic-исключения с возможностью сброса.
- `novagram/novagram_confirm.cpp`: `MakePreview` создаёт `Ui::RpWidget` через типизированный `QWidget* nullptr` — раньше `nullptr` выбирал пустой `object_ptr`, `raw` был null и отправка GIF/стикеров падала в `QWidget::setFixedSize` (SIGSEGV).

## 2026-12-17 — паритет функций: загрузки, папки, Stories, ИИ, Classic UI

- `ui/controls/download_bar.cpp/.h`: в нижней панели загрузок показываются скорость и оставшееся время (ETA) вместе с прогрессом; `data/data_download_manager.h/.cpp`: `clearCompleted()` очищает историю завершённых загрузок без удаления файлов; `info/downloads/info_downloads_widget.cpp`: в меню панели «Загрузки» добавлены «Очистить историю» и отмена активных загрузок, история завершённых по-прежнему хранится в аккаунте.
- `novagram/novagram_settings_box.cpp`: в «Основные» добавлены «Вкладки папок внизу» и переход в менеджер загрузок, в «Вид и прокрутка» — переключатели «Классический интерфейс» и «Отключить новые анимации», уточнены описания Stories/ИИ и поисковые ключи.
- `novagram/novagram_options.h/.cpp`, `novagram/novagram_tags.cpp`: новые опции `bottom-folder-tabs`, `classic-ui`, `disable-animations`; в экспорт/импорт настроек и синк добавлены `hideAiButton`, `disableStories`, `classicUi`, `disableAnimations`, `bottomFolderTabs`.
- `dialogs/dialogs_widget.cpp`, `window/window_session_controller.cpp`: вкладки папок можно перенести вниз под список чатов; «Скрыть All Chats» и Stories применяются на лету, «Все чаты» скрываются и в горизонтальной полосе вкладок.
- `ui/widgets/chat_filters_tabs_strip.cpp`, `window/window_filters_menu.cpp`: локальные папки (id ≥ 1000) помечаются «(локальная)», скрытие All Chats учитывается при перетаскивании/сортировке в обеих панелях вкладок.
- `novagram/novagram_options.cpp`, `window/themes/window_theme.cpp`, `ui/power_saving.cpp/.h`, `core/application.cpp`: Classic UI/«меньше движения» отключают размытие обоев и через штатный `anim::SetDisabled` делают переходы/ripple/hover мгновенными; цвета NovaGold/NovaAmber не меняются.
- `dialogs/dialogs_row.cpp`, `dialogs/dialogs_inner_widget_accessibility.cpp`, `info/profile/info_profile_top_bar*.cpp`, `window/window_peer_menu.cpp`, `boxes/peer_list_controllers.cpp`: Stories-обводки, кнопки добавления/архива/черновиков, клики по аватарам и озвучка скрываются и защищены от открытия при отключённых Stories.
- `ui/controls/compose_ai_button_factory.cpp`, `history/history_widget.cpp`, `history/view/controls/history_view_compose_controls.cpp`: скрытие кнопок ИИ применяется сразу в поле ввода и подписях, без перезапуска.

## 2026-12-17 — аудит качества (ponytail)

- История/удалённые: безопасный парсинг JSON-полей и сущностей, проверка путей архива, удаление медиа при очистке/удалении, атомарная запись через `QSaveFile`, защита от затирания локального снимка старым sync, удаление orphan-файлов и мёртвого кода.
- Превью удалённых: асинхронная загрузка с лимитом размера, дебаунс поиска, проверка существования файла перед открытием; `RecentOnlineDotColor` защищена от невалидных цветов и всегда контрастна.

## 2026-12-17 — индикатор «недавно онлайн» контрастнее во всех темах

- `novagram_theme.h/.cpp`: добавлена `RecentOnlineDotColor(onlineColor, background)` — цвет точки «недавно онлайн» (до 3 часов) вычисляется от акцента темы со сдвигом оттенка и проверкой контраста с фоном и отличия от обычной онлайн-точки; в NovaGold/NovaAmber вместо янтарного, сливавшегося с акцентом, используется контрастный цвет.
- `dialogs_row.cpp`, `novagram_settings_box.cpp`: точка в списке чатов и в превью настроек рисуются этой функцией вместо жёстко заданного `#F5B400`.

## 2026-12-17 — паритет архива удалённых сообщений с Android

- `novagram/novagram_history.h/.cpp`: в снимок удалённого сообщения добавлены совместимые с Android поля `mk` (вид медиа), `dur` (длительность, с), `w`/`h` (размеры); `Capture` определяет voice/round/gif/sticker/image/document и сохраняет метаданные; добавлены поиск медиа в `tdata/novagram_deleted_media` и обновление `mp` в SQLite после фоновой догрузки.
- `novagram/novagram_deleted.cpp`: для чатов с сохранением удалённых медиа фото/голосовые/кружочки/изображения/GIF/стикеры/видео копируются в `tdata/novagram_deleted_media/acc<account>_<peer>_<msg>.<ext>`, недостающие до 10 МБ догружаются в фоне и дописываются в снимок; входящий синк учитывает снимки только с медиа.
- `novagram/novagram_history_ui.cpp`: в просмотрщике удалённых показывается превью фото/изображения из локального файла, кнопки «Открыть/Воспроизвести» и «Показать в папке» для сохранённых фото, голосовых, кружочков, видео и файлов, а для отсутствующих файлов — явная пометка «не сохранено (файл отсутствует)».

## 2026-12-16 — превью чата и подтверждение стикеров/GIF

- `novagram_settings_box.cpp`: превью чата в `Чат и медиа` перерисовано ближе к реальному Telegram Desktop — шапка чата с аватаром, именем и статусом, кнопками поиска/меню, разные аватары собеседника и себя, аккуратные хвосты пузырей и компактная строка ввода; аватар в шапке сайдбара берётся из `Branding::LogoPath` (в новом бинарнике вместо буквы «N» показывается логотип NovaGram).
- `novagram_confirm.cpp`, `ui/boxes/confirm_box.h/.cpp`: в окне подтверждения отправки стикера/GIF теперь показывается превью самого документа (150×150) с догрузкой миниатюры; общий `ConfirmBoxArgs` получил необязательный `preview`.

## 2026-12-16 — возвращены тёплые пузыри NovaGold/NovaAmber

- `novagram_theme.cpp`, `novagram_settings_box.cpp`: `NovaGold`/`NovaAmber` возвращены к прежней тёплой палитре с золотыми/янтарными пузырями и фоном (`NovaGold` — `#0D0C08`/`#26200E`/`#594507`, `NovaAmber` — `#0E0E10`/`#211F19`/`#3A3015`), синие пузыри Telegram убраны; превью в галерее и маркер `novagram-theme-v7` обновлены, старые синие темы пересоздадутся автоматически.

## 2026-12-16 — настройки, спойлеры и STT

- `novagram_settings_box.cpp`: результаты поиска настроек выровнены (единые отступы и шеврон как у обычных строк, метка раздела не обрезается и не налезает на заголовок), в шапке рисуется логотип NovaGram вместо квадрата с «N», переключение раздела сбрасывает поиск и фильтр вкладок.
- `novagram_settings_box.cpp`: слайдер «Скругление аватаров» изменён с шагом 5% на 1% (101 позиция).
- `history_view_text_helper.cpp`: автораскрытие спойлеров не срабатывает в режиме стримера (`Privacy::IsScreenshotMode()`).
- `api_transcribes.cpp`, `history_view_document.cpp`: онлайн-расшифровка читает HTTP-статус, разбирает ошибки Groq/Whisper (неверный ключ, блокировка по стране/региону, лимит, сырой HTML/API-ошибка), показывает текст ошибки в сообщении и тосте вместо «Не удалось».
- `novagram_options.cpp`, `chat_style_radius.cpp`: секунды в метках сообщений выключены по умолчанию; радиус пузырей применяется сразу после изменения и больше не кэшируется навсегда.

## 2026-12-16 — паритет тем с мобилкой

- `novagram_settings_box.cpp`, `novagram_theme.cpp`: превью `BlackGreen` использует реальный акцент темы `#00FF11`; импорт `activeTheme` дополнительно принимает старое имя `AMOLED`.

## 2026-12-15 — призрак: прочтение при ответе и «Отметить прочитанным»

- `data_histories.h/.cpp`, `apiwrap.cpp`, `menu_mark_as_read.cpp`: `readInbox`/`readInboxTill` получили параметр `bypassGhost`, поэтому ответ в чате и явное «Отметить прочитанным» отправляют серверу прочтение даже при включённом призраке, а обычное открытие чата остаётся невидимым.
- `novagram/novagram_tags.cpp`: в обмен настройками с телефоном добавлены `panguOnSend`, `panguOnReceive`, `blockBotWebApps`, `blockBotHtmlWidgets`.

## 2026-12-15 — жёлтые темы, превью, темы и исправления

- `novagram_theme.cpp`, `novagram_settings_box.cpp`, `core/application.cpp`: интеграция с Noctalia Shell под Niri вынесена отдельно от End4 — своя галочка «Системная тема (Noctalia Shell)», свой `novagram_noctalia.enabled` и `noctalia.tdesktop-theme`; палитра берётся из живых шаблонов Noctalia (`~/.config/kitty/themes/noctalia.conf`, `~/.config/btop/themes/noctalia.theme`, с fallback на GTK `colors.css`), watcher следит за ними и за `~/.local/state/noctalia/settings.toml`, поэтому тема перерисовывается сразу при смене обоев; End4 читает только Quickshell `colors.json`; включение одной отключает другую.
- `novagram_theme.cpp`, `novagram_settings_box.cpp`: системная тема Noctalia/End4 больше не перезаписывает вручную выбранную тему при старте и по изменению палитры — синхронизация отключается при выборе другой темы и считается неактивной, если применена не она; галочка в настройках сбрасывается вместе с выбором темы.
- `novagram/novagram_history.*`, `novagram_deleted.cpp`, `novagram_edit_history.cpp`, `novagram_history_ui.cpp`: удалённые и изменённые сообщения перенесены в SQLite (`tdata/novagram_history.db`, WAL) — полные снимки (текст с entities, медиа, пересылка, ответ, тема, просмотры), без лимитов и обрезки; старые JSON мигрируют, добавлены просмотрщики с поиском, копированием, удалением и очисткой, синхронизация `editHistory` и расширенных `deleted` сохранена.
- `history_item.cpp`, `data_session.cpp`, `window_peer_menu.cpp`, `history_view_context_menu.cpp`: убрана дописка `✏️ [Было: ...]` в текст при правке — старая версия сохраняется полным снимком до применения правки; удаление сохраняет полный снимок; в меню чата добавлены «Удалённые сообщения» и «Очистить удалённые», в меню сообщения — «История правок».
- `ui/empty_userpic.cpp`, `data/data_folder.cpp`, `data/data_peer.cpp`, `ui/controls/userpic_button.cpp`, `ui/dynamic_thumbnails.cpp`, `info/profile/info_profile_top_bar.cpp`: скругление аватаров (`OptionAvatarRadius`) применяется к «Избранному», «Архиву», пустым аватарам, видеоаватарам, профилю и кешам.
- `ui/effects/outline_segments.*`, `dialogs/ui/dialogs_stories_list.cpp`, `dialogs/dialogs_row.cpp`, `info/profile/info_profile_top_bar.cpp`: обводка историй повторяет форму аватара (круг/скруглённый квадрат).
- `novagram_settings_box.cpp`: переделаны превью чата и строки диалога (реальные иконки Telegram, живые тексты и цвета, без «скелетов»), добавлена галерея тем с мини-превью и подсветкой выбранной темы; убрана надпись «Изменения сохраняются сами»; поиск переименован в «Поиск настроек». Поиск теперь открывает окно результатов по отдельным настройкам и функциям (с названием, описанием и разделом), а клик по результату открывает нужную страницу и прокручивает к найденной строке.
- `novagram_theme.cpp`: системная тема (Noctalia/End4) теперь строится как аккуратная тёмная палитра NovaGram с акцентом из системной палитры (`novagram-theme-v6`), а не серо-синяя M3-каша.
- `lib_ui/ui/widgets/scroll_area.cpp`: плавная прокрутка учитывает Wayland/тачпад (`ScrollDeltaF`, фазовые события) и работает с той же скоростью, что и чаты.
- `history/view/controls/history_view_compose_controls.cpp`: подтверждение отправки стикеров и GIF перенесено на общий путь выбора в композере (работает и в «Избранном»).
- `api/api_transcribes.cpp/.h`: онлайн-расшифровка сама докачивает голосовое сообщение и отправляет его в STT API (Groq/Whisper), не требуя ручного скачивания.
- `novagram/novagram_tgws.cpp`: встроенный `tg-ws-proxy` снова работает через Cloudflare Worker — исправлены offsets AES-CTR (только `cliDec` и `wsEnc` пропускают 64-байтный init, обратные потоки идут с нуля) и путь воркера `/apiws?dst=<IP DC>&dc=<DC>` по схеме Flowseal `tg-ws-proxy`.

## 2026-12-15 — предыдущие жёлтые темы и живое превью чата

- `novagram_theme.cpp`: палитра жёлтых/амберных тем пересчитана в `novagram-theme-v5` — исправлены контрасты текста, выбранных пузырей, file/call-кнопок, tooltip/разделителей, hover-состояний, бейджей и невидимых иконок; убраны синие остатки; обводка непрочитанных историй (`groupCallLive1/Muted1` и `Live2/Muted2`) переведена на акцентные цвета темы; обновлён маркер миграции.
- `novagram_settings_box.cpp`: превью чата показывает время сервисных сообщений, дату пересылки, реакции/шапку пересылки и мини-панель ввода с кнопками «Отправить как», подарка и ИИ; инициалы аватаров используют контрастный цвет.

## 2026-12-11 — быстрые фичи из Nagram/AyuGram и разделы настроек

- `novagram_settings_box.cpp`: настройки разложены по разделам «Чат и медиа», «Стикеры и GIF», «Прокрутка», «Приватность», «Фильтры», «Темы и шрифты»; внизу добавлен блок «В планах» (история, Message Shot, LLM-переводчик, сетевой лог, подсветка кода, внешний кеш стикеров, шумоподавление).
- `novagram_options.cpp/.h`: новые опции `show-message-id`, `show-service-time`, `hide-folder-counters`, `remove-message-tail`, `simple-quotes`, `disable-stories`, а также текстовые метки `edited-mark`/`deleted-mark`.
- `history_view_bottom_info.cpp`: ID сообщения в строке времени; свои метки изменённого/удалённого вместо иконок.
- `history_item.cpp`: время у сервисных сообщений.
- `novagram_message_details.cpp/.h` (новые): пункты контекстного меню «Скопировать ID» и «Детали сообщения» — ID, чат, даты, отправитель, пересылка, медиа, состояние отправки.
- `history_view_message.cpp`: опция «убрать хвост пузыря».
- `history_view_reply.cpp`: простые цитаты без цветной подложки.
- `chat_filters_tabs_slider.cpp`: скрытие счётчиков папок.
- `dialogs_widget.cpp`: отключение историй прячет верхнюю ленту.
- «Недавние стикеры без лимита» подключены к уже существующей опции `unlimited-recent-stickers`.

## 2026-12-11 — синхронизация удалённых сообщений

- `novagram_keep.cpp/.h`: `Novagram::Deleted` — реестр сохранённых удалённых сообщений и надгробий «пользователь удалил сохранённое» в `tdata/novagram_deleted.json`; хранит текст, дату, отправителя и флаги, обменивается с телефоном через `/api/sync` и `/api/keep`.
- `data_session.cpp/.h`, `data_histories.cpp`: локально удалённые сообщения учитываются по `FullMsgId` (чат + id), а не по одному `MsgId`; удаление в одном канале больше не мешает сохранить сообщение с тем же id в другом.
- `history.cpp`: при загрузке истории сохранённое удалённое сообщение помечается удалённым и его текст запоминается; после перезапуска оно восстанавливается из `novagram_deleted.json`.
- `core/application.cpp`: при старте сохранённые маркеры применяются к загруженной сессии.

## 2026-12-01 — настройки NovaGram: перенос кастомных пунктов, удаление дублей
- `lang.strings:8813`: два ключа локализации были склеены в одну строку без перевода строки — `lng_novagram_tg_link_switch_account` и `lng_novagram_owpg_other_server`, из-за чего второй не парсился. Разбиты на отдельные строки; проверено — 7185 ключей, склеек и дубликатов нет.
- `novagram_keep.cpp/.h` (новые): per-chat переключатели сохранения удалённых и изменённых сообщений, десктопная половина `NovagramKeepConfig` с Android. Три набора в `tdata/novagram_keep.json`; чат без записи наследует глобальные `OptionSaveDeletedMessages` / `OptionSaveEditedMessages`.
- `novagram_tags.cpp`: в `SyncServer` добавлен эндпоинт `POST /api/keep` — обмен этими настройками с телефоном по тому же секрету сопряжения, что и синк тегов (порт 24545).
- `settings_chat.cpp/.h`: удалён `SetupExport` — объявлен и определён, но нигде не вызывался; дублировал экспорт из «Расширенных настроек».
- `settings_advanced.cpp`: adblock и screenshot-mode убраны из «Экспорта», перенесены в Настройки → NovaGram → «Приватность и защита». В «Экспорте» им было не место.
- `settings_advanced.cpp`: определение языка через сравнение с `tr::lng_proxy_box_table_checking(tr::now) == "проверка..."` заменено на `Lang::Id().startsWith("ru")`.
- `novagram_settings_box.cpp`: убраны дубли — размеры стикеров и GIF (живут в Настройки чатов → Стикеры и эмодзи, причём с другими ступенями для того же `gif-size`), выбор шрифта (полноценный выборщик в Настройки чатов → Семейство шрифтов), кнопка сканера MTProto (есть в боксе подключения), плавный скролл (Настройки → Продвинутые → Производительность).
- `novagram_settings_box.cpp`: добавлен раздел «Приватность и защита» с adblock и screenshot-mode.
- `novagram_settings_box.cpp`: из названий тем убран нейрослоп — «OLED Black & Green / OLED Matrix» → «Чёрно-зелёная тема», «Тема из рисовых дотов (end-4 / Material You)» → «Тема по системным цветам (Material You)».
- `novagram_settings_box.cpp`: удалены неиспользуемые include после переноса блоков.

## 2026-10-28 — ПК-03: пункт контекстного меню «Копировать без автора»
- `Telegram/SourceFiles/history/view/history_view_context_menu.cpp`: переименованы пункты пересылки без автора в «Копировать без автора» (иконка `menuIconCopy`) в одиночном и пакетном меню, поведение сделано 1-в-1 как в мобильном клиенте (пересылка без «Forwarded from» с сохранением текста и медиа).
- `Telegram/Resources/langs/lang.strings`: актуализированы строки `lng_context_forward_without_author` и `lng_context_forward_selected_without_author` на «Copy without author».

## 2026-10-28 — безопасность: устранение CVE-2026-107181 (IPC Separator Injection / Account Takeover)
- `Telegram/SourceFiles/core/sandbox.cpp`: в исходящих IPC командах `OPEN:` точка с запятой экранируется в `%3B`; на стороне чтения сокета ссылки `interpret:` игнорируются, блокируя инъекцию команд.
- `Telegram/SourceFiles/core/application.cpp` & `support/support_helper.cpp`: удалена обработка схемы `interpret:`, а `Support::InterpretSendPath` отключен насовсем, исключая тихую эксфильтрацию файлов и сессий `tdata`.

## 2026-10-18 — ПК-01: пасскод + паника/мега-паника
- Локальный пасскод встроенного клиента переиспользован как вход (он уже шифрует ключ хранилища через PBKDF2-HMAC-SHA512); два duress-кода добавлены как salted slow-hash в отдельный `tdata/passlock_<data>`, читаемый до разблокировки хранилища.
- `owpengram_passcode.*`: `Verify/Panic/MegaPanic/Trigger`; `Panic()` шлёт `auth.logOut` напрямую через `MtpInstance` (best-effort, только если сессии уже в памяти) — без `Account::logOut()`, который асинхронно сносил бы аккаунт, снимал пасскод и разблокировал приложение, выдавая панику; затем стирает ключи шифрования и payload `tdata` одним проходом нулями, сохраняя пасскод, чтобы настоящий пасскод впоследствии открыл пустой клиент; `MegaPanic()` дополнительно удаляет весь `tdata` целиком.
- `Window::TryPasscode`: duress-код обрабатывается ровно как неверный пасскод (тот же счётчик попыток, та же задержка, тот же текст ошибки, лок-скрин остаётся) и никогда не приводит к разблокировке; само стирание уходит в `crl::on_main`, иначе ввод паника-кода отвечал бы заметно медленнее настоящей ошибки.
- `Verify()` выводит обе KDF всегда, даже если код не задан, иначе по времени ответа можно было бы отличить «duress-коды не настроены».
- Настройки Passcode: две кнопки задания/смены duress-кодов, подтверждение текущим пасскодом, запрет совпадения с пасскодом и с другим duress-кодом, пустой код удаляет; duress-коды запрещены и при создании/смене самого пасскода, и стираются вместе с ним.
- `CountPasscodeBadTry()` в `settings.h` рядом с `passcodeCanTry()`: все три места, отклоняющие код, считают неудачу одинаково.
- `Storage::Domain::startFromScratch()` сбрасывает устаревшие ключи: после паники вход по настоящему пасскоду уходит в эту ветку, где `generateLocalKey()` иначе срабатывал бы на `Expects`.
- `RegisterEncryptionKeysWipe()` — шов для ПК-02: хранилище ключей шифрования регистрирует здесь своё затирание.

## 2026-10-17 — сборка/infra
- nasm в `ThirdParty/msys64/mingw64/bin` заменён 3.02 -> 2.16.03: 3.02 падал access violation на `-gcv8`, давал пустые `.obj` и `LNK1136` при сборке libvpx/ffmpeg. Бэкап: `nasm-3.02.bak.exe`.
- `prepare.py`: `diffutils` вместо удалённого из репозитория `mingw-w64-x86_64-diffutils`.
- ffmpeg падал на `dav1d >= 0.5.0 not found using pkg-config`: в `Libraries/win64/patches/build_ffmpeg_win.sh` убран хвостовой `:` в `PKG_CONFIG_PATH` (пустая запись ломала msys2-pkgconf).
- breakpad не собирался (`atlcomcli.h: No such file`): в Build Tools не установлен ATL; нужен компонент `Microsoft.VisualStudio.Component.VC.ATL`.
- Configure падал (`Telegram/lib_tl does not contain a CMakeLists.txt`): пустые рабочие деревья сабмодулей `lib_tl/lib_storage/lib_qr/lib_webrtc`; вылечено `git submodule update --init --force --recursive`.
- Введён этот файл; правило ведения добавлено в `AGENTS.md`.

## Ранее (не закоммичено)
- Тема OwpenGram: embedded-тип `Owpengram`, `owpengram-night.tdesktop-theme`, `owpengram_theme.*`, секция настроек с тумблером темы и пресетами шрифтов (Inter / Space Grotesk / System).
- Черно-зеленая тема собрана генератором `scripts/owpengram-blackgreen-theme.py` от стоковой `night.tdesktop-theme`: файл покрывает все ключи `Telegram/lib_ui/ui/colors.palette` (606 значений), поэтому синие дефолты палитры не протекают в незаполненные ключи; синие/бирюзовые оттенки обесцвечены в нейтраль с сохранением светлоты, акцент `#00ff11` — только на тонких элементах (иконки, ссылки, фокус, счётчики), заливки тёмные `#143d18`.
- Конструктор своей черно-зеленой темы удалён: в настройках остался только переключатель встроенной темы, `Owpengram::GenerateCustomBlackGreenTheme` и связанный код вырезаны.
- Быстрое переключение аккаунтов между серверами: ПКМ/СКМ по «гамбургеру» открывает меню аккаунтов, сгруппированных по серверу (`window_filters_menu.showAccountsMenu`); имя сервера в tray-меню и в списке аккаунтов настроек (+`host:port` и число аккаунтов на сервере).
