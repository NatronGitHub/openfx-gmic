# openfx-gmic #319, headless (NatronRenderer -t): with Output Layer "Frame", the results that the
# plug-in keeps are those of the layer inputs at their place. Layer -1, a Constant of the same
# pixels at another place at frames 1 and 2 (an animated bottomLeft), must give a run of the filter
# at each place: before #319, the second frame reused the first frame's results.
# The filter is "User File Layer Moved" of headless_gmic_frame_cache.gmic (the user filter file,
# which run_tests.sh installs): each run writes layer-moved-<x>-<y>.txt in the current directory,
# Layer -1's pos(x,y) from Source's top-left corner, and outputs Source in red.
import glob
import os

from NatronEngine import natron
from natronheadless import check, require_plugins, run, set_option

PLUGIN = "eu.gmic.UserFileLayerMoved"
CONSTANT = "net.sf.openfx.ConstantPlugin"
DISK_CACHE = "fr.inria.built-in.DiskCache"
FORMAT = ("GmicTest", 960, 540)
LAYER_SIZE = (100, 50)
# Layer -1's bottom-left corner at frames 1 and 2 (canvas units, y up), and its pos(x,y) from
# Source's top-left corner (y down), as the filter writes it
PLACES = {1: ((100, 200), (100, 290)), 2: ((300, 200), (300, 290))}
# the filter's parameters (Natron's script names: blanks become "_"): Inputs All (Source and the
# layer inputs), Output Layer "Frame" (kOutputLayerFrame), and Resize Mode Fixed, which runs no
# probe (a probe would also write a file)
VALUES = {"Inputs": 1, "Output_Layer": 11, "Resize_Mode": 0}


def runs():
    """The places of Layer -1 that the filter ran with, as the names of the files it wrote."""
    return sorted(os.path.basename(f) for f in glob.glob("layer-moved-*.txt"))


def main(app):
    ids = natron.getPluginIDs()
    check(PLUGIN in ids, "%s not found: GMICn.ofx.bundle not on OFX_PLUGIN_PATH (%s), or the user filter file "
          "not loaded (HOME=%s)" % (PLUGIN, os.environ.get("OFX_PLUGIN_PATH", ""), os.environ.get("HOME")))
    require_plugins(CONSTANT, DISK_CACHE)
    format_name, width, height = FORMAT
    app.addFormat("%s %dx%d 1.0" % (format_name, width, height))
    app.getProjectParam("outputFormat").set(format_name)
    for f in glob.glob("layer-moved-*.txt"):
        os.remove(f)
    source = app.createNode(CONSTANT)
    layer = app.createNode(CONSTANT)
    set_option(layer, "extent", "size")
    layer.getParam("size").set(LAYER_SIZE[0], LAYER_SIZE[1])
    corner = layer.getParam("bottomLeft")
    for frame, ((x, y), _) in sorted(PLACES.items()):
        corner.setValueAtTime(x, frame, 0)
        corner.setValueAtTime(y, frame, 1)
    node = app.createNode(PLUGIN)
    check(node is not None, "createNode(%s) failed" % PLUGIN)
    node.connectInput(0, source)
    node.connectInput(1, layer)
    for name, value in sorted(VALUES.items()):
        node.getParam(name).setValue(value)
    cache = app.createNode(DISK_CACHE)
    cache.connectInput(0, node)
    expected = []
    for frame, (_, (x, y)) in sorted(PLACES.items()):
        app.render(cache, frame, frame)
        expected.append("layer-moved-%d-%d.txt" % (x, y))
        print("frame %d: runs %r" % (frame, runs()))
        check(runs() == sorted(expected), "frame %d: the filter ran with Layer -1 at %r, expected %r"
              % (frame, runs(), sorted(expected)))


run(main)
