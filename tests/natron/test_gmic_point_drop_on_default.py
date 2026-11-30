# openfx-gmic #176/#223: a point dragged with its handle and dropped exactly on its default stays there.
# A point reset to its default (in the parameters) goes to its G'MIC default within Source, as
# Transform's center does; a drag must not be taken for such a reset.
# Poincaré Disk's Shift (non-burst, default 50 %, 50 %: (480, 270) in the 960x540 project) gets a
# Source twice as large (G'MIC Upscale [Scale2x]): connecting it moves Shift to Source's centre, read
# from Source's region of definition ((960, 540): it grows upwards from the bottom edge, #238, #250).
# Shift is then dragged back exactly onto (480, 270) and must stay there. The phases' times are
# printed: the renders are 1920x1080.
# To drop exactly on (480, 270), the last drag is made at zoom 1 around it. A dragged handle keeps
# the offset from where it was grabbed (#275): the value is Shift's value at the press plus the
# pen's motion, rounded to the pixel. The press is on the widget pixel nearest Shift (pen events
# have integer widget coordinates), and the release is that pixel moved by the default minus
# Shift rounded to the pixel, so the dropped value rounds exactly to the default, whatever
# Shift's fraction after the first drag.
# The test assumes that at zoom 1 a widget pixel (a Qt logical pixel, as the pen events have) is one
# canvas unit, so that the plug-in rounds Shift to the integer (the overlay's pixel scale,
# kOfxInteractPropPixelScale, is 1, and Coords::fround rounds to that power of ten). This holds on a
# HiDPI display too: Natron's viewer measures its zoom, its widget coordinates and the pixel scale in
# logical pixels.
import math
import time

from gmictest import *

t0 = time.monotonic()


def phase(what):
    print("%6.1f s: %s" % (time.monotonic() - t0, what))


PLUGIN = "eu.gmic.PoincarDisk"
UPSCALE = "eu.gmic.UpscaleScale2x"
require_gmic(UPSCALE)
gen = make_source(app)
up = app.createNode(UPSCALE)
up.connectInput(0, gen)
node, _ = open_gmic(app, PLUGIN, up)
phase("Poincare Disk on the upscaled Source, viewer fitted")
v = viewer_with_coordinates(app)
rod = up.getRegionOfDefinition(1, 0)
d = (FORMAT[1] / 2.0, FORMAT[2] / 2.0)  # the default (50 %, 50 %) in the project
start = point(node, "Shift")
print("Source %r, Shift %r" % ((rod.left(), rod.bottom(), rod.right(), rod.top()), start))
check(abs(rod.right() - rod.left() - 2 * FORMAT[1]) < 1, "%s did not double the width of Source: %r"
      % (UPSCALE, (rod.left(), rod.right())))
check_close(start[0], (rod.left() + rod.right()) / 2, 1, "Shift x at Source's centre")
check_close(start[1], (rod.bottom() + rod.top()) / 2, 1, "Shift y at Source's centre")

# 1: near the default, at the fit zoom
drag_point(start[0], start[1], d[0] + 20.0, d[1] + 20.0, steps=10)
wait_idle(120.0)
near = point(node, "Shift")
phase("first drag")
print("after the first drag: %r" % (near,))
# 2: at zoom 1 around the default, from the widget pixel nearest to it; the widget pixels may fall
# half a canvas pixel off the default (it depends on the widget's size): then move the centre by 0.5


def nearest_pixel():
    """(error, canvas position) of the widget pixel that maps nearest to the default."""
    w = v.canvasToWidget(d[0], d[1])
    best = None
    for wx in (int(w[0]) - 1, int(w[0]), int(w[0]) + 1):
        for wy in (int(w[1]) - 1, int(w[1]), int(w[1]) + 1):
            c = v.widgetToCanvas(wx, wy)
            e = max(abs(c[0] - d[0]), abs(c[1] - d[1]))
            if best is None or e < best[0]:
                best = (e, (c[0], c[1]))
    return best


v.setZoom(1.0)
for ox, oy in ((0.0, 0.0), (0.5, 0.0), (0.0, 0.5), (0.5, 0.5)):
    v.setCenter(d[0] + ox, d[1] + oy)
    wait_idle(120.0)
    best = nearest_pixel()
    if best[0] < 1e-6:
        break
phase("zoom 1 around the default")
print("zoom %r; drop at canvas %r (%g from the default)" % (zoom(app), best[1], best[0]))
check(best[0] < 1e-6, "no widget pixel maps to the default %r: the nearest is at %r" % (d, best[1]))
# the press: the widget pixel nearest Shift, where the viewer puts the press (Qt rounds the pen)
p0 = nearest_widget_pixel(v, near[0], near[1])
# Shift rounded to the pixel at zoom 1 (as the plug-in rounds it); near + (drop - p0) rounds to d
r = (math.floor(near[0] + 0.5), math.floor(near[1] + 0.5))
drop = (p0[0] + d[0] - r[0], p0[1] + d[1] - r[1])
print("press at canvas %r, release at %r" % (p0, drop))
drag_point(p0[0], p0[1], drop[0], drop[1], steps=5)
wait_idle(120.0)
end = point(node, "Shift")
phase("drop on the default")
print("after the drop on the default: %r" % (end,))
save_viewer("gmic_point_drop_on_default")
check(end != start, "Shift went back to Source's default %r after a drop on its default" % (start,))
check(end == d, "Shift dragged from %r to %r is at %r (expected exactly the default %r)" % (p0, drop, end, d))
