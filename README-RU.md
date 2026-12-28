<p align="center">
  <img src="Telegram/Resources/art/icon256.png" width="96" alt="NovaGram Desktop">
</p>

<h1 align="center">NovaGram Desktop</h1>

<p align="center">
  Неофициальный клиент Telegram для Linux на базе <a href="https://github.com/telegramdesktop/tdesktop">Telegram Desktop v7.5.4</a> с темами <code>NovaGold</code> / <code>NovaAmber</code>, расширенной приватностью и встроенным обновлением.
</p>

<p align="center">
  <a href="https://github.com/afis297/novagram-desktop/releases/latest"><img src="https://img.shields.io/github/v/release/afis297/novagram-desktop?label=release&labelColor=231d12&color=d4a843" alt="Latest release"></a>
  <a href="https://github.com/telegramdesktop/tdesktop/releases/tag/v7.5.4"><img src="https://img.shields.io/badge/base-v7.5.4-d4a843?labelColor=231d12" alt="Base v7.5.4"></a>
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-GPL--3.0-d4a843?labelColor=231d12" alt="License: GPL-3.0"></a>
  <a href="https://github.com/afis297/novagram-android"><img src="https://img.shields.io/badge/companion-Android-d4a843?labelColor=231d12" alt="NovaGram Android"></a>
</p>

<p align="center">
  <a href="README.md">English</a> | <strong>Русский</strong>
</p>

## Функции

- Клиентское **E2EE-шифрование** поверх обычных чатов (Curve25519 + эфемерные ключи + AES-GCM между пользователями NovaGram; отдельно от MTProto Secret Chats)
- Темы `NovaGold` и `NovaAmber` (в т.ч. AMOLED), 9 вариантов SVG-иконки приложения и системные темы (End4 / Noctalia)
- Единое окно настроек NovaGram с поиском (`Ctrl+F`), нативным предпросмотром чата (`HistoryView::Element`) и разделом «Вне правил Telegram»
- Сохранение удалённых и изменённых сообщений, ответы на сохранённые удалённые сообщения, исключения для отдельных чатов
- Режим призрака (в т.ч. отдельно на каждый аккаунт) и режим стримера
- Анонимизатор/фильтр голоса WSOLA (9 режимов с шумодавом), быстрый доступ к встроенной расшифровке `TinyASR`, опциональный онлайн STT API (Groq / Whisper) и перевод сообщений (Google / DeepL / LLM)
- Настройка видимости пунктов в меню сообщения (17), меню списка чатов (13) и боковом меню (10)
- Локальные лимиты сохранённых GIF и избранных стикеров до 10 000 с предупреждением о превышении лимитов Telegram
- Локальный Telegram Premium и сохраняемый локальный эмодзи-статус
- Блокировка рекламы с белым списком, фильтр Zalgo, очистка ссылок, пользовательские серверы Telegram
- Встроенный `tg-ws-proxy`, Cloudflare-прокси и ускорение загрузки файлов
- LAN-синхронизация настроек, тегов и статуса с [NovaGram Android](https://github.com/afis297/novagram-android) (без секретов прокси)
- Встроенный апдейтер из GitHub Releases и экран «Доверие и версия»

И многое другое — полный список в [FEATURES.md](FEATURES.md).

## Загрузки

| Источник | Что внутри |
| --- | --- |
| [GitHub Releases (latest)](https://github.com/afis297/novagram-desktop/releases/latest) | Стабильный `AppImage` и `SHA256SUMS` |
| [GitHub Releases (prerelease)](https://github.com/afis297/novagram-desktop/releases) | Тестовые сборки с тегом `v*t` |
| [GitHub Actions](https://github.com/afis297/novagram-desktop/actions) | Промежуточные CI-артефакты (`workflow_dispatch`) |

### Установка и обновления

```bash
sha256sum -c SHA256SUMS
chmod +x NovaGram-v*-linux-x86_64.AppImage
./NovaGram-v*-linux-x86_64.AppImage
```

- Чтобы встроенный апдейтер сам заменял файл, запускайте именно `.AppImage` (нужен FUSE / `libfuse2`), а не распакованную папку `AppRun`.
- Клиент автоматически проверяет GitHub Releases (при старте и каждые 6 часов) и показывает кнопку обновления внизу списка чатов; переключение каналов (`стабильный` / `тестовый`) — в настройках NovaGram.
- При установке через `pacman`/AUR (`novagram-desktop-bin`) кнопка запускает `paru -Syu` / `yay -Syu` в терминале.
- Проверить версию, коммит, время сборки (UTC) и SHA-256 бинарника можно в **Настройки NovaGram → Доверие и версия**.

## Версионирование

Формат: `<upstream>.<N>[t]`, тег `v<version>` (например, `v7.5.4.1t` — тестовый `prerelease`, `v7.5.4.1` — стабильный релиз). Стабильные релизы выходят раз в 2–4 недели после 3–5 дней обкатки тестовой сборки; критические фиксы — сразу.

## Сборка из исходников (Linux)

```bash
git clone --recursive https://github.com/afis297/novagram-desktop.git
cd novagram-desktop
cmake -S . -B out
cmake --build out -j$(nproc)
```

Бинарник: `out/NovaGram`. Подробнее об окружении и API-ключах: [docs/building-linux.md](docs/building-linux.md), [docs/api_credentials.md](docs/api_credentials.md).

## Лицензия и благодарности

Распространяется под **GPL-3.0** ([LICENSE](LICENSE)), как и [Telegram Desktop](https://github.com/telegramdesktop/tdesktop).  
Проект не аффилирован с Telegram; ответственность за соблюдение правил сервиса лежит на пользователе.

Основан на [Telegram Desktop](https://github.com/telegramdesktop/tdesktop) и [OwpenGram Desktop](https://github.com/owpengram/owpengram-desktop-client). В разработке также использовались наработки [Nagram](https://github.com/NextAlone/Nagram), [Forkgram](https://github.com/Forkgram/tdesktop) и других open-source форков Telegram.
