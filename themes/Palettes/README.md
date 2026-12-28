# Bundled palette themes

These themes are compiled into the client through `themes/PaletteThemes.qrc`.
Open **Settings > Configure > User Interface**. Scroll the horizontal thumbnail
list with the mouse wheel or use the arrow keys to select a theme. Empty legacy
preferences now select Mumble Lite or Mumble Dark.
Enable **Switch themes with the system** to choose separate Light and Dark
themes. The gallery works offline. Restart Mumble if prompted.

Included palettes:

- Ayu: Dark and Light.
- Catppuccin: Latte, Frappe, Macchiato, Mocha.
- Dracula: Dark.
- Everforest: Dark and Light.
- Gruvbox: Light and Dark.
- Kanagawa: Dark.
- Monokai: Dark.
- Nord: Dark, inspired by Nord's Polar Night and Frost colors.
- One Dark: Dark.
- Rosé Pine: Main, Moon and Dawn.
- Solarized: Light and Dark, with small contrast adjustments for widget text.
- Tokyo Night: Dark.

Mumble's original Lite and Dark styles remain available. Existing user themes
and `user.qss` keep their usual override behavior. The palette pack keeps default Mumble
widget sizing and the existing Mumble icons; it does not copy third-party logos
or change the window layout.

The gallery shows a thumbnail for each bundled style,
including the original Mumble styles. Thumbnails are illustrative previews of
the palette and layout, generated from the same colors as the QSS. They are
embedded SVGs, so they remain sharp on high-DPI displays and work offline.
External themes can opt in with `preview=filename.svg` (or another Qt-supported
image format) in each style section of `theme.ini`; themes without thumbnails
still work. Keyboard selection and text labels remain available.

## Icons and activity colors

In a style section of `theme.ini`, set `icon` to tint the stock toolbar and
settings icons. Set `alert` for mute and deafen, `avatar` and `avatarText` for
the fallback tile, and `speaking`, `whisper`, `shout` and `muted` for activity.
Use `panel` for the profile contour. Values are hex RGB colors. The client
recolors bundled assets in a private temporary directory. Custom assets in
the theme folder take precedence. The monochrome title mark uses the original headset path from
`mumble.svg` in the theme’s `icon` color. Supply `title-mark.svg` to override it. The application icon for desktop launchers remains unchanged.

## Editing

`palettes.json` contains the color roles. The generator recolors the default Dark and Lite
stylesheets, including their macOS versions, preserving widget geometry. Regenerate the checked-in QSS,
metadata and resource manifest after editing either source:

```sh
python3 scripts/generate_palette_themes.py
python3 scripts/generate_palette_themes.py --check
```

The generated files are committed so building the application requires neither
Sass nor a palette download. The generator uses only Python's standard library.
Generated styles retain the original default theme license and credits. Palette names and color references are credited below; the Nord variant is an adaptation, not an official integration.

## Color references

- [Ayu palette](https://github.com/ayu-theme/ayu-colors).
- [Catppuccin palette](https://github.com/catppuccin/palette), palette version 1.8.0.
- [Dracula palette specification](https://spec.draculatheme.com/).
- [Everforest palette](https://github.com/sainnhe/everforest).
- [Gruvbox](https://github.com/morhetz/gruvbox).
- [Kanagawa palette](https://github.com/rebelot/kanagawa.nvim).
- [Monokai palette](https://monokai.pro/).
- [Nord palette](https://www.nordtheme.com/docs/colors-and-palettes).
- [One Dark palette](https://github.com/atom/atom/tree/master/packages/one-dark-ui).
- [Rosé Pine palette](https://rosepinetheme.com/palette/).
- [Solarized](https://ethanschoonover.com/solarized/).
- [Tokyo Night palette](https://github.com/folke/tokyonight.nvim).

Some muted/background colors are adjusted for readable disabled text and widget
boundaries. The templates retain keyboard-focus borders and explicit selected
text colors.
