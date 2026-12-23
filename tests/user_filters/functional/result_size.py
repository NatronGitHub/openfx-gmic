"""The size and place of a result of another size than Source: the plug-in's prediction (#175, #228).

The result-size checks (https://github.com/NatronGitHub/openfx-gmic/issues/175) run only with the
user filter file (not with --update-file or --user-source: they don't depend on where the file
comes from). Their filters are in result_size.gmic. hostDemo reports multi-resolution support. With
OFX_GMIC_MULTIRES=0 (a test aid of the plug-in: it then acts as on a host without it), User File
Larger (Resize Mode Dynamic) and User File Smaller (Fixed) must be resized to Source's size, as
before #175, with no warning. The other checks render on hostDemo as it is, where the plug-in
predicts the result's size, as on Natron. With Resize Mode Dynamic, the default, User File Larger,
User File Smaller and User File Shifted must output the result's size, and the region of definition
its size and position: Shifted's pos(10,20) from Source's top-left corner, the others (no layout:
no pos) at Source's bottom-left corner (regression/result_placement_238.py checks that placement
with the results that #238 placed wrong); with Fixed (Inplace), Source's size and region of
definition, with the same placement cropped or padded, and so with Downsample 1/2 (#318: not
stretched to Source). No render may warn that the result doesn't match the output, except User
File Content Size, whose size depends on the pixels. User File Larger and User File Shifted are
also rendered at render scale 0.5: the output is half the scale-1 output; Larger's canonical region
of definition is the scale-1 one, and Shifted's pos(10,20), in pixels of the image G'MIC gets,
moves it twice as far in canonical coordinates. On a 1800x1080-pixel Source: rotations (User File
Rotate) and sizes in percent that are no exact fractions (User File Percent) must be predicted
within the plug-in's 1-pixel margin; Larger, Smaller and Shifted must be exact, with no margin; and
User File Frame Max (percent of max(w,h)), User File Area Size (sqrt(W*H)) and User File Product
(W*H/1024) must be confirmed at full size, exactly, all without a warning. User File Probe
Generator (4 s on the probes at most 64 pixels wide, 2 s on the others) must be measured at full
size after two small probes, not six (#228), which the plug-in logs: with a Size Prediction Limit
far above the probes' time, so that the check shows the plug-in's choice of probes, whatever the
host's speed (#398).
User File Frames and User File Pos Names, layouts, rendered with Output Layer "Frame", must be
placed the same, with no warning, when G'MIC keeps only the frame's result (over the plug-in's
limit, which the plug-in logs: OFX_GMIC_FRAME_CACHE_MB=0, and 1 MB on a 1920x1080 Source, where
only the render at full size is over it) as when it keeps them all (#253, #267). Pos Names'
results have names with odd pos() (blanks, signs, separators, bounds, a missing ')', past 255
characters): G'MIC, which reads them over the limit, must read them as the plug-in does.
User File Slow is slower than the plug-in's 10 s prediction budget on the probes (11 s), and
quick on the test's input: rendered at frames 0 and 1, its prediction must time out once, the
second query must not try again, and both outputs have Source's size (about 11 s).
User File Probe Fails fails on the plug-in's probes, User File Probe Slow is slow (11 s) only on
them, and both double the test's input (#228): rendered at frames 0 and 1 (two views each), the
first render must keep Source's size, cropped, with the warning that the size could not be
predicted, and the others must get twice Source's size, which the first render found, without a
warning (about 15 s). With its Size Prediction Limit at 100 s, far above the 11 s of its probes
(the automatic 10 s is below them; a slow host doesn't reach 100 s, #398), User File Probe Slow
must be predicted: twice Source's size from the first render, without a timeout or a warning
(about 12 s).
User File Probe Stuck is stuck for 30 s on the probes, where G'MIC sees that it was stopped only at
the end: the plug-in must give up about 2 s after its 10 s budget (its timeout line within
STUCK_BOUND of hostDemo's start, not after 30 s), its first render keep Source's size, and
hostDemo exit cleanly, its unload waiting for the run that goes on (STUCK_JOINED: about 30 s); the
same on the large Source, where its timed-out small probe sends the prediction to the fallback at
full size: that fallback is a plain timeout (the render's warning tells to raise Size Prediction
Limit), not one capped by the prediction's own run still going (STILL_GOING_NOTE).
On an input that hostDemo says is opaque, User File Probe Slow must time out once: the run that
finds whether the output is opaque is the size prediction's first probe (about 12 s).
User File Larger and User File Smaller are also rendered on hostDemo --ofx11 (#259), a host that
has no multi-resolution itself: it pads Source to its project frame and forces the output's size
and region of definition to it. The plug-in's part is a uniform output (its result resized to the
frame) and no note of a refined or confirmed prediction.
"""
import collections
import math
import render_plugins
import harness


# Output Layer "Frame", at Log Verbosity Level 1, for FRAME_SELECTED_NOTE
FRAME_ARGS = ['-s', 'Output Layer=11']
FRAME_VERBOSE_ARGS = FRAME_ARGS + ['-s', 'Log Verbosity=1']
OVER_AT_FULL_SIZE = {'OFX_GMIC_FRAME_CACHE_MB': '1'}
FRAMES_PLUGIN = 'eu.gmic.UserFileFrames'
MAGENTA = (1.0, 0.0, 1.0, 1.0)
# User File Pos Names: the pos that the plug-in reads (imagePosOf) in each result's name, in the
# filter's order (result_size.gmic), as in GEOMETRY_CASES; the results are a layout, so a name
# without a valid pos is at Source's top-left corner (0, 0)
POS_NAMES_PLUGIN = 'eu.gmic.UserFilePosNames'
POS_NAMES = [
    (-3, 4),  # 'pos( -3;+4)': strtol skips the blank, takes a sign, any one character between
    (3, 4),  # 'pos(3, 4)'
    (0, 0),  # 'pos(3,4': no ')'
    (0, 0),  # 'pos(1000001,1)': out of bounds
    (1000000, -1000000),  # the bounds
    (0, 0),  # 'pos(+,1)': no digits
    (1, 2),  # 'x pos(1,2) pos(7,8)': the first one
    (0, -7),  # 'pos(-0,-7)'
    (0, 0),  # 'pos(5)'
    (0, 0),  # 'pos(5,)'
    (0, 0),  # 'pos(5,6 )': a blank before ')'
    (2, 3),  # 'pos(<tab>2x3)'
    (9, 9),  # 240 characters, then 'pos(9,9)'
    (0, 0),  # 250 characters, then 'pos(9,9)': past the 255 characters that the plug-in gets
    (6, 7),  # 'x,{pos(6,7)}'
    (0, 0),  # 'pos(6,{7)'
    (0, 0),  # 'pos(0,0)'
]
# (the values of the harness.GeometryCase fields, short for the table)
AT_SOURCE_BOTTOM, EXACT, NO_PROBE = harness.AT_SOURCE_BOTTOM, harness.EXACT, harness.NO_PROBE
Padded, OFFSET_SOURCE, LARGE_SOURCE_ARGS = harness.Padded, harness.OFFSET_SOURCE, harness.LARGE_SOURCE_ARGS
OVER_LIMIT, FRAME_SELECTED_NOTE = harness.OVER_LIMIT, harness.FRAME_SELECTED_NOTE
GEOMETRY_CASES = [
    ('eu.gmic.UserFileLarger', [], (2.0, 1.5, AT_SOURCE_BOTTOM), (1.0, 0.0, 0.0, 1.0), False, EXACT, '0'),
    ('eu.gmic.UserFileSmaller', [], (0.5, 0.25, AT_SOURCE_BOTTOM), (0.0, 1.0, 0.0, 1.0), False, EXACT, '0'),
    ('eu.gmic.UserFileShifted', [], (1.0, 1.0, (10, 20)), (0.0, 0.0, 1.0, 1.0), False, EXACT, '0'),
    ('eu.gmic.UserFileLarger', OFFSET_SOURCE, (2.0, 1.5, AT_SOURCE_BOTTOM), (1.0, 0.0, 0.0, 1.0), False, EXACT, '0'),
    ('eu.gmic.UserFileShifted', OFFSET_SOURCE, (1.0, 1.0, (10, 20)), (0.0, 0.0, 1.0, 1.0), False, EXACT, '0'),
    # Fixed (Inplace): Source's rectangle, Dynamic's placement cropped or padded: Shifted moved by
    # its pos (Taller: regression/result_placement_238.py)
    ('eu.gmic.UserFileLarger', ['-s', 'Resize Mode=0'], (1.0, 1.0, (0, 0)), (1.0, 0.0, 0.0, 1.0), False, NO_PROBE, '0'),
    ('eu.gmic.UserFileSmaller', ['-s', 'Resize Mode=0'], (1.0, 1.0, (0, 0)), Padded((0.0, 1.0, 0.0, 1.0)), False,
     NO_PROBE, '0'),
    ('eu.gmic.UserFileShifted', ['-s', 'Resize Mode=0'], (1.0, 1.0, (0, 0)), Padded((0.0, 0.0, 1.0, 1.0)), False,
     NO_PROBE, '0'),
    # Downsample 1/2: as Fixed, each result scaled back by 2 and placed, not stretched to Source's
    # rectangle as before #318: Smaller and Shifted cover part of the output (where a result lands
    # is checked by User File Layer Fill, regression/downsample_fill_318.py)
    ('eu.gmic.UserFileLarger', ['-s', 'Resize Mode=2'], (1.0, 1.0, (0, 0)), (1.0, 0.0, 0.0, 1.0), False, NO_PROBE, '0'),
    ('eu.gmic.UserFileSmaller', ['-s', 'Resize Mode=2'], (1.0, 1.0, (0, 0)), Padded((0.0, 1.0, 0.0, 1.0)), False,
     NO_PROBE, '0'),
    ('eu.gmic.UserFileShifted', ['-s', 'Resize Mode=2'], (1.0, 1.0, (0, 0)), Padded((0.0, 0.0, 1.0, 1.0)), False,
     NO_PROBE, '0'),
    # the probes' size (40x60), and the warning
    ('eu.gmic.UserFileContentSize', [], (0.25, 0.5, AT_SOURCE_BOTTOM), (1.0, 1.0, 0.0, 1.0), True, EXACT, '0'),
    # not affine, sqrt(W*H) = 139 wide: a small Source, probed at its own size
    ('eu.gmic.UserFileAreaSize', [], (139 / 160.0, 1.0, AT_SOURCE_BOTTOM), (0.0, 1.0, 1.0, 1.0), False, EXACT, '0'),
    # Output Layer "Frame", a layout: result [0] at frame 0 (pos(5,6)), [1] (Source's width, half its
    # height, no pos) at frame 1, at Source's top-left corner; the same over the limit (#253, #267)
    (FRAMES_PLUGIN, FRAME_ARGS, (0.5, 0.5, (5, 6)), MAGENTA, False, EXACT, '0'),
    (FRAMES_PLUGIN, FRAME_ARGS, (1.0, 0.5, (0, 0)), MAGENTA, False, EXACT, '1'),
    (FRAMES_PLUGIN, FRAME_VERBOSE_ARGS, (0.5, 0.5, (5, 6)), MAGENTA, False, EXACT, '0', OVER_LIMIT,
     FRAME_SELECTED_NOTE),
    (FRAMES_PLUGIN, FRAME_VERBOSE_ARGS, (1.0, 0.5, (0, 0)), MAGENTA, False, EXACT, '1', OVER_LIMIT,
     FRAME_SELECTED_NOTE),
    (FRAMES_PLUGIN, LARGE_SOURCE_ARGS + FRAME_ARGS, (0.5, 0.5, (5, 6)), MAGENTA, False, EXACT, '0'),
    (FRAMES_PLUGIN, LARGE_SOURCE_ARGS + FRAME_ARGS, (1.0, 0.5, (0, 0)), MAGENTA, False, EXACT, '1'),
    (FRAMES_PLUGIN, LARGE_SOURCE_ARGS + FRAME_VERBOSE_ARGS, (0.5, 0.5, (5, 6)), MAGENTA, False, EXACT, '0',
     OVER_AT_FULL_SIZE, FRAME_SELECTED_NOTE),
    (FRAMES_PLUGIN, LARGE_SOURCE_ARGS + FRAME_VERBOSE_ARGS, (1.0, 0.5, (0, 0)), MAGENTA, False, EXACT, '1',
     OVER_AT_FULL_SIZE, FRAME_SELECTED_NOTE),
] + [
    # each name's pos, read by the plug-in with all the results kept, and by G'MIC over the limit
    case for k, pos in enumerate(POS_NAMES)
    for case in ((POS_NAMES_PLUGIN, FRAME_ARGS, (0.5, 0.5, pos), MAGENTA, False, EXACT, str(k)),
                 (POS_NAMES_PLUGIN, FRAME_VERBOSE_ARGS, (0.5, 0.5, pos), MAGENTA, False, EXACT, str(k),
                  OVER_LIMIT, FRAME_SELECTED_NOTE))
]
GEOMETRY_CASES = [harness.GeometryCase(*case) for case in GEOMETRY_CASES]
# the plug-in's override of the host's multi-resolution support: as on a host without it (see
# check_no_multires; render_plugins.render()'s extra_env)
MULTIRES_OFF = {'OFX_GMIC_MULTIRES': '0'}
# a host without multi-resolution of check_no_multires: its name, hostDemo's arguments, the
# render's environment, the host's profile in the report, and the output's frame: its size in
# pixels and region of definition (None: Source's)
NoMultiresHost = collections.namedtuple('NoMultiresHost', ['name', 'args', 'env', 'profile', 'frame'])
NO_MULTIRES_HOSTS = [
    # hostDemo, which supports multi-resolution, and the plug-in's test aid: the plug-in's side
    NoMultiresHost('OFX_GMIC_MULTIRES=0', [], MULTIRES_OFF, 'default', None),
    # an OFX 1.1 host (#259): no multi-resolution in hostDemo itself, which pads or crops every
    # input to its project frame (PAL SD: 720x576 pixels, 768x576 canonical) and forces the output's
    # size and region of definition to it (https://github.com/NatronGitHub/openfx/pull/359). It
    # refuses persistent messages: the plug-in logs its render warnings instead (#274, layers.py's check_layers)
    NoMultiresHost('hostDemo --ofx11', ['--ofx11'], {}, 'ofx11', ((720, 576), [0, 0, 768, 576])),
]
ROTATE_PLUGIN = 'eu.gmic.UserFileRotate'
# refined with a 1-pixel margin: exact or 1 pixel off (45 in the plug-in's model), never a warning
ROTATE_ANGLES = (10.0, 20.0, 30.0, 45.0, 60.0, 70.0, 89.5)
AREA_PLUGIN = 'eu.gmic.UserFileAreaSize'
PRODUCT_PLUGIN = 'eu.gmic.UserFileProduct'
# on the large Source: exact fractions, predicted exactly, with neither note and no margin (plug-in
# id, size relative to Source's, position as in GEOMETRY_CASES, color)
LARGE_EXACT_CASES = [
    ('eu.gmic.UserFileLarger', (2.0, 1.5), harness.AT_SOURCE_BOTTOM, (1.0, 0.0, 0.0, 1.0)),
    ('eu.gmic.UserFileSmaller', (0.5, 0.25), harness.AT_SOURCE_BOTTOM, (0.0, 1.0, 0.0, 1.0)),
    ('eu.gmic.UserFileShifted', (1.0, 1.0), (10, 20), (0.0, 0.0, 1.0, 1.0)),
]
SLOW_PLUGIN = 'eu.gmic.UserFileSlow'
TIMEOUT_NOTE = 'took more than'
RECENT_TIMEOUT_NOTE = 'timed out less than'
# (#228) fail or are slow on the probes, double the test's input, rendered at frames 0 and 1 (see
# check_unpredicted): plug-in id, the plug-in's note of the failure or the timeout, and whether
# the warning tells to raise Size Prediction Limit (LIMIT_HINT: after a timeout only)
UNPREDICTED_CASES = [
    ('eu.gmic.UserFileProbeFails', "the run that measures the result's size failed", False),
    ('eu.gmic.UserFileProbeSlow', TIMEOUT_NOTE, True),
]
LIMIT_HINT = 'raise Size Prediction Limit (Advanced Options)'
UNPREDICTED_COLOR = (1.0, 128 / 255.0, 0.0, 1.0)
# a Size Prediction Limit far above the probes of User File Probe Slow (11 s) and User File Probe
# Generator (about 8 s, 16 s without its shortcut), which then end within it even on a slow host
# (#398); the automatic limit, 10 s, is below User File Probe Slow's probes
LIMIT_ARGS = ['-s', 'Size Prediction Limit (s)=100']
UNPREDICTED_WARNING = 'Its size could not be predicted'
STUCK_PLUGIN = 'eu.gmic.UserFileProbeStuck'
# seconds from hostDemo's start to the plug-in's timeout line: the 10 s budget, the plug-in's 2 s
# grace, and the start, far below the probe's 30 s. Only the plug-in's log lines (gmicLog: stderr,
# flushed) are timed when written: hostDemo's own lines (stdout, buffered on a pipe) are not.
STUCK_BOUND = 24.0
# the least run time of hostDemo: its unload waits for the stuck probe's 30 s
STUCK_JOINED = 28.0
# a probe that didn't run because an earlier run of the filter was still going
STILL_GOING_NOTE = 'which was stopped, is still running'
PERCENT_PLUGIN = 'eu.gmic.UserFilePercent'
# not exact fractions of the input's size: refined with a margin, never a warning
PERCENTS = (10.0, 70.0)
FRAME_MAX_PLUGIN = 'eu.gmic.UserFileFrameMax'
# (#228) 4 s on the probes at most 64 pixels wide, 2 s on the others: on the large Source,
# measured at full size after two small probes (with LIMIT_ARGS, see check_generator)
GENERATOR_PLUGIN = 'eu.gmic.UserFileProbeGenerator'
GENERATOR_NOTE = 'slow probes, cheaper at full size than the other probes'


def prediction_problems(log):
    """Checks that a prediction neither timed out nor warned that the result doesn't match the output.

    Args:
        log: the render's log.

    Returns:
        A problem for each, with the plug-in's first log line about it.
    """
    problems = []
    for note, what in ((TIMEOUT_NOTE, 'the prediction timed out'),
                       (harness.GEOMETRY_WARNING, 'the result does not match the output')):
        line = next((n.strip() for n in log.splitlines() if note in n), None)
        if line:
            problems.append('%s (log: %s)' % (what, line))
    return problems


def large_source_render(host, plugins, work, pid, args):
    """Renders a plug-in on a LARGE_SOURCE Source made by hostDemo.

    Args:
        host: the path of hostDemo.
        plugins: the directory with GMICn.ofx.bundle.
        work: the work directory, with the user file installed.
        pid: the plug-in id.
        args: more hostDemo arguments (-s name=value).

    Returns:
        (problem, log, first render of the report, Source's RoD, Source's size in pixels, PAR);
        problem is None if it rendered.
    """
    result = render_plugins.render(host, harness.LARGE_SOURCE_ARGS + args, plugins, work, harness.TIMEOUT,
                                   (pid, harness.CONTEXT, []))
    problem, errors, log = result.problem, result.errors, result.log
    if problem:
        return '%s %s' % (problem, ' '.join(errors)), log, {}, [], (0, 0), 1.0
    report = result.report
    first = harness.first_render(report)
    src = harness.source_rod(first)
    par = harness.source_par(report)
    if len(src) != 4:
        return 'no region of definition of Source', log, first, [], (0, 0), par
    return None, log, first, src, (round((src[2] - src[0]) / par), round(src[3] - src[1])), par


def check_max_color(first, color):
    """Checks that the output's maximum is color (a result in a transparent margin).

    Args:
        first: the first render of the report.
        color: the RGBA value of the result's pixels.

    Returns:
        A list of problems.
    """
    highs = (first.get('output') or {}).get('max') or []
    if len(highs) < 4 or None in highs[:4]:
        return ['no RGBA output']
    return ['channel %d: maximum %g, expected %g' % (c, highs[c], v)
            for c, v in enumerate(color) if abs(highs[c] - v) > harness.TOLERANCE]


def check_large_sources(host, plugins, work):
    """Renders ROTATE_PLUGIN, PERCENT_PLUGIN and FRAME_MAX_PLUGIN on a LARGE_SOURCE Source.

    The rotations (ROTATE_ANGLES) and percentages (PERCENTS) are refined with thin probes, within
    a pixel, with a 1-pixel margin on the right and top sides: the output is the result's size
    plus 0 to 2 pixels, at Source's bottom-left corner (they have no position of their own), with
    no warning. The frame in percent of max(w,h) and the size in sqrt(W*H) (AREA_PLUGIN) are
    confirmed at full size: exact.

    Args:
        host: the path of hostDemo.
        plugins: the directory with GMICn.ofx.bundle.
        work: the work directory, with the user file installed.

    Returns:
        A list of problems, empty if every render is right.
    """
    problems = []
    for angle in ROTATE_ANGLES:
        name = '%s Angle=%g' % (ROTATE_PLUGIN, angle)
        problem, log, first, src, (width, height), par = large_source_render(
            host, plugins, work, ROTATE_PLUGIN, ['-s', 'Angle=%g' % angle])
        if problem:
            problems.append('%s: %s' % (name, problem))
            continue
        if harness.GEOMETRY_WARNING in log:
            problems.append('%s: the result does not match the output' % name)
        if harness.REFINED_NOTE not in log:
            problems.append('%s: no refinement with thin probes' % name)
        problems += ['%s: %s' % (name, p) for p in check_max_color(first, (1.0, 128 / 255.0, 0.0, 1.0))]
        # CImg's get_rotate, on Source's pixels
        c, s = abs(math.cos(math.radians(angle))), abs(math.sin(math.radians(angle)))
        rw = round(1 + c * (width - 1) + s * (height - 1))
        rh = round(1 + s * (width - 1) + c * (height - 1))
        output = first.get('output') or {}
        w, h = output.get('w') or 0, output.get('h') or 0
        # (rw, rh in double precision: CImg's float may round 1 pixel the other way)
        if not (rw - 1 <= w <= rw + 2 and rh - 1 <= h <= rh + 2):
            problems.append('%s: the output is %sx%s, expected %dx%d plus at most 2 pixels'
                            % (name, w, h, rw, rh))
        rod = harness.output_rod(first)
        # (no position of its own: at Source's bottom-left corner, the margin at the top, #238)
        if (len(rod) != 4 or abs(rod[0] - src[0]) > harness.ROD_TOLERANCE
                or abs(rod[1] - src[1]) > harness.ROD_TOLERANCE):
            problems.append("%s: the region of definition %s doesn't start at Source's bottom-left corner %s"
                            % (name, rod, src))
    for percent in PERCENTS:
        name = '%s Percent=%g' % (PERCENT_PLUGIN, percent)
        problem, log, first, src, (width, height), par = large_source_render(
            host, plugins, work, PERCENT_PLUGIN, ['-s', 'Percent=%g' % percent])
        if problem:
            problems.append('%s: %s' % (name, problem))
            continue
        if harness.GEOMETRY_WARNING in log:
            problems.append('%s: the result does not match the output' % name)
        problems += ['%s: %s' % (name, p) for p in check_max_color(first, (128 / 255.0, 0.0, 1.0, 1.0))]
        pw, ph = width * percent / 100, height * percent / 100
        output = first.get('output') or {}
        w, h = output.get('w') or 0, output.get('h') or 0
        if not (math.floor(pw) <= w <= math.ceil(pw) + 2 and math.floor(ph) <= h <= math.ceil(ph) + 2):
            problems.append('%s: the output is %sx%s, expected %gx%g plus at most 2 pixels' % (name, w, h, pw, ph))
        rod = harness.output_rod(first)
        if (len(rod) != 4 or abs(rod[0] - src[0]) > harness.ROD_TOLERANCE
                or abs(rod[1] - src[1]) > harness.ROD_TOLERANCE):
            problems.append("%s: the region of definition %s doesn't start at Source's bottom-left corner %s"
                            % (name, rod, src))
    for pid, (sx, sy), pos, color in LARGE_EXACT_CASES:
        problem, log, first, src, (width, height), par = large_source_render(host, plugins, work, pid, [])
        if problem:
            problems.append('%s on the large Source: %s' % (pid, problem))
            continue
        ew, eh = round(width * sx), round(height * sy)
        output = first.get('output') or {}
        if (output.get('w'), output.get('h')) != (ew, eh):
            problems.append('%s on the large Source: the output is %sx%s, expected %dx%d exactly (no margin)'
                            % (pid, output.get('w'), output.get('h'), ew, eh))
        rod = harness.output_rod(first)
        expected = harness.expected_rod(src, par, ew, eh, pos)
        if len(rod) != 4 or any(abs(r - e) > harness.ROD_TOLERANCE for r, e in zip(rod, expected)):
            problems.append('%s on the large Source: the region of definition is %s, expected %s'
                            % (pid, rod, expected))
        if harness.GEOMETRY_WARNING in log or harness.REFINED_NOTE in log or harness.CONFIRMED_NOTE in log:
            problems.append('%s on the large Source: a warning, refined or confirmed (expected exact)' % pid)
        problems += ['%s on the large Source: %s' % (pid, p) for p in harness.check_output({'renders': [first]}, color)]
    # not affine (sqrt(W*H)), and a weak product (W*H/1024): confirmed at full size, exact
    for pid, size_of in ((AREA_PLUGIN, lambda w, h: round(math.sqrt(w * h))),
                         (PRODUCT_PLUGIN, lambda w, h: round(w * h / 1024))):
        problem, log, first, src, (width, height), par = large_source_render(host, plugins, work, pid, [])
        if problem:
            problems.append('%s: %s' % (pid, problem))
            continue
        aw = size_of(width, height)
        output = first.get('output') or {}
        if (output.get('w'), output.get('h')) != (aw, height):
            problems.append('%s: the output is %sx%s, expected %dx%d'
                            % (pid, output.get('w'), output.get('h'), aw, height))
        if harness.GEOMETRY_WARNING in log or harness.CONFIRMED_NOTE not in log:
            problems.append('%s: a warning, or not confirmed at full size' % pid)
    problem, log, first, src, (width, height), par = large_source_render(host, plugins, work, FRAME_MAX_PLUGIN, [])
    if problem:
        return problems + ['%s: %s' % (FRAME_MAX_PLUGIN, problem)]
    s = round(0.1 * max(width + 2, height + 2))
    fw, fh = width + 2 + 2 * s, height + 2 + 2 * s
    output = first.get('output') or {}
    if (output.get('w'), output.get('h')) != (fw, fh):
        problems.append('%s: the output is %sx%s, expected %dx%d'
                        % (FRAME_MAX_PLUGIN, output.get('w'), output.get('h'), fw, fh))
    if harness.GEOMETRY_WARNING in log:
        problems.append('%s: the result does not match the output' % FRAME_MAX_PLUGIN)
    if harness.CONFIRMED_NOTE not in log:
        problems.append('%s: not confirmed at full size' % FRAME_MAX_PLUGIN)
    report = {'renders': [first]}
    problems += ['%s: %s' % (FRAME_MAX_PLUGIN, p) for p in harness.check_output(report, (0.0, 128 / 255.0, 1.0, 1.0))]
    return problems


def check_generator(host, plugins, work):
    """Renders GENERATOR_PLUGIN on a LARGE_SOURCE Source: measured after two small probes (#228).

    Its probes take 4 s when they are at most 64 pixels wide (on the landscape LARGE_SOURCE, the
    first small probe and the thin one of kThinSize pixels) and 2 s on the others, not more on
    the larger ones: the plug-in must measure it at full size after the first two small probes
    (GENERATOR_NOTE in the log), not run the other four. The second probe, quicker than the
    first, keeps it a generator for the plug-in even on a loaded host, whose runs can be slower
    by more than the plug-in's allowance for timing noise between equal probes (kTimingNoise):
    the check doesn't exercise that allowance, which no check independent of the host's speed
    could. With LIMIT_ARGS, far above the three probes (about 8 s) and the six of the other
    choice (about 16 s), the check shows the choice in the log, not whether the probes fit the
    automatic 10 s limit on this host (#398).

    Args:
        host: the path of hostDemo.
        plugins: the directory with GMICn.ofx.bundle.
        work: the work directory, with the user file installed.

    Returns:
        A list of problems.
    """
    problem, log, first, _, (width, height), _ = large_source_render(host, plugins, work, GENERATOR_PLUGIN, LIMIT_ARGS)
    if problem:
        return ['%s: %s' % (GENERATOR_PLUGIN, problem)]
    problems = prediction_problems(log)
    if GENERATOR_NOTE not in log:
        problems.append('not measured at full size after two small probes')
    output = first.get('output') or {}
    if (output.get('w'), output.get('h')) != (width, height):
        problems.append('the output is %sx%s, expected %dx%d' % (output.get('w'), output.get('h'), width, height))
    return ['%s: %s' % (GENERATOR_PLUGIN, p) for p in problems]


def check_timeout(host, plugins, work):
    """Renders SLOW_PLUGIN at frames 0 and 1: the prediction times out once, then is skipped.

    Args:
        host: the path of hostDemo.
        plugins: the directory with GMICn.ofx.bundle.
        work: the work directory, with the user file installed.

    Returns:
        A list of problems, empty if both frames have Source's size, the first prediction timed
        out, and the second query didn't try again (the timeout is remembered).
    """
    result = render_plugins.render(host, [], plugins, work, harness.TIMEOUT,
                                   (SLOW_PLUGIN, harness.CONTEXT, ['Source']), frame='0,1')
    problem, errors, log = result.problem, result.errors, result.log
    if problem:
        return ['%s: %s %s' % (SLOW_PLUGIN, problem, ' '.join(errors))]
    problems = []
    if TIMEOUT_NOTE not in log:
        problems.append('the prediction did not time out')
    if RECENT_TIMEOUT_NOTE not in log:
        problems.append('the timeout was not remembered for the next query')
    for r in result.report.get('renders') or []:
        output = r.get('output') or {}
        if (output.get('w'), output.get('h')) != (render_plugins.INPUT_WIDTH, render_plugins.INPUT_HEIGHT):
            problems.append('at time %s, the output is %sx%s, not Source\'s size'
                            % (r.get('time'), output.get('w'), output.get('h')))
    return ['%s: %s' % (SLOW_PLUGIN, p) for p in problems]


def check_unpredicted(host, plugins, work):
    """Renders the UNPREDICTED_CASES at frames 0 and 1: renders without a prediction (#228).

    Their prediction fails or times out, so the first render's region of definition is Source's:
    its output keeps Source's size, cropped, with the warning that the size could not be
    predicted, which tells to raise Size Prediction Limit after a timeout only. hostDemo renders
    two views per frame: the other renders (frame 0's second view, frame 1's views) get the
    geometry that the first render found, twice Source's size at its bottom-left corner, without
    a warning (one in the log). After a timeout, they come within the 30 s in which the plug-in
    doesn't try again: their size shows that the cache is looked up first.

    Args:
        host: the path of hostDemo.
        plugins: the directory with GMICn.ofx.bundle.
        work: the work directory, with the user file installed.

    Returns:
        A list of problems.
    """
    problems = []
    src_w, src_h = render_plugins.INPUT_WIDTH, render_plugins.INPUT_HEIGHT
    for pid, note, hints in UNPREDICTED_CASES:
        result = render_plugins.render(host, [], plugins, work, harness.TIMEOUT,
                                       (pid, harness.CONTEXT, ['Source']), frame='0,1')
        problem, errors, log = result.problem, result.errors, result.log
        if problem:
            problems.append('%s: %s %s' % (pid, problem, ' '.join(errors)))
            continue
        found = []
        if note not in log:
            found.append('the prediction did not fail or time out (no "%s")' % note)
        if UNPREDICTED_WARNING not in log:
            found.append('no warning that the size could not be predicted')
        if (LIMIT_HINT in log) != hints:
            found.append('the warning %s to raise Size Prediction Limit' % ('does not tell' if hints else 'tells'))
        if log.count(harness.GEOMETRY_WARNING) != 1:
            found.append('%d warnings that the result does not match the output, expected 1 (the first render)'
                         % log.count(harness.GEOMETRY_WARNING))
        renders = (result.report or {}).get('renders') or []
        if len(renders) < 2:
            found.append('%d renders, expected at least 2' % len(renders))
        for k, r in enumerate(renders):
            width, height = (src_w, src_h) if k == 0 else (2 * src_w, 2 * src_h)
            name = 'render %d (time %s, view %s)' % (k, r.get('time'), r.get('view'))
            output = r.get('output') or {}
            if (output.get('w'), output.get('h')) != (width, height):
                found.append('%s: the output is %sx%s, expected %dx%d'
                             % (name, output.get('w'), output.get('h'), width, height))
            rod = harness.output_rod(r)
            src = harness.source_rod(r)
            if len(src) != 4:
                found.append('%s: no region of definition of Source' % name)
                continue
            expected = harness.expected_rod(src, (src[2] - src[0]) / src_w, width, height, harness.AT_SOURCE_BOTTOM)
            if len(rod) != 4 or any(abs(a - e) > harness.ROD_TOLERANCE for a, e in zip(rod, expected)):
                found.append('%s: the region of definition is %s, expected %s' % (name, rod, expected))
            found += ['%s: %s' % (name, p) for p in harness.check_output({'renders': [r]}, UNPREDICTED_COLOR)]
        problems += ['%s: %s' % (pid, p) for p in found]
    return problems


def check_prediction_limit(host, plugins, work):
    """Renders User File Probe Slow with LIMIT_ARGS: its prediction ends within the node's limit.

    Every render (frame 0, two views) must output twice Source's size, without a timeout or a
    warning.

    Args:
        host: the path of hostDemo.
        plugins: the directory with GMICn.ofx.bundle.
        work: the work directory, with the user file installed.

    Returns:
        A list of problems.
    """
    pid = 'eu.gmic.UserFileProbeSlow'
    name = '%s %s' % (pid, ' '.join(LIMIT_ARGS))
    result = render_plugins.render(host, LIMIT_ARGS, plugins, work, harness.TIMEOUT, (pid, harness.CONTEXT, ['Source']))
    problem, errors, log = result.problem, result.errors, result.log
    if problem:
        return ['%s: %s %s' % (name, problem, ' '.join(errors))]
    problems = prediction_problems(log)
    renders = (result.report or {}).get('renders') or []
    if not renders:
        problems.append('no render')
    for k, r in enumerate(renders):
        output = r.get('output') or {}
        expected = (2 * render_plugins.INPUT_WIDTH, 2 * render_plugins.INPUT_HEIGHT)
        if (output.get('w'), output.get('h')) != expected:
            problems.append('render %d: the output is %sx%s, expected %dx%d'
                            % (k, output.get('w'), output.get('h'), expected[0], expected[1]))
    return ['%s: %s' % (name, p) for p in problems]


def check_stuck_probe(host, plugins, work):
    """Renders STUCK_PLUGIN: the prediction gives up at its limit, even though G'MIC hasn't stopped.

    On the test's Source (probed at its own size) and on LARGE_SOURCE (a small probe, then the
    fallback at full size).

    Args:
        host: the path of hostDemo.
        plugins: the directory with GMICn.ofx.bundle.
        work: the work directory, with the user file installed.

    Returns:
        A list of problems, empty if, on each Source, the prediction timed out within STUCK_BOUND
        of hostDemo's start and not as capped by its own run, the render kept Source's size with
        the warning that tells to raise Size Prediction Limit (LIMIT_HINT), and hostDemo exited
        cleanly after STUCK_JOINED at least (the unload joined the probe's run).
    """
    problems = []
    for what, args, clips in (('', [], ['Source']), (' on the large Source', harness.LARGE_SOURCE_ARGS, [])):
        result = render_plugins.render(host, args, plugins, work, harness.TIMEOUT,
                                       (STUCK_PLUGIN, harness.CONTEXT, clips), timed_lines=True)
        name = STUCK_PLUGIN + what
        if result.problem:
            problems.append('%s: %s %s' % (name, result.problem, ' '.join(result.errors)))
            continue
        times = [t for t, line in result.line_times if TIMEOUT_NOTE in line]
        if not times:
            problems.append('%s: the prediction did not time out' % name)
        elif times[0] > STUCK_BOUND:
            problems.append('%s: the prediction gave up %.1f s after the start, expected at most %g s'
                            % (name, times[0], STUCK_BOUND))
        if STILL_GOING_NOTE in result.log:
            problems.append("%s: the prediction was capped by its own run (\"%s\")" % (name, STILL_GOING_NOTE))
        first = harness.first_render(result.report)
        output = first.get('output') or {}
        src = harness.source_rod(first)
        par = harness.source_par(result.report)
        size = ((round((src[2] - src[0]) / par), round(src[3] - src[1])) if len(src) == 4
                else (render_plugins.INPUT_WIDTH, render_plugins.INPUT_HEIGHT))
        if (output.get('w'), output.get('h')) != size:
            problems.append("%s: the output is %sx%s, not Source's size (%dx%d)"
                            % (name, output.get('w'), output.get('h'), size[0], size[1]))
        if LIMIT_HINT not in result.log:
            problems.append('%s: the warning does not tell to raise Size Prediction Limit' % name)
        if result.seconds < STUCK_JOINED:
            problems.append('%s: hostDemo exited after %.1f s: its unload did not wait for the probe (%g s at least)'
                            % (name, result.seconds, STUCK_JOINED))
    return problems


def check_opaque_timeout(host, plugins, work):
    """Checks that a timeout of the channel probe on an opaque Source is the prediction's too.

    User File Probe Slow, slower than the Size Prediction Limit on the probes, on an input that
    hostDemo says is opaque: the run that finds whether the output is opaque (getClipPreferences)
    is the size prediction's first probe, so it must time out once, not once for each.

    Args:
        host: the path of hostDemo.
        plugins: the directory with GMICn.ofx.bundle.
        work: the work directory, with the user file installed.

    Returns:
        A list of problems.
    """
    pid = 'eu.gmic.UserFileProbeSlow'
    name = '%s on Source#opaque' % pid
    args = ['-i', 'Source=file:../input.pfm#opaque']
    result = render_plugins.render(host, args, plugins, work, harness.TIMEOUT, (pid, harness.CONTEXT, []))
    if result.problem:
        return ['%s: %s %s' % (name, result.problem, ' '.join(result.errors))]
    timeouts = sum(1 for line in result.log.splitlines() if TIMEOUT_NOTE in line)
    if timeouts != 1:
        return ['%s: %d timeouts in the log, expected 1' % (name, timeouts)]
    return []


def check_no_multires(host, plugins, work):
    """Renders results of another size without multi-resolution, on each of NO_MULTIRES_HOSTS.

    User File Larger (Resize Mode Dynamic) and User File Smaller (Fixed) must then be resized to
    the image that the plug-in gets, as before #175: with OFX_GMIC_MULTIRES=0, Source's size and
    region of definition; on hostDemo --ofx11, those of its project frame, to which it pads
    Source. Each output must be uniform, with no warning or note of a refined or confirmed
    prediction. On --ofx11, the size and region of definition are the host's own (they check that
    it is still such a host, not the plug-in): the uniform output and the absence of notes test
    the plug-in.

    Args:
        host: the path of hostDemo.
        plugins: the directory with GMICn.ofx.bundle.
        work: the work directory, with the user file installed.

    Returns:
        A list of problems.
    """
    problems = []
    for nm_host in NO_MULTIRES_HOSTS:
        for pid, args, color in (('eu.gmic.UserFileLarger', [], (1.0, 0.0, 0.0, 1.0)),
                                 ('eu.gmic.UserFileSmaller', ['-s', 'Resize Mode=0'], (0.0, 1.0, 0.0, 1.0))):
            name = '%s %s without multi-resolution (%s)' % (pid, ' '.join(args), nm_host.name)
            result = render_plugins.render(host, nm_host.args + args, plugins, work, harness.TIMEOUT,
                                           (pid, harness.CONTEXT, ['Source']), extra_env=nm_host.env)
            problem, errors, log = result.problem, result.errors, result.log
            if problem:
                problems.append('%s: %s %s' % (name, problem, ' '.join(errors)))
                continue
            report = result.report
            profile = (report.get('host') or {}).get('profile')
            if profile != nm_host.profile:
                problems.append("%s: the host's profile is %s, not %s" % (name, profile, nm_host.profile))
            problems += ['%s: %s' % (name, p) for p in harness.check_output(report, color)]
            first = harness.first_render(report)
            output = first.get('output') or {}
            rod = harness.output_rod(first)
            # the expected size and region of definition: Source's, or the host's frame
            if nm_host.frame is None:
                what = "Source's"
                size = (render_plugins.INPUT_WIDTH, render_plugins.INPUT_HEIGHT)
                expected_rod = harness.source_rod(first)
            else:
                what = "the project frame's"
                size, expected_rod = nm_host.frame
            if (output.get('w'), output.get('h')) != size:
                problems.append('%s: the output is %sx%s, not %s size %dx%d'
                                % (name, output.get('w'), output.get('h'), what, size[0], size[1]))
            if len(expected_rod) != 4:
                problems.append('%s: no region of definition of Source' % name)
            elif rod != expected_rod:
                problems.append('%s: the region of definition is %s, not %s %s'
                                % (name, rod, what, expected_rod))
            if harness.GEOMETRY_WARNING in log or harness.REFINED_NOTE in log or harness.CONFIRMED_NOTE in log:
                problems.append('%s: a warning, or a note of a refined or confirmed prediction' % name)
    return problems


def check_scaled_geometry(host, plugins, work):
    """Renders User File Larger and User File Shifted at render scales 1 and RENDER_SCALE.

    On a Source that hostDemo makes in canonical coordinates: at RENDER_SCALE, the output must be
    the scale-1 output times RENDER_SCALE. Larger (no position of its own) must be at Source's
    bottom-left corner, its canonical region of definition the scale-1 one; Shifted's pos(10,20) is
    in pixels of the image that G'MIC gets, so its offset from Source's top-left corner is twice the
    scale-1 one in canonical coordinates.

    Args:
        host: the path of hostDemo.
        plugins: the directory with GMICn.ofx.bundle.
        work: the work directory, with the user file installed.

    Returns:
        A list of problems.
    """
    problems = []
    for pid, pos_in_pixels in (('eu.gmic.UserFileLarger', False), ('eu.gmic.UserFileShifted', True)):
        renders = {}
        for scale in (1, harness.RENDER_SCALE):
            name = '%s at scale %s' % (pid, scale)
            result = render_plugins.render(host, ['--scale', str(scale), '-i', 'Source=rod:0,0,160,120'], plugins,
                                           work, harness.TIMEOUT, (pid, harness.CONTEXT, []))
            problem, errors, log = result.problem, result.errors, result.log
            if problem:
                problems.append('%s: %s %s' % (name, problem, ' '.join(errors)))
                continue
            if harness.GEOMETRY_WARNING in log:
                problems.append('%s: the result does not match the output' % name)
            renders[scale] = harness.first_render(result.report)
        if len(renders) != 2:
            continue
        full, scaled = renders[1], renders[harness.RENDER_SCALE]
        out1, out2 = full.get('output') or {}, scaled.get('output') or {}
        expected = (round((out1.get('w') or 0) * harness.RENDER_SCALE),
                    round((out1.get('h') or 0) * harness.RENDER_SCALE))
        if (out2.get('w'), out2.get('h')) != expected:
            problems.append('%s at scale %s: the output is %sx%s, expected %dx%d'
                            % (pid, harness.RENDER_SCALE, out2.get('w'), out2.get('h'), expected[0], expected[1]))
        rod1 = harness.output_rod(full)
        rod2 = harness.output_rod(scaled)
        src = harness.source_rod(full)
        if len(rod1) != 4 or len(rod2) != 4 or len(src) != 4:
            problems.append('%s: no region of definition' % pid)
            continue
        if not pos_in_pixels and any(abs(a - b) > harness.ROD_TOLERANCE for a, b in zip(rod1[:2], src[:2])):
            problems.append("%s at scale 1: the region of definition %s doesn't start at Source's bottom-left corner %s"
                            % (pid, rod1, src))
        # the same size in canonical coordinates; Shifted: the offset from Source's top-left corner
        # (the scale-1 pos) divided by RENDER_SCALE, pos being in pixels of the image that G'MIC gets
        want = list(rod1)
        if pos_in_pixels:
            dx1, dy1 = rod1[0] - src[0], src[3] - rod1[3]
            x1, y2 = src[0] + dx1 / harness.RENDER_SCALE, src[3] - dy1 / harness.RENDER_SCALE
            want = [x1, y2 - (rod1[3] - rod1[1]), x1 + (rod1[2] - rod1[0]), y2]
        if any(abs(a - b) > harness.ROD_TOLERANCE for a, b in zip(rod2, want)):
            problems.append('%s at scale %s: the region of definition is %s, expected %s (%s at scale 1)'
                            % (pid, harness.RENDER_SCALE, rod2, want, rod1))
    return problems


def run(ctx):
    """Runs the checks of this case file (with the user filter file only).

    Args:
        ctx: the run's harness.Context.

    Returns:
        A list of problems, empty if every check passed.
    """
    if not ctx.user_file:
        return []
    problems = check_no_multires(ctx.host, ctx.plugins, ctx.work)
    problems += harness.check_geometry(ctx.host, ctx.plugins, ctx.work, GEOMETRY_CASES)
    problems += check_scaled_geometry(ctx.host, ctx.plugins, ctx.work)
    problems += check_large_sources(ctx.host, ctx.plugins, ctx.work)
    problems += check_generator(ctx.host, ctx.plugins, ctx.work)
    problems += check_timeout(ctx.host, ctx.plugins, ctx.work)
    problems += check_unpredicted(ctx.host, ctx.plugins, ctx.work)
    problems += check_prediction_limit(ctx.host, ctx.plugins, ctx.work)
    problems += check_stuck_probe(ctx.host, ctx.plugins, ctx.work)
    return problems + check_opaque_timeout(ctx.host, ctx.plugins, ctx.work)
