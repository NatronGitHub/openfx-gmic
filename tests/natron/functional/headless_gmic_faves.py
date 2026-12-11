# openfx-gmic #185, headless (NatronRenderer -t): G'MIC-Qt's faves in the Fave choice, on Natron.
# The filters are those of headless_gmic_faves.gmic, loaded from the user filter file
# $HOME/.config/gmic/gmic_ofx.gmic, and the faves those of headless_gmic_faves.json, in
# $HOME/.config/gmic/gmic_qt_faves.json (run_tests.sh installs both). Natron has dynamic choices:
# each new node reads the faves file again, so a fave added after Natron loaded the plug-in is in
# the options of a new node. Picking a fave sets the parameters, the choice goes back to "-", and
# the status run that follows sets the visibilities: Added (Mode On) hides Level, then Bright
# (Mode Off) shows it again.
import json
import os

from NatronEngine import natron
from natronheadless import Skipped, check, run

PLUGIN = "eu.gmic.UserFileFavesEdit"
NO_FAVES = "eu.gmic.UserFileFavesNone"
SOURCES = ("net.natron.test.Generator", "net.sf.openfx.ConstantPlugin")
FAVES = os.path.join(os.environ.get("HOME", ""), ".config", "gmic", "gmic_qt_faves.json")


def options(node):
    """The options of the node's Fave choice."""
    p = node.getParam("Fave")
    return [p.getOption(i) for i in range(p.getNumOptions())]


def values(node):
    """{name: value} of the Fave choice and the filter's parameters."""
    return dict((n, node.getParam(n).getValue()) for n in ("Fave", "Mode", "Level", "Steps", "Label"))


def main(app):
    ids = natron.getPluginIDs()
    check(PLUGIN in ids, "%s not found: GMICn.ofx.bundle not on OFX_PLUGIN_PATH (%s), or the user filter file "
          "not loaded (HOME=%s)" % (PLUGIN, os.environ.get("OFX_PLUGIN_PATH", ""), os.environ.get("HOME")))
    sources = [p for p in SOURCES if p in ids]
    if not sources:
        raise Skipped("no generator among %r" % (SOURCES,))
    gen = app.createNode(sources[0])
    # a fave added after the plug-in was loaded (it read the file then): in the options of a new node
    with open(FAVES, encoding="utf-8") as f:
        faves = json.load(f)
    faves.append(dict(faves[0], Name="Added", defaultParameters=["1", "0.4", "2", "added"]))
    with open(FAVES, "w", encoding="utf-8") as f:
        json.dump(faves, f)
    node = app.createNode(PLUGIN)
    check(node is not None, "createNode(%s) failed" % PLUGIN)
    node.connectInput(0, gen)
    got = options(node)
    print("options: %r" % (got,))
    check(got == ["-", "Added", "Bright"], "options %r, expected ['-', 'Added', 'Bright'] (read again, sorted)" % (got,))
    check(node.getParam("Fave").getIsVisible(), "Fave is hidden on a filter with faves")
    none = app.createNode(NO_FAVES)
    check(none is not None, "createNode(%s) failed" % NO_FAVES)
    check(not none.getParam("Fave").getIsVisible(), "Fave is visible on a filter without faves")

    node.getParam("Fave").setValue(1)  # Added
    v = values(node)
    print("after Added: %r, Level visible %r" % (v, node.getParam("Level").getIsVisible()))
    check(v["Fave"] == 0, "Fave %r, expected 0 (back to '-')" % (v["Fave"],))
    check(v["Mode"] == 1 and abs(v["Level"] - 0.4) < 1e-6 and v["Steps"] == 2 and v["Label"] == "added",
          "Added: values %r" % (v,))
    check(not node.getParam("Level").getIsVisible(), "Added (Mode On): Level visible, expected hidden by the status")

    # after Added, which hid Level: the status run after Bright shows it again
    node.getParam("Fave").setValue(2)  # Bright
    v = values(node)
    print("after Bright: %r, Level visible %r" % (v, node.getParam("Level").getIsVisible()))
    check(v["Fave"] == 0, "Fave %r, expected 0 (back to '-')" % (v["Fave"],))
    check(v["Mode"] == 0 and abs(v["Level"] - 0.9) < 1e-6 and v["Steps"] == 8 and v["Label"] == "bright",
          "Bright: values %r" % (v,))
    check(node.getParam("Level").getIsVisible(), "Bright (Mode Off): Level still hidden, expected shown again by the status")


run(main)
