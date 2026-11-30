# openfx-gmic #282 (SupportExt 1e41f1f, #275): a point handle keeps the offset from where it was
# grabbed. A press off the handle's centre followed by a drag moves the point by the drag, without a
# jump to the press position; a click without a drag changes nothing and adds no undo step.
# Quadrangle's Top-Left Vertex (a burst point, as in test_gmic_point_undo.py) is pressed 4 widget
# pixels right of and 3 below its centre (within the handle's pick distance, its size 5 + 1 pixels),
# dragged, then clicked off its centre again. The press and the release are on widget pixels (see
# nearest_widget_pixel), so the expected value is exact up to the plug-in's rounding to the pixel.
# After the click, one Ctrl+Z must undo the drag: the click added no undo step.
from gmictest import *

PLUGIN = "eu.gmic.Quadrangle"
node, source = open_gmic(app, PLUGIN)
v = viewer_with_coordinates(app)
pen_away(app, node)
px = 1.0 / zoom(app)
p0 = point(node, "TopLeft_Vertex")
press = nearest_widget_pixel(v, p0[0] + 4 * px, p0[1] - 3 * px)
release = nearest_widget_pixel(v, press[0] + 150.0, press[1] - 100.0)
expected = (p0[0] + release[0] - press[0], p0[1] + release[1] - press[1])
print("start %r, press at %r (%r from the centre), release at %r, expected %r"
      % (p0, press, (press[0] - p0[0], press[1] - p0[1]), release, expected))
drag_point(press[0], press[1], release[0], release[1], steps=10)
wait_idle(120.0)
p1 = point(node, "TopLeft_Vertex")
print("after the off-centre drag: %r" % (p1,))
# a jump to the press position would put the point at the release, about 5 widget pixels from expected
check_close(p1[0], expected[0], px, "x after the off-centre drag")
check_close(p1[1], expected[1], px, "y after the off-centre drag")

click = nearest_widget_pixel(v, p1[0] - 3 * px, p1[1] + 4 * px)
print("click at %r (%r from the centre)" % (click, (click[0] - p1[0], click[1] - p1[1])))
NatronGuiTest.penEvent(VIEWER, "move", click[0], click[1], "none")
NatronGuiTest.penEvent(VIEWER, "press", click[0], click[1], "left")
NatronGuiTest.penEvent(VIEWER, "release", click[0], click[1], "left")
wait_idle(120.0)
p2 = point(node, "TopLeft_Vertex")
print("after the click: %r" % (p2,))
save_viewer("gmic_point_grab_offset")
check(p2 == p1, "a click without a drag moved the point from %r to %r" % (p1, p2))
pen_away(app, node)
NatronGuiTest.sendKey(VIEWER, "Ctrl+Z")
wait_idle(120.0)
u = point(node, "TopLeft_Vertex")
print("after one undo: %r" % (u,))
check(u == p0, "after the click, one undo gives %r, expected %r (before the drag): did the click add an undo step?"
      % (u, p0))
