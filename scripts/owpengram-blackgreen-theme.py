#!/usr/bin/env python3
"""Generate the Novagram black & green theme from the stock night theme.

Why this approach: the night theme is a *designed* palette - every lightness
step, every hover state and every text tier was tuned together. Earlier
attempts replaced hundreds of keys with algorithmically generated values and
the result looked like a patchwork. So here we keep the stock theme verbatim
and only change what the user asked for:

  * blue / cyan / violet hues are rotated into the green range, but each
    value keeps its own saturation and lightness - the designed contrast
    hierarchy survives;
  * the accent green becomes exactly ACCENT (#00ff11);
  * values that had no color at all (pure greys) are left untouched.

Usage (from repo root):

    python3 scripts/novagram-blackgreen-theme.py
"""
import colorsys
import re
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
BASE = ROOT / "Telegram" / "Resources" / "night.tdesktop-theme"
PALETTE = ROOT / "Telegram" / "lib_ui" / "ui" / "colors.palette"
DST = ROOT / "Telegram" / "Resources" / "black-green.tdesktop-theme"

ACCENT = "#00ff11"

# Filled surfaces keep a dark fill so pure neon never covers a big area.
ACCENT_FILL = "#143d18"

# Accent roles, mirroring how the stock theme uses its blue.
ACCENT_LINE_KEYS = [
    "windowActiveTextFg",
    "activeLineFg",
    "filterInputBorderFg",
    "sliderBgActive",
    "historySendIconFg",
    "historySendIconFgOver",
    "historyReplyIconFg",
    "historyComposeIconFgOver",
    "mediaPlayerActiveFg",
    "msgInReplyBarColor",
    "msgInReplyBarSelColor",
    "msgOutReplyBarColor",
    "msgOutReplyBarSelColor",
    "msgInServiceFg",
    "lightButtonFg",
    "lightButtonFgOver",
    "boxTextFgGood",
    "outlineButtonOutlineFg",
    "contactsStatusFgOnline",
    "historyLinkInFg",
    "historyLinkInFgSelected",
    "historyLinkOutFg",
    "historyLinkOutFgSelected",
    "mediaviewTextLinkFg",
    "historyUnreadBarBg",
    "dialogsMentionIconFg",
    "dialogsUnreadFg",
    "dialogsUnreadFgOver",
    "dialogsUnreadFgActive",
    "sideBarBadgeFg",
    "activeButtonFg",
    "activeButtonFgOver",
    "profileVerifiedCheckFg",
    "overviewCheckFgActive",
    "mediaviewFileExtFg",
]

# Filled accent surfaces: dark green fill, keeps the layout calm.
ACCENT_FILL_KEYS = [
    "windowBgActive",
    "activeButtonBg",
    "dialogsUnreadBg",
    "dialogsUnreadBgOver",
    "dialogsUnreadBgActive",
    "sideBarBadgeBg",
    "sideBarBadgeBgActive",
    "dialogsVerifiedIconBg",
    "dialogsVerifiedIconBgOver",
    "dialogsVerifiedIconBgActive",
    "profileVerifiedCheckBg",
    "overviewCheckBgActive",
]

# Shift range that defines "this was the stock blue accent".
BLUE_MIN, BLUE_MAX = 190.0, 350.0

# Extra darkening applied to large background panels only. The stock night
# theme sits around #17212b; a black & green theme wants a deeper base, but
# text lightness must not change, so only panel keys are touched.
DARKEN_KEYS = {
    "windowBg": 0.55,
    "windowBgOver": 0.62,
    "windowBgRipple": 0.66,
    "windowShadowFgFallback": 1.0,
    "dialogsBg": 0.55,
    "dialogsBgOver": 0.62,
    "dialogsBgActive": 0.70,
    "dialogsRippleBg": 0.62,
    "dialogsRippleBgActive": 0.70,
    "sideBarBg": 0.50,
    "sideBarBgActive": 0.62,
    "historyComposeAreaBg": 0.60,
    "menuBg": 0.58,
    "menuBgOver": 0.66,
    "menuBgRipple": 0.70,
    "boxBg": 0.58,
    "boxSearchBg": 0.55,
    "contactsBg": 0.55,
    "contactsBgOver": 0.62,
    "introBg": 0.50,
    "emojiPanBg": 0.58,
    "emojiPanCategories": 0.55,
    "filterInputInactiveBg": 0.60,
    "botKbBg": 0.60,
    "botKbDownBg": 0.66,
    "toastBg": 0.66,
    "tooltipBg": 0.66,
    "tooltipBorderFg": 0.70,
    "mediaPlayerBg": 0.55,
    "mediaviewFileBg": 0.55,
    "mediaviewMenuBg": 0.58,
    "mediaviewMenuBgOver": 0.66,
    "notificationBg": 0.55,
    "mainMenuBg": 0.55,
    "titleBg": 0.50,
    "titleBgActive": 0.52,
    "msgInBg": 0.62,
    "msgInBgSelected": 0.70,
    "msgOutBg": 0.66,
    "msgOutBgSelected": 0.74,
}


def darken(r, g, b, a, factor):
    """Scale HSV value down, keeping hue and saturation relationships."""
    return (
        round(r * factor),
        round(g * factor),
        round(b * factor),
        a,
    )


LINE = re.compile(r"^(\s*)([A-Za-z0-9_]+)(\s*:\s*)([^;]+)(;.*)$")
HEX = re.compile(r"^#([0-9a-fA-F]{6})([0-9a-fA-F]{2})?$")


def parse(value):
    m = HEX.match(value.strip())
    if not m:
        return None
    rgb, alpha = m.group(1), m.group(2)
    r, g, b = (int(rgb[i:i + 2], 16) for i in (0, 2, 4))
    return r, g, b, (int(alpha, 16) if alpha else 255)


def format_hex(r, g, b, a):
    out = "#%02x%02x%02x" % (r, g, b)
    if a != 255:
        out += "%02x" % a
    return out


def rotate_to_green(r, g, b, a):
    """Handle an inherited blue-family value.

    The panels must stay neutral: the stock theme tints ~164 keys blue, and
    painting all of them green is what turned the earlier attempts into a
    green soup. So the blue hue is dropped while lightness - the designed
    part - is preserved, and only the accent carries color.
    """
    h, l, s = colorsys.rgb_to_hls(r / 255, g / 255, b / 255)
    hue = h * 360
    if not (BLUE_MIN <= hue <= BLUE_MAX):
        return r, g, b, a
    # Neutral axis with a barely-there green lean, matching the base scale.
    nr, ng, nb = colorsys.hls_to_rgb(130 / 360, l, min(s, 0.07))
    return tuple(round(x * 255) for x in (nr, ng, nb)) + (a,)


def main():
    with zipfile.ZipFile(BASE) as src:
        names = src.namelist()
        colors_name = next(
            n for n in names if n.lower() == "colors.tdesktop-theme")
        colors = src.read(colors_name).decode("utf-8")
        background_name = next(n for n in names if n != colors_name)
        background = src.read(background_name)

    # Palette order + defaults: used to fill in keys the night theme omits.
    # Missing keys otherwise fall back to the built-in palette, which is the
    # blue one - that leak is what produced random blue patches.
    pal_order = []
    pal_values = {}
    for line in PALETTE.read_text(encoding="utf-8").splitlines():
        stripped = line.split("//")[0].strip()
        m = LINE.match("  " + stripped) if stripped else None
        if not m:
            continue
        key, raw = m.group(2), m.group(4).strip()
        if key not in pal_values:
            pal_order.append(key)
        pal_values[key] = raw

    def resolve_palette(key, depth=0):
        raw = pal_values.get(key)
        if raw is None:
            return None
        first = raw.split("|")[0].strip()
        if HEX.match(first):
            return first
        if depth < 8 and first in pal_values:
            return resolve_palette(first, depth + 1)
        return None

    accentFill = parse(ACCENT_FILL)
    accentLine = parse(ACCENT)
    out = []
    seen = set()
    converted = {}
    changed = shifted = 0

    def line_value(key, parts):
        """Accent fill, accent mark, or neutralized + darkened inherited color."""
        nonlocal changed, shifted
        if key in ACCENT_FILL_KEYS:
            changed += 1
            return format_hex(*accentFill[:3], parts[3])
        if key in ACCENT_LINE_KEYS:
            changed += 1
            return format_hex(*accentLine[:3], parts[3])
        new = rotate_to_green(*parts)
        if new != parts:
            shifted += 1
        if key in DARKEN_KEYS:
            new = darken(*new, DARKEN_KEYS[key])
        return format_hex(*new)

    def lookup_in_theme(name, depth=0):
        """Resolve 'key: otherKey;' or 'key: #hex | otherKey;' references."""
        if depth > 8 or name not in theme_raw:
            return None
        raw = theme_raw[name].split("|")[0].strip()
        if HEX.match(raw):
            return raw
        return lookup_in_theme(raw, depth + 1)

    # First pass: raw values, so references can be resolved before converting.
    theme_raw = {}
    theme_order = []
    for line in colors.splitlines():
        m = LINE.match(line)
        if not m:
            continue
        key, raw = m.group(2), m.group(4).strip()
        theme_raw[key] = raw
        theme_order.append(key)

    def convert(key, parts, raw):
        """Resolve references, then apply the palette rules."""
        nonlocal changed, shifted
        if key in ACCENT_FILL_KEYS:
            changed += 1
            return format_hex(*accentFill[:3], parts[3])
        if key in ACCENT_LINE_KEYS:
            changed += 1
            return format_hex(*accentLine[:3], parts[3])
        reference = raw.split("|")[0].strip()
        if not HEX.match(reference) and reference in theme_raw:
            # Inherit the already-converted color of the referenced key.
            target = converted.get(reference)
            if target is not None:
                return target
        new = rotate_to_green(*parts)
        if new != parts:
            shifted += 1
        if key in DARKEN_KEYS:
            new = darken(*new, DARKEN_KEYS[key])
        return format_hex(*new)

    for line in colors.splitlines():
        m = LINE.match(line)
        if not m:
            out.append(line)
            continue
        indent, key, middle, raw, tail = m.groups()
        seen.add(key)
        parts = parse(raw)
        if parts is None:
            # Reference to another key: resolve it first.
            resolved = lookup_in_theme(raw)
            parts = parse(resolved) if resolved else None
        if parts is None:
            out.append(line)
            continue
        value = convert(key, parts, raw)
        converted[key] = value
        out.append(f"{indent}{key}{middle}{value}{tail}")

    # Append every palette key the night theme never defined.
    missing = [k for k in pal_order if k not in seen]
    if missing:
        out.append("")
        out.append("// Keys absent from the stock night theme, filled from")
        out.append("// the client palette so no blue default can leak in.")
        for key in missing:
            seed = resolve_palette(key)
            parts = parse(seed) if seed else None
            if parts is None:
                continue
            out.append(f"{key}: {convert(key, parts, seed)};")

    content = "\n".join(out) + "\n"
    with zipfile.ZipFile(DST, "w", zipfile.ZIP_DEFLATED) as dst:
        dst.writestr("colors.tdesktop-theme", content)
        dst.writestr(background_name, background)
    print(f"wrote {DST}")
    print(f"  accent keys: {changed}  rotated blue keys: {shifted}"
          f"  appended: {len(missing)}")


if __name__ == "__main__":
    main()
