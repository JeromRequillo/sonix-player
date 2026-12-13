#!/usr/bin/env python3
"""Draws the six wallpapers (480x800 JPEG): soft overlapping glows of colour on
a dark ground, in the manner of a phone's own wallpapers. Run it to redraw them;
it prints the colour of the top strip of each, for the status bar to match.

    python3 tools/gen_wallpapers.py
"""
import os
import numpy as np
from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUTS = [os.path.join(ROOT, "assets", "wallpapers"),
        os.path.join(os.path.dirname(ROOT), "sonix-packer", "assets", "R1", "usr", "resource", "sonix", "wallpapers")]
W, H = 480, 800

# name: (ground, [(colour, x, y, radius, strength)])
DESIGNS = {
    "aurora": ((8, 8, 34), [((40, 100, 255), .15, .18, .55, 1.0), ((150, 70, 255), .85, .38, .50, 1.0),
                            ((255, 80, 170), .25, .70, .50, .95), ((30, 200, 235), .88, .90, .45, .9)]),
    "sunrise": ((28, 8, 40), [((255, 150, 40), .12, .92, .60, 1.0), ((255, 70, 115), .80, .72, .55, 1.0),
                              ((125, 60, 205), .50, .22, .55, .95), ((255, 205, 90), .02, 1.0, .35, .8)]),
    "lagoon": ((3, 18, 30), [((22, 205, 190), .20, .30, .55, .95), ((30, 115, 235), .85, .25, .55, 1.0),
                             ((70, 225, 145), .70, .85, .50, .85), ((20, 70, 180), .15, .90, .45, .9)]),
    "bloom": ((30, 5, 32), [((235, 45, 175), .22, .22, .55, 1.0), ((135, 65, 245), .85, .45, .55, 1.0),
                            ((255, 115, 100), .30, .85, .50, .95), ((70, 50, 200), .90, .95, .40, .8)]),
    "midnight": ((3, 5, 16), [((25, 55, 150), .50, .10, .60, .95), ((95, 55, 210), .50, .98, .60, 1.0),
                              ((35, 95, 190), .10, .60, .40, .6)]),
    "graphite": ((12, 12, 15), [((78, 80, 92), .20, .15, .60, .9), ((52, 54, 64), .85, .55, .60, .9),
                                ((88, 90, 100), .40, .98, .50, .8)]),
}


def render(ground, blobs):
    yy, xx = np.mgrid[0:H, 0:W].astype(np.float64)
    x = xx / W
    y = yy / H
    # a gentle swirl, so the glows are not plain ovals
    xs = x + 0.05 * np.sin(y * 5.0 + 1.0)
    ys = y + 0.04 * np.sin(x * 6.0)
    out = np.zeros((H, W, 3)) + np.array(ground, dtype=np.float64)
    for colour, cx, cy, radius, strength in blobs:
        d2 = ((xs - cx) * (W / H)) ** 2 + (ys - cy) ** 2
        w = np.exp(-d2 / (2 * (radius * 0.5) ** 2)) * strength
        out = out + (np.array(colour, dtype=np.float64) - out) * w[..., None] * 0.9
    # the top strip sinks a little, so the clock reads on any of them
    shade = 1.0 - 0.28 * np.clip(1 - y / 0.12, 0, 1)[..., None]
    out = out * shade
    out += np.random.default_rng(7).uniform(-1.2, 1.2, out.shape)  # dither: no banding
    return np.clip(out, 0, 255).astype(np.uint8)


if __name__ == "__main__":
    for d in OUTS:
        os.makedirs(d, exist_ok=True)
    for name, (ground, blobs) in DESIGNS.items():
        img = render(ground, blobs)
        top = img[8:44].reshape(-1, 3).mean(axis=0).astype(int)
        for d in OUTS:
            Image.fromarray(img).save(os.path.join(d, name + ".jpg"), quality=90, subsampling=0)
        print(f'{name}: top strip ({top[0]}, {top[1]}, {top[2]})')
