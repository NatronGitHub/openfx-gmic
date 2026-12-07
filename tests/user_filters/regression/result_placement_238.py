"""Regression test of #238: a result without a position of its own grows up from Source's bottom.

https://github.com/NatronGitHub/openfx-gmic/issues/238: results larger than Source grew downward
from Source's top edge (Upscale Scale2x's region of definition in Natron). With Resize Mode Dynamic,
the default, a result with no layout (no pos, G'MIC's default pos(0,0), or a "+" copy's name) must
be placed at Source's bottom-left corner (result_placement_238.gmic): User File Taller, twice
Source's height, must have its top half red at the top, also on a Source that doesn't start at 0,0;
User File Layer Name and User File Copy must have the result's size there; with Fixed (Inplace) and
Downsample 1/2, Taller gives Source's rectangle with the same placement cropped (green).
(functional/result_size.py checks the other results' size and placement.)
"""
import harness

# (the values of the harness.GeometryCase fields, short for the table)
AT_SOURCE_BOTTOM, EXACT, NO_PROBE, SPLIT = harness.AT_SOURCE_BOTTOM, harness.EXACT, harness.NO_PROBE, harness.SPLIT
OFFSET_SOURCE = harness.OFFSET_SOURCE
GEOMETRY_CASES = [harness.GeometryCase(*case) for case in [
    # taller than Source, its top half red: the output's top half
    ('eu.gmic.UserFileTaller', [], (1.0, 2.0, AT_SOURCE_BOTTOM), SPLIT, False, EXACT, '0'),
    ('eu.gmic.UserFileTaller', OFFSET_SOURCE, (1.0, 2.0, AT_SOURCE_BOTTOM), SPLIT, False, EXACT, '0'),
    # G'MIC's default pos(0,0) (gui_set_layer_name), and a "+" copy (named Source_c1): no layout
    ('eu.gmic.UserFileLayerName', [], (2.0, 2.0, AT_SOURCE_BOTTOM), (1.0, 1.0, 0.0, 1.0), False, EXACT, '0'),
    ('eu.gmic.UserFileCopy', [], (2.0, 1.5, AT_SOURCE_BOTTOM), (0.0, 1.0, 1.0, 1.0), False, EXACT, '0'),
    # Fixed (Inplace) and Downsample 1/2: Source's rectangle, Dynamic's placement cropped: Taller's
    # bottom half (green)
    ('eu.gmic.UserFileTaller', ['-s', 'Resize Mode=0'], (1.0, 1.0, (0, 0)), (0.0, 1.0, 0.0, 1.0), False, NO_PROBE, '0'),
    ('eu.gmic.UserFileTaller', ['-s', 'Resize Mode=2'], (1.0, 1.0, (0, 0)), (0.0, 1.0, 0.0, 1.0), False, NO_PROBE, '0'),
]]


def run(ctx):
    """Runs the checks of this case file (with the user filter file only, as functional/result_size.py).

    Args:
        ctx: the run's harness.Context.

    Returns:
        A list of problems, empty if every check passed.
    """
    if not ctx.user_file:
        return []
    return harness.check_geometry(ctx.host, ctx.plugins, ctx.work, GEOMETRY_CASES)
