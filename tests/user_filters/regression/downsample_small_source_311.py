"""Regression test of #311: Downsample 1/N renders a Source narrower or shorter than N pixels.

https://github.com/NatronGitHub/openfx-gmic/issues/311: Resize Mode "Downsample 1/N" failed on a
Source narrower or shorter than N pixels. User File Larger (functional/result_size.gmic) must render
with Downsample 1/16 on Sources fewer than 16 pixels high or wide, which the filter gets at least 1
pixel high and wide. (No filter of its own.)
"""
import harness

# Sources fewer than 16 pixels high, or wide and high (canonical sizes; hostDemo makes them),
# rendered by User File Larger with Downsample 1/16: the filter gets at least 1x1 pixel, and the
# output is its red result resized to Source's size
LARGER_PLUGIN = 'eu.gmic.UserFileLarger'
SMALL_SOURCES = ['rod:0,0,1920,12', 'rod:0,0,10,10']
DOWNSAMPLE_16 = 5


def run(ctx):
    """Renders LARGER_PLUGIN on each of SMALL_SOURCES with Downsample 1/16.

    Args:
        ctx: the run's harness.Context.

    Returns:
        A list of problems, empty if every render gave its output.
    """
    problems = []
    for source in SMALL_SOURCES:
        found, _, _ = harness.render_report(ctx.host, ctx.plugins, ctx.work, LARGER_PLUGIN,
                                            ['-i', 'Source=' + source, '-s', 'Resize Mode=%d' % DOWNSAMPLE_16],
                                            (1.0, 0.0, 0.0), clips=())
        problems += ['%s, Source %s, Downsample 1/16: %s' % (LARGER_PLUGIN, source, p) for p in found]
    if not problems:
        print('Downsample 1/N, a small Source (#311): %d cases checked' % len(SMALL_SOURCES))
    return problems
