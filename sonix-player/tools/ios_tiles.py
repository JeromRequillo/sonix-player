#!/usr/bin/env python3
"""Redraws the 140x140 main-menu tile PNGs as iOS-style app icons:
a squircle with a vertical gradient and a white glyph. Brand artwork
(Tidal, Qobuz) and the big page badges are left alone.

    pip install cairosvg pillow
    python3 tools/ios_tiles.py && python3 tools/svg_to_lvgl.py
"""
import io, os, re, sys
import cairosvg
from PIL import Image, ImageDraw, ImageFilter

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ICONS = os.path.join(ROOT, "assets", "icons")
OUT = 140
SS = 4  # supersample for clean edges

# iOS system gradients (top, bottom)
BLUE = ((90, 200, 250), (10, 132, 255))
GREEN = ((100, 230, 120), (40, 190, 80))
RED = ((255, 105, 97), (255, 55, 95))
ORANGE = ((255, 190, 60), (255, 130, 0))
PURPLE = ((200, 130, 255), (150, 80, 235))
PINK = ((255, 130, 170), (255, 45, 100))
GRAY = ((160, 165, 175), (95, 100, 112))
TEAL = ((100, 225, 235), (40, 180, 200))
YELLOW = ((255, 225, 80), (255, 180, 0))

# png name -> (glyph svg, gradient)
TILES = {
    "airplay": ("airplay-page-icon.svg", BLUE),
    "album": ("album.svg", GREEN),
    "album_artist": ("artist-album.svg", RED),
    "all": ("list-music.svg", BLUE),
    "artist": ("artist.svg", PINK),
    "audiobook-author": ("artist.svg", PINK),
    "audiobook-continue": ("play.svg", RED),
    "audiobook-library": ("book-headphones.svg", BLUE),
    "audiobook-series": ("files-audiobook.svg", GREEN),
    "audiobooks": ("book-headphones.svg", ORANGE),
    "bluetooth": ("bluetooth.svg", BLUE),
    "dac": ("equalizer.svg", PURPLE),
    "dlna": ("dlna-quick.svg", PURPLE),
    "ebook": ("files-book.svg", ORANGE),
    "explorer": ("folder.svg", BLUE),
    "file-explorer": ("folder.svg", BLUE),
    "favourites": ("star-filled.svg", YELLOW),
    "flappy-bird": ("files-gamepad.svg", GREEN),
    "gearboy": ("files-gamepad.svg", GRAY),
    "genre": ("genre.svg", ORANGE),
    "metronome": ("play-speed.svg", GRAY),
    "more": ("grip-horizontal.svg", GRAY),
    "most-played": ("history.svg", ORANGE),
    "music": ("music-note.svg", RED),
    "playlist": ("list-music.svg", PINK),
    "podcast": ("podcast-list.svg", PURPLE),
    "radio": ("radio-player.svg", RED),
    "settings": ("gear", GRAY),
    "sonixlink": ("sonixlink-status.svg", TEAL),
    "streaming": ("audio-waveform.svg", PINK),
    "wifi-settings": ("wifi.svg", BLUE),
    "wifi-transfer": ("wifi-transfer-quick.svg", GREEN),
    "wireless": ("wifi.svg", BLUE),
    "year": ("calendar", RED),
    "notes": ("notes", YELLOW),
    "photos": ("image.svg", PINK),
    "calendar_app": ("calendar", RED),
    "game2048": ("grid", ORANGE),
    "snake": ("snake", GREEN),
    "calculator": ("calculator", ORANGE),
}

# Lucide settings (gear) and calendar, inline: not in assets/icons.
GEAR = ('<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24" fill="none" stroke="#fff" stroke-width="2" '
        'stroke-linecap="round" stroke-linejoin="round"><path d="M12.22 2h-.44a2 2 0 0 0-2 2v.18a2 2 0 0 1-1 1.73l-.43.25a2 2 0 0 1-2 0l-.15-.08a2 2 0 0 0-2.73.73l-.22.38a2 2 0 0 0 .73 2.73l.15.1a2 2 0 0 1 1 1.72v.51a2 2 0 0 1-1 1.74l-.15.09a2 2 0 0 0-.73 2.73l.22.38a2 2 0 0 0 2.73.73l.15-.08a2 2 0 0 1 2 0l.43.25a2 2 0 0 1 1 1.73V20a2 2 0 0 0 2 2h.44a2 2 0 0 0 2-2v-.18a2 2 0 0 1 1-1.73l.43-.25a2 2 0 0 1 2 0l.15.08a2 2 0 0 0 2.73-.73l.22-.39a2 2 0 0 0-.73-2.73l-.15-.08a2 2 0 0 1-1-1.74v-.5a2 2 0 0 1 1-1.74l.15-.09a2 2 0 0 0 .73-2.73l-.22-.38a2 2 0 0 0-2.73-.73l-.15.08a2 2 0 0 1-2 0l-.43-.25a2 2 0 0 1-1-1.73V4a2 2 0 0 0-2-2z"/><circle cx="12" cy="12" r="3"/></svg>')
NOTES = ('<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24" fill="none" stroke="#fff" stroke-width="2" '
         'stroke-linecap="round" stroke-linejoin="round"><path d="M15 2H6a2 2 0 0 0-2 2v16a2 2 0 0 0 2 2h12a2 2 0 0 0 2-2V7Z"/>'
         '<path d="M14 2v4a2 2 0 0 0 2 2h4"/><path d="M10 9H8"/><path d="M16 13H8"/><path d="M16 17H8"/></svg>')
CALC = ('<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24" fill="none" stroke="#fff" stroke-width="2" '
        'stroke-linecap="round" stroke-linejoin="round"><rect width="16" height="20" x="4" y="2" rx="2"/>'
        '<line x1="8" x2="16" y1="6" y2="6"/><line x1="16" x2="16" y1="14" y2="18"/><path d="M16 10h.01"/><path d="M12 10h.01"/>'
        '<path d="M8 10h.01"/><path d="M12 14h.01"/><path d="M8 14h.01"/><path d="M12 18h.01"/><path d="M8 18h.01"/></svg>')
GRID = ('<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24" fill="none" stroke="#fff" stroke-width="2" '
        'stroke-linecap="round" stroke-linejoin="round"><rect width="18" height="18" x="3" y="3" rx="2"/><path d="M3 9h18"/>'
        '<path d="M3 15h18"/><path d="M9 3v18"/><path d="M15 3v18"/></svg>')
SNAKE = ('<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24" fill="none" stroke="#fff" stroke-width="2.4" '
         'stroke-linecap="round" stroke-linejoin="round"><path d="M5 20h9a4 4 0 0 0 0-8H9a4 4 0 0 1 0-8h9"/>'
         '<path d="M18 4l2.5 0" /><circle cx="20.5" cy="4" r=".6"/></svg>')
CAL = ('<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24" fill="none" stroke="#fff" stroke-width="2" '
       'stroke-linecap="round" stroke-linejoin="round"><path d="M8 2v4M16 2v4"/><rect width="18" height="18" x="3" y="4" rx="2"/><path d="M3 10h18"/></svg>')


def squircle_mask(n=5.0):
    s = OUT * SS
    m = Image.new("L", (s, s), 0)
    px = m.load()
    r = s / 2
    for y in range(s):
        dy = abs((y + .5 - r) / r)
        # solve |x|^n + |y|^n <= 1 for the row's half-width
        v = 1 - dy ** n
        if v <= 0:
            continue
        hw = v ** (1 / n)
        x0 = int(r - hw * r); x1 = int(r + hw * r)
        for x in range(max(x0, 0), min(x1, s)):
            px[x, y] = 255
    return m


MASK = squircle_mask()


def glyph(name):
    if name == "gear":
        svg = GEAR
    elif name == "calendar":
        svg = CAL
    elif name == "notes":
        svg = NOTES
    elif name == "grid":
        svg = GRID
    elif name == "snake":
        svg = SNAKE
    elif name == "calculator":
        svg = CALC
    else:
        p = os.path.join(ICONS, name)
        if not os.path.exists(p):
            return None
        svg = open(p).read().replace("currentColor", "#fff")
    size = int(OUT * 0.58 * SS)
    png = cairosvg.svg2png(bytestring=svg.encode(), output_width=size, output_height=size)
    return Image.open(io.BytesIO(png)).convert("RGBA")


def make(name, svg, grad):
    s = OUT * SS
    bg = Image.new("RGBA", (s, s))
    d = ImageDraw.Draw(bg)
    for y in range(s):
        t = y / (s - 1)
        d.line([(0, y), (s, y)], fill=tuple(int(grad[0][i] + (grad[1][i] - grad[0][i]) * t) for i in range(3)) + (255,))
    g = glyph(svg)
    if g is None:
        print("missing glyph", svg, "for", name)
        return False
    # soft drop shadow under the glyph, like SF Symbols on a tile
    sh = Image.new("RGBA", (s, s), (0, 0, 0, 0))
    gx, gy = (s - g.width) // 2, (s - g.height) // 2
    a = g.split()[3].point(lambda v: int(v * 0.25))
    sh.paste((0, 0, 0, 255), (gx, gy + 3 * SS), a)
    sh = sh.filter(ImageFilter.GaussianBlur(2 * SS))
    bg = Image.alpha_composite(bg, sh)
    bg.alpha_composite(g, (gx, gy))
    out = Image.new("RGBA", (s, s), (0, 0, 0, 0))
    out.paste(bg, (0, 0), MASK)
    out.resize((OUT, OUT), Image.LANCZOS).save(os.path.join(ICONS, name + ".png"))
    return True


# Brand tiles: the supplied badge artwork on a dark squircle (nothing redrawn).
BRAND = {"tidal": ("tidal-badge.png", 0.80), "qobuz": ("qobuz-badge.png", 0.78)}


def make_brand(name, src, frac):
    s = OUT * SS
    bg = Image.new("RGBA", (s, s))
    d = ImageDraw.Draw(bg)
    for y in range(s):
        t = y / (s - 1)
        v = int(40 * (1 - t))
        d.line([(0, y), (s, y)], fill=(v, v, v + 2, 255))
    art = Image.open(os.path.join(ICONS, src)).convert("RGBA")
    size = int(s * frac)
    art = art.resize((size, size), Image.LANCZOS)
    bg.alpha_composite(art, ((s - size) // 2, (s - size) // 2))
    out = Image.new("RGBA", (s, s), (0, 0, 0, 0))
    out.paste(bg, (0, 0), MASK)
    out.resize((OUT, OUT), Image.LANCZOS).save(os.path.join(ICONS, name + ".png"))


if __name__ == "__main__":
    ok = sum(make(n, *v) for n, v in TILES.items())
    for n, (src, frac) in BRAND.items():
        make_brand(n, src, frac)
    print(f"{ok}/{len(TILES)} tiles redrawn, {len(BRAND)} brand tiles")
