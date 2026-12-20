# NovaGram Desktop

Форк Telegram Desktop (база `v7.5.2`) с расширенной приватностью, локальным сохранением сообщений, тёплыми темами `NovaGold` / `NovaAmber` и синхронизацией настроек по локальной сети.

## Основные отличия от Telegram Desktop

- Темы `NovaGold` и `NovaAmber`, 9 вариантов SVG-иконки приложения (`tdata/novagram_icon.txt`).
- Отдельное окно настроек NovaGram с живым предпросмотром чата на нативном `HistoryView::Element` и разделом «Вне правил Telegram».
- Сохранение удалённых и изменённых сообщений, ответы на сохранённые удалённые сообщения, исключения из контекстного меню чата.
- Режим призрака (включая режим для отдельного аккаунта).
- Повышенные локальные лимиты для сохранённых GIF и избранных стикеров (до 10 000).
- Фильтр Zalgo, блокировка рекламы с белым списком каналов, очистка ссылок.
- Экспорт/импорт и синхронизация настроек по LAN (чувствительные ключи прокси исключаются).
- Встроенная информация о сборке (версия, git-коммит, время UTC, SHA-256 бинарника).

## Сборка (Linux)

```bash
# конфигурация (пример пути из рабочего окружения)
cmake -S . -B /home/nulldata/td-build/out

# сборка
cmake --build /home/nulldata/td-build/out -j$(nproc)
```

Готовый бинарник: `/home/nulldata/td-build/out/NovaGram`.
После нового коммита перезапустите шаг `cmake -S ... -B ...`, чтобы обновились встроенные `commit`/`dirty`/`build time`.

## Благодарности и лицензия

Распространяется под GPLv3, как и [Telegram Desktop](https://github.com/telegramdesktop/tdesktop).

Форк [OwpenGram Desktop](https://github.com/owpengram/owpengram-desktop-client). В разработке также использовался код и наработки из [Nagram](https://github.com/NextAlone/Nagram), [Forkgram](https://github.com/Forkgram/tdesktop) и других open-source форков Telegram.
