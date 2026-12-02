#!/usr/bin/env python3
"""Generate Novagram night theme from stock night.tdesktop-theme.

.tdesktop-theme is a zip with colors.tdesktop-theme (plain text
"key: #hex;" lines) + background image. We copy the night theme and
override values per the Novagram palette, keeping everything else
(and the night wallpaper) intact.

Usage (from repo root):
    python scripts/novagram-theme.py
"""
import re
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SRC = ROOT / "Telegram" / "Resources" / "night.tdesktop-theme"
DST = ROOT / "Telegram" / "Resources" / "novagram-night.tdesktop-theme"

# Novagram palette: theme key -> hex (without alpha unless noted).
OVERRIDES = {
    # App background / surfaces.
    "windowBg": "#0B0E14",
    "windowBgOver": "#1C2230",
    "windowBgRipple": "#232A38",
    "dialogsBg": "#0B0E14",
    "dialogsBgOver": "#151A23",
    "dialogsBgActive": "#1C2230",
    "dialogsRippleBg": "#1C2230",
    "dialogsRippleBgActive": "#232A38",
    "sideBarBg": "#0B0E14",
    "sideBarBgActive": "#1C2230",
    "historyComposeAreaBg": "#151A23",
    "toastBg": "#151A23",
    "introBg": "#0B0E14",
    "boxBg": "#151A23",
    "lightButtonBg": "#151A23",
    "lightButtonBgOver": "#1C2230",
    # Bubbles.
    "msgInBg": "#1A2030",
    "msgInBgSelected": "#232B40",
    "msgOutBg": "#2A1F4D",
    "msgOutBgSelected": "#372863",
    # Primary text.
    "windowFg": "#E6EAF2",
    "windowFgOver": "#E6EAF2",
    "windowBoldFg": "#E6EAF2",
    "windowBoldFgOver": "#E6EAF2",
    "windowFgActive": "#FFFFFF",
    "historyTextInFg": "#E6EAF2",
    "historyTextInFgSelected": "#E6EAF2",
    "historyTextOutFg": "#E6EAF2",
    "historyTextOutFgSelected": "#E6EAF2",
    "dialogsNameFg": "#E6EAF2",
    "dialogsNameFgActive": "#E6EAF2",
    "dialogsNameFgOver": "#E6EAF2",
    "boxTextFg": "#E6EAF2",
    "boxTitleFg": "#E6EAF2",
    "historyComposeAreaFg": "#E6EAF2",
    "toastFg": "#E6EAF2",
    "introTitleFg": "#E6EAF2",
    # Secondary / weak text.
    "windowSubTextFg": "#8B94A7",
    "windowSubTextFgOver": "#8B94A7",
    "dialogsTextFg": "#8B94A7",
    "dialogsTextFgActive": "#8B94A7",
    "dialogsTextFgOver": "#8B94A7",
    "introDescriptionFg": "#8B94A7",
    "historyComposeIconFg": "#8B94A7",
    "dialogsDateFg": "#5A6478",
    "dialogsDateFgActive": "#5A6478",
    "dialogsDateFgOver": "#5A6478",
    "dialogsTextFgService": "#5A6478",
    "dialogsTextFgServiceActive": "#5A6478",
    "dialogsTextFgServiceOver": "#5A6478",
    "msgInDateFg": "#5A6478",
    "msgInDateFgSelected": "#5A6478",
    "msgOutDateFg": "#5A6478",
    "msgOutDateFgSelected": "#5A6478",
    "boxTitleAdditionalFg": "#5A6478",
    # Accent 1 (violet) — solid fills (the client has no gradient fills).
    "windowBgActive": "#7C5CFF",
    "activeButtonBg": "#7C5CFF",
    "activeButtonBgOver": "#8A6DFF",
    "activeButtonBgRipple": "#6A4DE0",
    "activeButtonFg": "#FFFFFF",
    "activeButtonFgOver": "#FFFFFF",
    "windowActiveTextFg": "#7C5CFF",
    "historyComposeIconFgOver": "#7C5CFF",
    "dialogsUnreadBg": "#7C5CFF",
    "dialogsUnreadBgActive": "#7C5CFF",
    "dialogsUnreadBgOver": "#8A6DFF",
    "dialogsUnreadFg": "#FFFFFF",
    "dialogsUnreadFgActive": "#FFFFFF",
    "dialogsUnreadFgOver": "#FFFFFF",
    "dialogsVerifiedIconBg": "#7C5CFF",
    "dialogsVerifiedIconBgActive": "#7C5CFF",
    "dialogsVerifiedIconBgOver": "#7C5CFF",
    "sideBarBadgeBg": "#7C5CFF",
    # Accent 2 (cyan) for light buttons / secondary accents.
    "lightButtonFg": "#22D3EE",
    "lightButtonFgOver": "#22D3EE",
    # Muted unread badges stay quiet gray.
    "dialogsUnreadBgMuted": "#232A38",
    "dialogsUnreadBgMutedActive": "#232A38",
    "dialogsUnreadBgMutedOver": "#232A38",
    # Success / error / links.
    "boxTextFgGood": "#34D399",
    "boxTextFgError": "#FB7185",
    "attentionButtonFg": "#FB7185",
    "attentionButtonFgOver": "#FB7185",
    "activeLineFgError": "#FB7185",
    "introErrorFg": "#FB7185",
    "historyLinkInFg": "#60A5FA",
    "historyLinkInFgSelected": "#60A5FA",
    "historyLinkOutFg": "#60A5FA",
    "historyLinkOutFgSelected": "#60A5FA",
    "mediaviewTextLinkFg": "#60A5FA",
    # Bubble reply bars + code text follow the accent, readable on bubbles.
    "msgInReplyBarColor": "#7C5CFF",
    "msgInReplyBarSelColor": "#7C5CFF",
    "msgOutReplyBarColor": "#22D3EE",
    "msgOutReplyBarSelColor": "#22D3EE",
    "msgInMonoFg": "#E6EAF2",
    "msgInMonoFgSelected": "#E6EAF2",
    "msgOutMonoFg": "#E6EAF2",
    "msgOutMonoFgSelected": "#E6EAF2",
    # Sidebar labels follow the main text hierarchy.
    "sideBarTextFg": "#8B94A7",
    "sideBarTextFgActive": "#E6EAF2",
    "sideBarIconFg": "#8B94A7",
    "sideBarIconFgActive": "#E6EAF2",
}

LINE = re.compile(r"^([A-Za-z0-9_]+)\s*:\s*([^;]+);(.*)$")


def main() -> None:
    with zipfile.ZipFile(SRC) as src:
        names = src.namelist()
        assert "colors.tdesktop-theme" in names, names
        colors = src.read("colors.tdesktop-theme").decode("utf-8")
        background_name = next(
            n for n in names if n != "colors.tdesktop-theme")
        background = src.read(background_name)

    out_lines = []
    missing = set(OVERRIDES)
    for line in colors.splitlines():
        stripped = line.strip()
        if not stripped or stripped.startswith("//"):
            out_lines.append(line)
            continue
        m = LINE.match(stripped)
        if not m or m.group(1) not in OVERRIDES:
            out_lines.append(line)
            continue
        key = m.group(1)
        missing.discard(key)
        indent = line[:len(line) - len(line.lstrip())]
        out_lines.append(
            f"{indent}{key}: {OVERRIDES[key]};{m.group(3)}")
    if missing:
        raise SystemExit(f"keys not found in base theme: {sorted(missing)}")

    with zipfile.ZipFile(DST, "w", zipfile.ZIP_DEFLATED) as dst:
        dst.writestr(
            "colors.tdesktop-theme", "\n".join(out_lines) + "\n")
        dst.writestr(background_name, background)
    print(f"wrote {DST} ({len(OVERRIDES)} keys overridden)")


if __name__ == "__main__":
    main()
