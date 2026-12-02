# Changelog

Кратко: что и зачем изменили. Новое сверху. Одна строка на изменение, без воды.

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
