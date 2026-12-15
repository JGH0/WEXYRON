# Game fonts

The UI text is drawn from a font atlas. At startup the engine looks for a custom
font in this folder and bakes it into the atlas:

1. `assets/fonts/basis33.ttf`
2. `assets/fonts/basis33.otf`
3. `assets/fonts/basis33.ttc`

If none of them exists (or the file cannot be parsed), the engine falls back to
the built-in 3x5 bitmap font, so the game always renders text.

## basis33

`basis33.ttf` is the bundled pixel font (Latin, Cyrillic, Greek and Hebrew),
MIT licensed by Manchson, based on Proggy Clean by Tristan Grimmer.

The TTF is generated from the FontForge sources in `~/basis33` with:

```sh
fontforge -lang=ff -c \
  'Open("'"$HOME"'/basis33/basis33.sfdir"); Generate("assets/fonts/basis33.ttf")'
```

## Adding your own font

Drop a TrueType or OpenType file named `basis33.ttf` (or `.otf`/`.ttc`) here and
restart the game. Metrics are normalized to the built-in font's 40px line height
so the existing UI layout (buttons, rows, HUD) keeps its size.
