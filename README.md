# NovaGram Desktop

Неофициальный форк [Telegram Desktop](https://github.com/telegramdesktop/tdesktop) на базе **`v7.5.4`** с тёплыми темами `NovaGold` / `NovaAmber`, расширенной приватностью, локальным сохранением сообщений, настройкой меню и встроенным обновлением из GitHub Releases.

Соседний клиент: [NovaGram Android](https://github.com/afis297/novagram-android).  
Релизы и тестовые сборки: [Releases](https://github.com/afis297/novagram-desktop/releases).

## Установка и обновления

1. Скачайте `NovaGram-v*-linux-x86_64.AppImage` и `SHA256SUMS` со страницы [Releases](https://github.com/afis297/novagram-desktop/releases).
2. Проверьте контрольную сумму и сделайте файл исполняемым:

   ```bash
   sha256sum -c SHA256SUMS
   chmod +x NovaGram-v*-linux-x86_64.AppImage
   ```

3. Запустите AppImage. Чтобы встроенный апдейтер мог сам заменять файл, запускайте именно `.AppImage` (нужен FUSE / `libfuse2`), а не распакованную папку `AppRun`.

**Как работают обновления:**
- Клиент автоматически проверяет GitHub Releases (при старте и каждые 6 часов) и показывает кнопку обновления внизу списка чатов; ручная проверка и выбор канала (`стабильный` / `тестовый`) есть в настройках NovaGram.
- При запуске из `.AppImage` обновление скачивается по HTTPS, сверяется с `SHA256SUMS`, атомарно заменяет файл и перезапускает клиент.
- Если бинарник установлен через `pacman`/AUR (`novagram-desktop-bin`), открывается терминал с командой `paru -Syu` / `yay -Syu`.
- Ручная установка (распакованный архив или своя сборка) открывает страницу релиза в браузере.

## Проверка подлинности

- Сверьте файл с `SHA256SUMS` из того же релиза командой `sha256sum -c SHA256SUMS`.
- Внутри приложения откройте **Настройки NovaGram → Доверие и версия**: там показаны версия, git-коммит, время сборки (UTC), путь к файлу и расчёт SHA-256 бинарника.

## Основные возможности

- Темы `NovaGold` и `NovaAmber`, 9 вариантов SVG-иконки приложения (`tdata/novagram_icon.txt`).
- Единое окно настроек NovaGram с поиском (`Ctrl+F`), живым предпросмотром чата и разделом «Вне правил Telegram».
- Скрытие отдельных пунктов в контекстном меню сообщения, меню списка чатов и боковом меню (включая «Новости»).
- Сохранение удалённых и изменённых сообщений, ответы на сохранённые удалённые сообщения, исключения для отдельных чатов.
- Режим призрака (включая режим для отдельного аккаунта) и режим стримера.
- Локальные лимиты сохранённых GIF и избранных стикеров до 10 000 с предупреждением о превышении лимитов Telegram.
- Фильтр Zalgo, блокировка рекламы с белым списком каналов, очистка ссылок, пользовательские серверы Telegram.
- Экспорт/импорт и синхронизация настроек по локальной сети (секреты прокси не передаются).

Подробный список функций: [FEATURES.md](FEATURES.md).

## Версионирование и релизы

Формат версий: `<upstream>.<N>[t]`, git-тег — `v<version>`:
- `7.5.4.1` — стабильный релиз NovaGram на базе Telegram Desktop `7.5.4`.
- `7.5.4.1t` — тестовый `prerelease` (не помечается как `latest`, виден при включённом тестовом канале).
- Ручной CI-запуск (`workflow_dispatch`, `channel: test`) собирает артефакт в Actions без публикации релиза.
- Обычные релизы выходят раз в 2–4 недели после 3–5 дней обкатки тестовой сборки; критические фиксы и патчи безопасности — сразу.

## Сборка из исходников (Linux)

```bash
git clone --recursive https://github.com/afis297/novagram-desktop.git
cd novagram-desktop
cmake -S . -B out
cmake --build out -j$(nproc)
```

Готовый бинарник: `out/NovaGram`.  
Подробнее об окружении и API-ключах: [docs/building-linux.md](docs/building-linux.md), [docs/api_credentials.md](docs/api_credentials.md).

## Лицензия и благодарности

Распространяется под **GPL-3.0** ([LICENSE](LICENSE)), как и [Telegram Desktop](https://github.com/telegramdesktop/tdesktop).  
Проект не аффилирован с Telegram; ответственность за соблюдение правил сервиса и использование опций «Вне правил Telegram» лежит на пользователе.

Форк [OwpenGram Desktop](https://github.com/owpengram/owpengram-desktop-client). Также использовались идеи и наработки [Nagram](https://github.com/NextAlone/Nagram), [Forkgram](https://github.com/Forkgram/tdesktop) и других open-source форков Telegram.
