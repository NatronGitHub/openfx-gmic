# openfx-gmic #341: the point handles of a sequence generator are shown, drawn and moved at its Input
# Frame, the frame whose parameter values the filter reads, whatever the viewer's frame; and the
# handles move as G'MIC-Qt's keypoints (openfx-supportext#340): a drag puts the centre under the pen,
# a click without a motion moves the centre to the click, and a point outside the image is drawn and
# picked at the nearest point of the image (with a dotted edge, in the screenshots).
# The user filter (test_gmic_point_input_frame.gmic) is in a Sequences folder, so the plug-in makes it
# a sequence generator, with an Input Frame. Its first point, Spot (white, G'MIC-Qt's first colormap
# colour), is keyed at frames 1 and 10; Input Frame is 1 and the viewer at frame 10. The handle must
# be drawn at the frame-1 value (white there, nothing white at the frame-10 value: frame 10 is
# past the filter's 2-frame sequence, whose output is transparent black there); a
# drag must change the frame-1 key only; a click beside the centre must move it there, in one undo
# step. Far (red), set outside the image on the right, must be picked on the image's right edge.
# Screenshots: $GMIC_TEST_OUT/gmic_point_input_frame_*.png.
from gmictest import *

PLUGIN = "eu.gmic.PointFrameTest"
WHITE = (255, 255, 255)
TOL = 12  # 8-bit levels


def param_labelled(node, label):
    """The parameter of node whose label is label (or whose script name is label, with "_" or
    nothing for its spaces): the plug-in's own parameters have no fixed Natron script name."""
    for p in node.getParams():
        if p.getLabel() == label or p.getScriptName() in (label, label.replace(" ", "_"), label.replace(" ", "")):
            return p
    check(False, "no parameter labelled %r among %r" % (label, [p.getScriptName() for p in node.getParams()]))


def keys(param):
    """The (x, y) values of param at frames 1 and 10."""
    return tuple((param.getValueAtTime(t, 0), param.getValueAtTime(t, 1)) for t in (1, 10))


app.getProjectParam("frameRange").set(1, 20)
node, source = open_gmic(app, PLUGIN)
v = viewer_with_coordinates(app)
input_frame = param_labelled(node, "Input Frame")
input_frame.setValue(1)
rod = source.getRegionOfDefinition(1, 0)
print("Source %r" % ((rod.left(), rod.bottom(), rod.right(), rod.top()),))
spot = node.getParam("Spot")
check(spot is not None, "no parameter Spot")
a = (rod.left() + 0.3 * (rod.right() - rod.left()), rod.bottom() + 0.4 * (rod.top() - rod.bottom()))
b = (rod.left() + 0.7 * (rod.right() - rod.left()), rod.bottom() + 0.7 * (rod.top() - rod.bottom()))
a = (float(round(a[0])), float(round(a[1])))
b = (float(round(b[0])), float(round(b[1])))
for t, p in ((1, a), (10, b)):
    spot.setValueAtTime(p[0], t, 0)
    spot.setValueAtTime(p[1], t, 1)
app.timelineSetTime(10)
wait_idle(120.0)
check(app.timelineGetTime() == 10, "the timeline is at %r, not 10" % (app.timelineGetTime(),))
pen_away(app, node)
px = 1.0 / zoom(app)
save_viewer("gmic_point_input_frame_1_at_frame_10")
k0 = keys(spot)
print("keys (frame 1, frame 10) before: %r" % (k0,))
at_a, at_b = pixel(*a), pixel(*b)
print("viewer at frame 10: pixel at the frame-1 value %r: %r; at the frame-10 value %r: %r" % (a, at_a, b, at_b))
check(colour_close(at_a, WHITE, TOL), "no white handle at Spot's Input Frame (frame 1) value %r: %r" % (a, at_a))
check(not colour_close(at_b, WHITE, TOL), "a white handle at Spot's frame-10 value %r: %r" % (b, at_b))

# a drag from the frame-1 value: the centre goes under the pen, the frame-1 key changes, not frame 10's
c = nearest_widget_pixel(v, a[0] + 120.0, a[1] - 60.0)
drag_point(a[0], a[1], c[0], c[1], steps=8)
wait_idle(120.0)
k1 = keys(spot)
print("after the drag to %r: keys %r" % (c, k1))
check_close(k1[0][0], c[0], px, "frame-1 x after the drag")
check_close(k1[0][1], c[1], px, "frame-1 y after the drag")
check(k1[1] == k0[1], "the drag changed the frame-10 key: %r, was %r" % (k1[1], k0[1]))

# a click 4 screen pixels right of the centre, without a motion: the centre goes to the click
d = nearest_widget_pixel(v, k1[0][0] + 4 * px, k1[0][1])
NatronGuiTest.penEvent(VIEWER, "move", d[0], d[1], "none")
NatronGuiTest.penEvent(VIEWER, "press", d[0], d[1], "left")
NatronGuiTest.penEvent(VIEWER, "release", d[0], d[1], "left")
wait_idle(120.0)
k2 = keys(spot)
print("after the click at %r: keys %r" % (d, k2))
check_close(k2[0][0], d[0], px, "frame-1 x after the click")
check_close(k2[0][1], d[1], px, "frame-1 y after the click")
check(k2[0] != k1[0], "the click did not move the point (%r)" % (k2[0],))
check(k2[1] == k0[1], "the click changed the frame-10 key: %r" % (k2[1],))
pen_away(app, node)
NatronGuiTest.sendKey(VIEWER, "Ctrl+Z")
wait_idle(120.0)
k3 = keys(spot)
print("after one undo: keys %r" % (k3,))
check(k3[0] == k1[0], "one undo after the click gives %r, expected %r (after the drag)" % (k3[0], k1[0]))

# Far outside the image, on the right: drawn and picked at the image's right edge
far = node.getParam("Far")
check(far is not None, "no parameter Far")
outside = (rod.right() + 300.0, (rod.bottom() + rod.top()) / 2.0)
far.setValue(outside[0], 0)
far.setValue(outside[1], 1)
wait_idle(120.0)
pen_away(app, node)
save_viewer("gmic_point_input_frame_outside")
edge = nearest_widget_pixel(v, rod.right(), outside[1])
inside = nearest_widget_pixel(v, rod.right() - 200.0, outside[1] + 50.0)
drag_point(edge[0], edge[1], inside[0], inside[1], steps=6)
wait_idle(120.0)
f1 = point(node, "Far")
print("Far: set to %r; dragged from the edge %r to %r: %r" % (outside, edge, inside, f1))
check_close(f1[0], inside[0], px, "Far x after a drag from the image's edge")
check_close(f1[1], inside[1], px, "Far y after a drag from the image's edge")
save_viewer("gmic_point_input_frame_end")
