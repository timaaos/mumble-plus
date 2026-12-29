#!/usr/bin/env python3
# Copyright The Mumble Developers. All rights reserved.
# Use of this source code is governed by a BSD-style license
# that can be found in the LICENSE file at the root of the
# Mumble source tree or at <https://www.mumble.info/LICENSE>.

"""Generate the bundled color themes without a runtime theme dependency."""

import argparse
import json
import re
from pathlib import Path
from xml.sax.saxutils import escape


# Use the shipped QSS verbatim except for color literals. Preserve semantic
# status colors, widget selectors, platform-specific rules and icon references.
DARK = {
    "window": "2e2e2e 282828 2b2b2b",
    "base": "191919 1d1d1d 1e1e1e",
    "surface": "444 333 3b3b3b 2d2d2d 393939",
    "text": "eee d8d8d8 ccc",
    "muted": "484848 999 bbb 888 777",
    "border": "1c1c1c 222 555 666 595959 226",
    "accent": "298ce1 1979ca",
    "accent_text": "fff",
    "link": "39a5dd",
    "hover": "3e4f5e 485d6f",
    "pressed": "486d8d 6d96ba",
}
LIGHT = {
    "window": "dedfe2 f2f2f2 f0f0f0 eee",
    "base": "fff f8f8f8 f6f6f6",
    "surface": "fdfdfd e0e0e0 f4f4f4 e8e8e8",
    "text": "111 333",
    "muted": "bbb aaa a2a2a2 c4c4c4",
    "border": "d2d2d2 d6d6d6 d5d5d5 ccc ddd",
    "accent": "298ce1 1979ca",
    "link": "0b8eb2",
    "hover": "dcedf5 f0faff e0eaff",
    "pressed": "7ea8cc 97b5c6",
}


def is_light(colors):
    base = colors["base"].lstrip("#")
    r, g, b = (int(base[i:i+2], 16) / 255 for i in (0, 2, 4))
    return 0.2126 * r + 0.7152 * g + 0.0722 * b > 0.5


def recolor(source, colors, light):
    roles = LIGHT if light else DARK
    replacements = {code: role for role, codes in roles.items() for code in codes.split()}

    def mix(weight):
        return "#" + "".join(
            f"{round((1-weight)*int(colors['base'][i:i+2], 16) + weight*int(colors['accent'][i:i+2], 16)):02x}"
            for i in (1, 3, 5))

    values = dict(colors, hover=mix(0.18), pressed=mix(0.32))

    def replace(match):
        literal = match.group(2)
        role = replacements.get(literal.lower())
        if literal.lower() == "fff" and match.group(1) in {
                "color", "selection-color", "qproperty-highlightedtext", "qproperty-brighttext"}:
            role = "accent_text"
        return match.group(0) if not role else match.group(0).split("#")[0] + values[role]

    return re.sub(r"([a-z_-]+):[^;{}#\n]*#([a-fA-F0-9]{3,6})\b", replace, source)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true", help="Fail if generated files are out of date")
    args = parser.parse_args()
    directory = Path(__file__).resolve().parents[1] / "themes" / "Palettes"
    palettes = json.loads((directory / "palettes.json").read_text(encoding="utf-8"))
    defaults = directory.parent / "Default"
    preview = (directory / "Preview.svg.in").read_text(encoding="utf-8")
    tokens = (set(DARK) - {"hover", "pressed"}) | {"avatar", "speaking"}
    generated = {}
    resources = ['<!DOCTYPE RCC>', '<RCC version="1.0">']
    for family, styles in palettes.items():
        # Ninja reads file paths and rcc emits resource paths in C++ comments.
        # Keep both ASCII on Windows. The display name comes from theme.ini.
        folder = {"Rosé Pine": "Rose Pine"}.get(family, family)
        resources.append(f'  <qresource prefix="/themes/{escape(folder)}">')
        config = ["[theme]", f"name={family}", "styles=" + ",".join(styles)]
        for name, colors in styles.items():
            if set(colors) != tokens or not all(re.fullmatch(r"#[0-9a-fA-F]{6}", c) for c in colors.values()):
                raise ValueError(f"Invalid palette: {family}/{name}")
            light = is_light(colors)
            base = "Lite" if light else "Dark"
            for prefix in ("", "OSX "):
                source = (defaults / f"{prefix}{base}.qss").read_text(encoding="utf-8")
                filename = f"{prefix}{name}.qss"
                generated[directory / folder / filename] = recolor(source, colors, light)
                resources.append(f'    <file alias="{escape(filename)}">Palettes/{escape(folder)}/{escape(filename)}</file>')
            generated[directory / folder / f"{name}.svg"] = re.sub(
                r"@([a-z_]+)@", lambda match: colors[match.group(1)], preview)
            config.extend([f"[{name}]", f"name={name}", f"qss={name}.qss", f"qss_MAC=OSX {name}.qss", f"preview={name}.svg"])
            icon = colors["accent"]
            alert = "#ac183d" if light else "#ff7887"
            config.extend([f"panel={colors['window']}", f"icon={icon}", f"avatar={colors['avatar']}",
                           "avatarText=" + ("#161623" if light else "#ffffff"), f"speaking={colors['speaking']}",
                           f"muted={alert}", f"alert={alert}",
                           "whisper=" + ("#8b3bad" if light else "#d295ff"),
                           "shout=" + ("#966300" if light else "#ffcb6b")])
            resources.append(f'    <file alias="{escape(name)}.svg">Palettes/{escape(folder)}/{escape(name)}.svg</file>')
        generated[directory / folder / "theme.ini"] = "\n".join(config) + "\n"
        resources.append(f'    <file alias="theme.ini">Palettes/{escape(folder)}/theme.ini</file>')
        resources.append("  </qresource>")
    resources.append('  <qresource prefix="/themes/Default">')
    for name, colors in {
        "Dark": dict(window="#2e2e2e", base="#191919", surface="#444444", text="#eeeeee",
                     muted="#b0b0b0", border="#555555", accent="#298ce1", accent_text="#ffffff", link="#39a5dd"),
        "Lite": dict(window="#dedfe2", base="#ffffff", surface="#e0e0e0", text="#222222",
                     muted="#666666", border="#aaaaaa", accent="#298ce1", accent_text="#ffffff", link="#006ba6"),
    }.items():
        generated[directory / "Classic" / f"{name}.svg"] = re.sub(
            r"@([a-z_]+)@", lambda match: colors[match.group(1)], preview)
        resources.append(f'    <file alias="{name}.preview.svg">Palettes/Classic/{name}.svg</file>')
    resources.extend(["  </qresource>", "</RCC>"])
    for line in resources:
        if not line.isascii():
            raise ValueError(f"Use ASCII paths and aliases in PaletteThemes.qrc: {line}")
    generated[directory.parent / "PaletteThemes.qrc"] = "\n".join(resources) + "\n"
    outdated = []
    for path, content in generated.items():
        if not str(path.relative_to(directory.parent)).isascii():
            raise ValueError(f"Use an ASCII filename for the bundled theme resource: {path}")
        if args.check:
            if not path.exists() or path.read_text(encoding="utf-8") != content:
                outdated.append(str(path))
        else:
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(content, encoding="utf-8")
    if outdated:
        parser.exit(1, "Regenerate palette themes:\n" + "\n".join(outdated) + "\n")


if __name__ == "__main__":
    main()
