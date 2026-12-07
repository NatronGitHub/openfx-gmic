"""Regression test of #310: Downsample 1/N keeps a layer input that is smaller or elsewhere.

https://github.com/NatronGitHub/openfx-gmic/issues/310: Resize Mode "Downsample 1/N" lost or
stretched a layer input that is smaller than Source or placed elsewhere. User File Layer Place
(downsample_place_310.gmic) shows where Layer -1, smaller than Source and elsewhere, is relative
to Source: the same with Resize Mode Dynamic, Downsample 1/2 and Downsample 1/4, which divide each
input's size and position by N.
"""
import harness

# the filter that shows where Layer -1 is relative to Source (0.5 + pos x and y over twice
# Source's size, width over Source's width), with Layer -1 a harness.PLACE_LAYER_SIZE image at each
# of harness.PLACE_LAYER_POSITIONS, the other layer inputs unconnected, and Inputs at All (#289):
# with Resize Mode Dynamic and every "Downsample 1/N" whose sizes and offsets are exact (each input
# and its pos divided by N, also a negative pos), the same output
PLACE_PLUGIN = 'eu.gmic.UserFileLayerPlace'
# (each case: its position, and the output)
PLACE_CASES = list(zip(harness.PLACE_LAYER_POSITIONS,
                       [(0.5 + 16 / 320.0, 0.5 + 60 / 240.0, 40 / 160.0),
                        (0.5 - 16 / 320.0, 0.5 + 60 / 240.0, 40 / 160.0)]))
PLACE_RESIZE_MODES = {'Dynamic': 1, 'Downsample 1/2': 2, 'Downsample 1/4': 3}


def run(ctx):
    """Renders PLACE_PLUGIN with Layer -1 at each of PLACE_CASES, with each of PLACE_RESIZE_MODES.

    Args:
        ctx: the run's harness.Context.

    Returns:
        A list of problems, empty if every render gave its output.
    """
    problems = []
    for at, expected in PLACE_CASES:
        inputs = harness.layer_inputs(harness.PLACE_LAYER_FILE, at)
        for name, mode in sorted(PLACE_RESIZE_MODES.items()):
            found, _, _ = harness.render_report(ctx.host, ctx.plugins, ctx.work, PLACE_PLUGIN,
                                                inputs + ['-s', 'Resize Mode=%d' % mode], expected)
            problems += ['%s, Layer -1 at %s, %s: %s' % (PLACE_PLUGIN, at, name, p) for p in found]
    if not problems:
        print('Downsample 1/N, a layer input elsewhere (#310): %d cases checked'
              % (len(PLACE_CASES) * len(PLACE_RESIZE_MODES)))
    return problems
