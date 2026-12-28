<p align="center">
  <img src="Telegram/Resources/art/icon256.png" width="96" alt="NovaGram Desktop">
</p>

<h1 align="center">NovaGram Desktop</h1>

<p align="center">
  Unofficial Telegram client for Linux based on <a href="https://github.com/telegramdesktop/tdesktop">Telegram Desktop v7.5.4</a> with <code>NovaGold</code> / <code>NovaAmber</code> themes, extended privacy, and built-in GitHub Releases updates.
</p>

<p align="center">
  <a href="https://github.com/afis297/novagram-desktop/releases/latest"><img src="https://img.shields.io/github/v/release/afis297/novagram-desktop?label=release&labelColor=231d12&color=d4a843" alt="Latest release"></a>
  <a href="https://github.com/telegramdesktop/tdesktop/releases/tag/v7.5.4"><img src="https://img.shields.io/badge/base-v7.5.4-d4a843?labelColor=231d12" alt="Base v7.5.4"></a>
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-GPL--3.0-d4a843?labelColor=231d12" alt="License: GPL-3.0"></a>
  <a href="https://github.com/afis297/novagram-android"><img src="https://img.shields.io/badge/companion-Android-d4a843?labelColor=231d12" alt="NovaGram Android"></a>
</p>

<p align="center">
  <strong>English</strong> | <a href="README-RU.md">Русский</a>
</p>

## Features

- Client-side **E2EE** over regular chats (Curve25519 + ephemeral keys + AES-GCM between NovaGram users; separate from MTProto Secret Chats)
- `NovaGold` and `NovaAmber` themes (including AMOLED), 9 SVG app icon variants, and system theme sync (End4 / Noctalia)
- Unified NovaGram settings window with live search (`Ctrl+F`), native chat preview (`HistoryView::Element`), and a "Beyond Telegram ToS" section
- Deleted and edited message retention, replies to kept deleted messages, and per-chat exceptions
- Ghost mode (including per-account rules) and streamer mode
- Voice anonymizer / WSOLA voice filter (9 modes with noise gate), direct access to built-in `TinyASR` transcription, optional online STT API (Groq / Whisper), and message translation (Google / DeepL / LLM)
- Customizable visibility for message context menu (17), chat list menu (13), and side drawer (10) items
- Increased local limits for saved GIFs and favorite stickers (up to 10,000) with a warning when exceeding Telegram limits
- Local Telegram Premium and persistent local emoji status
- Ad blocking with channel whitelist, Zalgo filter, link parameter stripping, and custom Telegram servers
- Built-in `tg-ws-proxy`, Cloudflare proxy, and faster downloads
- LAN sync for settings, tags, and status with [NovaGram Android](https://github.com/afis297/novagram-android) (proxy secrets excluded)
- Built-in GitHub Releases updater and "Trust & version" dialog

And more — full list in [FEATURES.md](FEATURES.md) (Russian).

## Downloads

| Source | Contents |
| --- | --- |
| [GitHub Releases (latest)](https://github.com/afis297/novagram-desktop/releases/latest) | Stable `AppImage` and `SHA256SUMS` |
| [GitHub Releases (prerelease)](https://github.com/afis297/novagram-desktop/releases) | Test builds tagged `v*t` |
| [GitHub Actions](https://github.com/afis297/novagram-desktop/actions) | Manual CI artifacts (`workflow_dispatch`) |

### Installation & Updates

```bash
sha256sum -c SHA256SUMS
chmod +x NovaGram-v*-linux-x86_64.AppImage
./NovaGram-v*-linux-x86_64.AppImage
```

- Run the `.AppImage` directly (requires FUSE / `libfuse2`), not an extracted `AppRun` directory, so the built-in updater can replace it in place.
- The client checks GitHub Releases automatically (at startup and every 6 hours) and shows an update button at the bottom of the chat list; switch between stable and test channels in NovaGram settings.
- When installed via `pacman`/AUR (`novagram-desktop-bin`), the update button launches `paru -Syu` / `yay -Syu` in a terminal.
- Check version, git commit, UTC build time, and binary SHA-256 in **NovaGram Settings → Trust & version**.

## Versioning

Format: `<upstream>.<N>[t]`, git tag `v<version>` (for example, `v7.5.4.1t` is a test prerelease, `v7.5.4.1` is a stable release). Stable releases ship every 2–4 weeks after 3–5 days of testing; critical fixes ship immediately.

## Building from Source (Linux)

```bash
git clone --recursive https://github.com/afis297/novagram-desktop.git
cd novagram-desktop
cmake -S . -B out
cmake --build out -j$(nproc)
```

Output binary: `out/NovaGram`. See [docs/building-linux.md](docs/building-linux.md) and [docs/api_credentials.md](docs/api_credentials.md) for environment setup and API credentials.

## License & Credits

Licensed under **GPL-3.0** ([LICENSE](LICENSE)), matching [Telegram Desktop](https://github.com/telegramdesktop/tdesktop).  
Not affiliated with Telegram; users are responsible for complying with Telegram's Terms of Service.

Based on [Telegram Desktop](https://github.com/telegramdesktop/tdesktop) and [OwpenGram Desktop](https://github.com/owpengram/owpengram-desktop-client). Also incorporates work from [Nagram](https://github.com/NextAlone/Nagram), [Forkgram](https://github.com/Forkgram/tdesktop), and other open-source Telegram forks.
