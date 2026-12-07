"""Regression test of #313: a button press on a large image gives the layer inputs their place.

https://github.com/NatronGitHub/openfx-gmic/issues/313: a press on a large image gave the layer
inputs their full-size offsets on the scaled preview image. User File Press Place's press
(press_place_313.gmic) must give the pos(x,y) and size of Layer -1, smaller than Source and
elsewhere, on the press's image: as it is, and on a large Source scaled down with Source, as
G'MIC-Qt's preview image.
"""
import harness

# User File Press Place's Layer -1 on the large Source: a harness.PRESS_LAYER_SIZE file at
# PRESS_LAYER_AT (hostDemo's pixels from the bottom-left corner of the 1800x1080-pixel
# harness.LARGE_SOURCE)
PRESS_PLACE_PLUGIN = 'eu.gmic.UserFilePressPlace'
PRESS_LAYER_AT = (450, 180)
BUTTON_CASES = (
    # the press's image has Layer -1 at its offset from Source: on the 160x120 input, as it is
    # (harness.PLACE_LAYER_FILE at the first of harness.PLACE_LAYER_POSITIONS); on that large image,
    # Layer -1 (450x225 pixels, 450 pixels right of Source's top-left corner and 675 down) is scaled
    # by the same 512/1800 as Source, its offset as well (as G'MIC-Qt: truncated, here exact)
    harness.ButtonCase(PRESS_PLACE_PLUGIN, 'Place',
                       harness.layer_inputs(harness.PLACE_LAYER_FILE, harness.PLACE_LAYER_POSITIONS[0]),
                       (0.0, 0.0, 1.0), {'X': 16, 'Y': 60, 'Width': 40, 'Height': 30}, {}, {}),
    harness.ButtonCase(PRESS_PLACE_PLUGIN, 'Place', harness.layer_inputs(harness.PRESS_LAYER_FILE, PRESS_LAYER_AT),
                       (0.0, 0.0, 1.0), {'X': 128, 'Y': 192, 'Width': 128, 'Height': 64}, {}, {}, True),
)


def run(ctx):
    """Runs the checks of this case file.

    Args:
        ctx: the run's harness.Context.

    Returns:
        A list of problems, empty if every check passed.
    """
    return harness.check_buttons(ctx.host, ctx.plugins, ctx.work, BUTTON_CASES)
