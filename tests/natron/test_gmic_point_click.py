# openfx-gmic #341 (openfx-supportext#340): a point handle moves as G'MIC-Qt's keypoints do. A press off
# the handle's centre followed by a drag puts the centre under the pen (G'MIC-Qt's mouseMoveEvent sets
# the keypoint to the pen's position); a click without a drag moves the centre to the click
# (mouseReleaseEvent), in one undo step.
# Quadrangle's Top-Left Vertex (as in test_gmic_point_undo.py) is pressed 4 widget pixels right of and
# 3 below its centre (within the handle's pick distance, its radius 9 + 2 pixels), dragged, then
# clicked off its centre. The presses and releases are on widget pixels (see nearest_widget_pixel), so
# the expected values are exact up to the plug-in's rounding to the pixel. One Ctrl+Z must undo the
# click, a second one the drag.
from gmictest import *

PLUGIN = "eu.gmic.Quadrangle"
node, source = open_gmic(app, PLUGIN)
v = viewer_with_coordinates(app)
pen_away(app, node)
px = 1.0 / zoom(app)
p0 = point(node, "TopLeft_Vertex")
press = nearest_widget_pixel(v, p0[0] + 4 * px, p0[1] - 3 * px)
release = nearest_widget_pixel(v, press[0] + 150.0, press[1] - 100.0)
print("start %r, press at %r (%r from the centre), release at %r"
      % (p0, press, (press[0] - p0[0], press[1] - p0[1]), release))
drag_point(press[0], press[1], release[0], release[1], steps=10)
wait_idle(120.0)
p1 = point(node, "TopLeft_Vertex")
print("after the off-centre drag: %r" % (p1,))
# the centre under the pen: at the release, not offset by the press's 4, -3 pixels
check_close(p1[0], release[0], px, "x after the off-centre drag")
check_close(p1[1], release[1], px, "y after the off-centre drag")

click = nearest_widget_pixel(v, p1[0] - 3 * px, p1[1] + 4 * px)
print("click at %r (%r from the centre)" % (click, (click[0] - p1[0], click[1] - p1[1])))
NatronGuiTest.penEvent(VIEWER, "move", click[0], click[1], "none")
NatronGuiTest.penEvent(VIEWER, "press", click[0], click[1], "left")
NatronGuiTest.penEvent(VIEWER, "release", click[0], click[1], "left")
wait_idle(120.0)
p2 = point(node, "TopLeft_Vertex")
print("after the click: %r" % (p2,))
save_viewer("gmic_point_click")
check_close(p2[0], click[0], px, "x after the click")
check_close(p2[1], click[1], px, "y after the click")
check(p2 != p1, "a click without a drag did not move the point from %r" % (p1,))
pen_away(app, node)
NatronGuiTest.sendKey(VIEWER, "Ctrl+Z")
wait_idle(120.0)
u1 = point(node, "TopLeft_Vertex")
print("after one undo: %r" % (u1,))
check(u1 == p1, "one undo after the click gives %r, expected %r (after the drag)" % (u1, p1))
NatronGuiTest.sendKey(VIEWER, "Ctrl+Z")
wait_idle(120.0)
u2 = point(node, "TopLeft_Vertex")
print("after two undos: %r" % (u2,))
check(u2 == p0, "two undos give %r, expected %r (before the drag)" % (u2, p0))
