"""Regression test of #318: Downsample 1/N scales each result back by N, at its place.

https://github.com/NatronGitHub/openfx-gmic/issues/318: Resize Mode "Downsample 1/N" stretched
every result to Source's frame. User File Layer Fill's Layer -1 output (downsample_fill_318.gmic),
that layer at its place, must have the same pixels with Downsample 1/2, which scales each result
and its position back by 2, as with Fixed (Inplace). (result_size.py's Downsample 1/2 cases
check that Source's own result is not stretched either.)
"""
import os
import render_plugins
import harness

# the filter that fills each layer, rendered with Output Layer "Layer -1" with Layer -1 at each of
# harness.PLACE_LAYER_POSITIONS: with Downsample 1/2, whose sizes and offsets are exact, the output
# must have the same pixels as with Fixed (Inplace), Layer -1's magenta at its place
FILL_PLUGIN = 'eu.gmic.UserFileLayerFill'
FILL_ARGS = ['-s', 'Output Layer=2']
FILL_COLOR = harness.Padded((1.0, 0.0, 1.0, 1.0))
FIXED, DOWNSAMPLE_2 = 0, 2


def output_pixels(report, directory):
    """The pixels of the first output of a render.

    Args:
        report: the parsed report.json of the render.
        directory: the render's directory, with its output files.

    Returns:
        {'rgb': read_pfm() of the colour file, 'alpha': of the alpha file, if any}, or None if a
        file is missing or unreadable, or the render has no output file.
    """
    files = (harness.first_render(report).get('output') or {}).get('files') or []
    images = {}
    for f in files:
        image = render_plugins.read_pfm(os.path.join(directory, f))
        if image is None:
            return None
        images['alpha' if f.endswith('.alpha.pfm') else 'rgb'] = image
    return images or None


def run(ctx):
    """Renders FILL_PLUGIN with Layer -1 at each of harness.PLACE_LAYER_POSITIONS, Fixed and Downsample 1/2.

    Args:
        ctx: the run's harness.Context.

    Returns:
        A list of problems, empty if both renders of each position gave the same pixels.
    """
    problems = []
    for at in harness.PLACE_LAYER_POSITIONS:
        inputs = harness.layer_inputs(harness.PLACE_LAYER_FILE, at)
        pixels = {}
        for mode in (FIXED, DOWNSAMPLE_2):
            name = '%s, Layer -1 at %s, Resize Mode %d' % (FILL_PLUGIN, at, mode)
            result = render_plugins.render(ctx.host, inputs + FILL_ARGS + ['-s', 'Resize Mode=%d' % mode],
                                           ctx.plugins, ctx.work, harness.TIMEOUT,
                                           (FILL_PLUGIN, harness.CONTEXT, ['Source']))
            if result.problem:
                problems.append('%s: %s %s' % (name, result.problem, ' '.join(result.errors)))
                break
            problems += ['%s: %s' % (name, p) for p in harness.check_padded(result.report, FILL_COLOR.color)]
            pixels[mode] = output_pixels(result.report, render_plugins.work_dir(ctx.work, FILL_PLUGIN))
        else:
            if None in pixels.values():
                problems.append('%s, Layer -1 at %s: an output file is missing or unreadable' % (FILL_PLUGIN, at))
            elif pixels[DOWNSAMPLE_2] != pixels[FIXED]:
                problems.append('%s, Layer -1 at %s: the output with Downsample 1/2 is not the one with Fixed'
                                % (FILL_PLUGIN, at))
    if not problems:
        print('Downsample 1/N, a result at its place (#318): %d cases checked' % len(harness.PLACE_LAYER_POSITIONS))
    return problems
