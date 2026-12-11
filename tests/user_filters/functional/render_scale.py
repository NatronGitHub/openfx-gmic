"""Renders at a render scale (#179), and point defaults on a host without normalised defaults (#221).

User File Render Scale (render_scale.gmic), whose preview factor ends with "+", is rendered at render
scales 1 and 0.5 (https://github.com/NatronGitHub/openfx-gmic/issues/179), on an input that hostDemo
makes in canonical coordinates. At 0.5, the output must be half the size of the scale-1 output, with
the same region of definition, and G'MIC must get the same percentages for a point (the plug-in
converts it with the render scale) and a preview area of the image's size. This checks the scaled
render, not the rule that picks the filters that accept a render scale: hostDemo is not Natron, and
the plug-in accepts every render scale there. It is also rendered with its default point on hostDemo
--no-normalised-defaults, a host without kOfxParamPropDefaultCoordinateSystem that gives the
normalised default as is, as DaVinci Resolve (#221): the plug-in must convert it with the project
size, so that the point and the output are those of a host that converts it (hostDemo by default);
also after the user sets the raw default again (hostDemo's -s Spot=0.5,0.5, as a Reset on that host).
"""
import render_plugins
import harness


# rendered at render scales 1 and harness.RENDER_SCALE (#179): its preview factor ends with "+"
SCALE_PLUGIN = 'eu.gmic.UserFileRenderScale'
# its input, made by hostDemo in canonical coordinates (a file input's pixels are pixels at the
# render scale), and its point, in canonical coordinates: 25% from the left, 75% from the top
SCALE_ARGS = ['-i', 'Source=rod:0,0,160,120', '-s', 'Spot=40,30']
SCALE_EXPECTED = (0.25, 0.75, 1.0)


def render_scaled(host, plugins, work, scale):
    """Renders SCALE_PLUGIN at a render scale, on its SCALE_ARGS input and point.

    Args:
        host: the path of hostDemo.
        plugins: the directory with GMICn.ofx.bundle.
        work: the work directory, with the user file installed.
        scale: the render scale.

    Returns:
        (problem, report): a problem (None if it rendered), and the first render of the parsed
        report (an empty dict if there is none).
    """
    result = render_plugins.render(host, ['--scale', str(scale)] + SCALE_ARGS, plugins, work,
                                   harness.TIMEOUT, (SCALE_PLUGIN, harness.CONTEXT, []))
    if result.problem:
        return '%s %s' % (result.problem, ' '.join(result.errors)), {}
    return None, harness.first_render(result.report)


def check_render_scale(host, plugins, work):
    """Renders SCALE_PLUGIN at scales 1 and RENDER_SCALE, and compares them (#179).

    Both outputs must be SCALE_EXPECTED, i.e. the same point percentages and a preview area of
    the image's size; at RENDER_SCALE, the output is the scale-1 size times RENDER_SCALE, with the
    same region of definition (canonical coordinates).

    Args:
        host: the path of hostDemo.
        plugins: the directory with GMICn.ofx.bundle.
        work: the work directory, with the user file installed.

    Returns:
        A list of problems, empty if both renders are right.
    """
    problems, renders = [], {}
    for scale in (1, harness.RENDER_SCALE):
        problem, render = render_scaled(host, plugins, work, scale)
        if problem:
            problems.append('at scale %s: %s' % (scale, problem))
            continue
        renders[scale] = render
        problems += ['at scale %s: %s' % (scale, p)
                     for p in harness.check_output({'renders': [render]}, SCALE_EXPECTED)]
    if len(renders) == 2:
        full, scaled = renders[1], renders[harness.RENDER_SCALE]
        out1, out2 = full.get('output') or {}, scaled.get('output') or {}
        width = round((out1.get('w') or 0) * harness.RENDER_SCALE)
        height = round((out1.get('h') or 0) * harness.RENDER_SCALE)
        if (out2.get('w'), out2.get('h')) != (width, height):
            problems.append('at scale %s: the output is %sx%s, expected %dx%d (%sx%s at scale 1)'
                            % (harness.RENDER_SCALE, out2.get('w'), out2.get('h'), width, height,
                               out1.get('w'), out1.get('h')))
        rod1 = harness.output_rod(full)
        rod2 = harness.output_rod(scaled)
        if not rod1 or rod2 != rod1:
            problems.append('at scale %s: the region of definition is %s, %s at scale 1'
                            % (harness.RENDER_SCALE, rod2, rod1))
    return ['%s: %s' % (SCALE_PLUGIN, p) for p in problems]


def check_normalised_defaults(host, plugins, work):
    """Renders SCALE_PLUGIN with its default point, with and without normalised defaults (#221).

    On hostDemo --no-normalised-defaults, the plug-in gets the point's normalised default as is,
    and must convert it as hostDemo does by default: the point's value and the output must be the
    same on both hosts, also after a user edit that sets the raw default again (a Reset there).
    Not covered: a project offset (hostDemo's is 0).

    Args:
        host: the path of hostDemo.
        plugins: the directory with GMICn.ofx.bundle.
        work: the work directory, with the user file installed.

    Returns:
        A list of problems, empty if both renders give the same point and output.
    """
    problems, results = [], []
    for args in ([], ['--no-normalised-defaults'],
                 ['--no-normalised-defaults', '-s', 'Spot=0.5,0.5']):
        name = '%s, default point%s' % (SCALE_PLUGIN, ', ' + ' '.join(args) if args else '')
        result = render_plugins.render(host, args, plugins, work, harness.TIMEOUT,
                                       (SCALE_PLUGIN, harness.CONTEXT, []))
        if result.problem:
            problems.append('%s: %s %s' % (name, result.problem, ' '.join(result.errors)))
            continue
        spot = (((result.report or {}).get('params') or {}).get('Spot') or {}).get('value')
        output = harness.first_render(result.report).get('output') or {}
        results.append((name, spot, output.get('min'), output.get('max')))
    if len(results) == 3:
        (name0, *expected) = results[0]
        for name1, *found in results[1:]:
            for what, e, f in zip(('Spot', 'the output minimum', 'the output maximum'),
                                  expected, found):
                if e is None or not harness.same_value(f, e):
                    problems.append('%s: %s is %r, %r with %s' % (name1, what, f, e, name0))
    if not problems:
        print('point defaults on a host without normalised defaults (#221): %r' % (results[0][1],))
    return problems


def run(ctx):
    """Runs the checks of this case file.

    Args:
        ctx: the run's harness.Context.

    Returns:
        A list of problems, empty if every check passed.
    """
    problems = check_render_scale(ctx.host, ctx.plugins, ctx.work)
    return problems + check_normalised_defaults(ctx.host, ctx.plugins, ctx.work)
