"""Sequence generators (#255), and hosts without temporal clip access (#292).

User File Sequence, in a Sequences folder (sequences.gmic), is a sequence generator
(https://github.com/NatronGitHub/openfx-gmic/issues/255), rendered over several frames in one
hostDemo run, in the general context: the time domain must be its sequence (Input Frame + Output
Offset, for its Frames results), every render must need Source at the Input Frame only, and output
frame k of the sequence, transparent black before and after it, where it must need no region of
Source (#293); the filter must run on the input once (the other frames come from the kept results),
or, with its results not kept (OFX_GMIC_FRAME_CACHE_MB=0), once per frame of the sequence (not
after its end, whose length the time domain measured, #293).
With OFX_GMIC_TEMPORAL_ACCESS=0 (a test aid of the plug-in: it then acts as on a host without
temporal clip access, #292), with the user filter file only, a render of User File Sequence must
fail, with an error on the node, or in the log on hostDemo --ofx11, which refuses persistent
messages, and without the work for it (#302): the time domain must be Source's (no length run) and
the region of interest of Source empty; User File Layer Stack (layers.gmic), with a time offset on
Layer -1, must need that layer at the frame rendered, with a warning on the node; without it, the
same Layer Stack render must need Layer -1 at its offset, without the warning. With Frames animated
(3 at Input Frame, 2 and 1 at frames 2 and 3), User File Sequence must run with the parameters at
Input Frame (frames 2 and 3 of its 3 results).
"""
import collections
import json
import os
import render_plugins
import harness


# (#255) a sequence generator, rendered in the general context (the time domain) at Log Verbosity
# Level 1, so that its runs on the test's input echo SEQUENCE_RUN; frame k of its sequence is
# sequence_color(k)
SEQUENCE_PLUGIN = 'eu.gmic.UserFileSequence'
SEQUENCE_RUN = 'openfx_test_sequence_run'
SEQUENCE_ARGS = ['-s', 'Log Verbosity=1']
TRANSPARENT_BLACK = (0.0, 0.0, 0.0, 0.0)
# (#292) the plug-in's override of the host's temporal clip access: as on a host without it (see
# check_no_temporal_access); the start of the plug-in's error and warning there (a sequence
# generator's render fails; the layer time offsets are ignored), and the end of the error
TEMPORAL_ACCESS_OFF = {'OFX_GMIC_TEMPORAL_ACCESS': '0'}
NO_TEMPORAL_ACCESS_WARNING = "This host can't give the inputs at other frames"
NO_TEMPORAL_ACCESS_ERROR = "a sequence generator, which runs on Source at Input Frame, can't render on this host"
# (#302) hostDemo's frame range of an input clip (MyClipInstance::getFrameRange), Source's time
# domain
HOST_DEMO_FRAME_RANGE = [0, 25]
# (the plug-in's log, #274) a render error that the host didn't show
UNSHOWN_ERROR = 'error (the host shows no persistent message): '
# (#255) SEQUENCE_PLUGIN's Frames animated: 3 results at Input Frame (1), 2 at frame 2, 1 at frame 3
SEQUENCE_ANIMATED_FRAMES = ['-s', 'Frames@1=3', '-s', 'Frames@2=2', '-s', 'Frames@3=1']


def sequence_color(k):
    """The RGBA value of frame k of SEQUENCE_PLUGIN's sequence (sequences.gmic)."""
    return (50 * (k + 1) / 255.0, 0.0, 1.0, 1.0)


# (each case: its name, hostDemo arguments, the frames rendered, the render's environment
# variables, the Input Frame, the time domain, the sequence frame of each frame rendered (None:
# outside the sequence, transparent black), and whether the results are kept: then one render
# runs the filter for the whole sequence; else (OVER_LIMIT) every render of the sequence does
# (hostDemo renders two views of each frame), and none outside it (#293))
SequenceCase = collections.namedtuple(
    'SequenceCase', 'name args frames env input_frame time_domain sequence_frames kept')
SEQUENCE_CASES = [
    SequenceCase('defaults (Input Frame 1, Output Offset 0)', [], [0, 1, 2, 3, 4], None, 1, [1, 3],
                 [None, 0, 1, 2, None], True),
    SequenceCase('Input Frame 2, Output Offset 3', ['-s', 'Input Frame=2', '-s', 'Output Offset=3'],
                 [4, 5, 6, 7, 8], None, 2, [5, 7], [None, 0, 1, 2, None], True),
    SequenceCase('2 frames, Input Frame 5, Output Offset -5',
                 ['-s', 'Frames=2', '-s', 'Input Frame=5', '-s', 'Output Offset=-5'], [0, 1, 2],
                 None, 5, [0, 1], [0, 1, None], True),
    SequenceCase('results not kept', ['-s', 'Input Frame=2', '-s', 'Output Offset=3'],
                 [4, 5, 6, 7, 8], harness.OVER_LIMIT, 2, [5, 7], [None, 0, 1, 2, None], False),
]


def check_sequence(host, plugins, work):
    """Renders SEQUENCE_PLUGIN, a sequence generator, with each case of SEQUENCE_CASES (#255).

    Each case must give the time domain of its sequence, from Input Frame + Output Offset for as
    many frames as the filter has results, fetch Source at the Input Frame only, output the
    sequence's frames and transparent black outside them, with an empty region of interest there
    (#293), and run the filter on the input in one render (the others take their frames from the
    kept results), or if the results are not kept, in every render of the sequence.

    Args:
        host: the path of hostDemo.
        plugins: the directory with GMICn.ofx.bundle.
        work: the work directory, with the user file installed.

    Returns:
        A list of problems, empty if every case gave its frames.
    """
    problems = []
    for case in SEQUENCE_CASES:
        result = render_plugins.render(host, SEQUENCE_ARGS + case.args, plugins, work, harness.TIMEOUT,
                                       (SEQUENCE_PLUGIN, harness.GENERAL_CONTEXT, ['Source']),
                                       frame=','.join(str(f) for f in case.frames),
                                       extra_env=case.env, expected_log=(harness.FRAME_SELECTED_NOTE,))
        found = []
        if result.problem:
            found.append('%s %s' % (result.problem, ' '.join(result.errors)))
        else:
            report = result.report
            time_domain = (report.get('timeDomain') or {}).get('range')
            if time_domain != case.time_domain:
                found.append('time domain %s, expected %s' % (time_domain, case.time_domain))
            renders = report.get('renders') or []
            for frame, k in zip(case.frames, case.sequence_frames):
                at_frame = [r for r in renders if r.get('time') == frame]
                if not at_frame:
                    found.append('frame %d: no render' % frame)
                for render in at_frame:
                    found += ['frame %d, view %s: %s' % (frame, render.get('view'), p)
                              for p in check_sequence_render(render, case.input_frame, k)]
            if has_message(report, NO_TEMPORAL_ACCESS_WARNING):
                found.append('a warning that the host has no temporal clip access')
            runs = result.log.count(SEQUENCE_RUN)
            expected_runs = 1 if case.kept else sum(
                1 for r in renders if case.time_domain[0] <= (r.get('time') or 0) <= case.time_domain[1])
            if runs != expected_runs:
                found.append('the filter ran on the input in %d renders, expected %d'
                             % (runs, expected_runs))
        problems += ['%s, %s: %s' % (SEQUENCE_PLUGIN, case.name, p) for p in found]
    if not problems:
        print('Sequence generators (#255): %d cases checked' % len(SEQUENCE_CASES))
    return problems


def check_sequence_render(render, input_frame, k):
    """Checks a render of SEQUENCE_PLUGIN (see check_sequence).

    Args:
        render: a render of a parsed report.json (hostDemo --report).
        input_frame: the Input Frame.
        k: the frame of the sequence that it must output, None for transparent black.

    Returns:
        A list of problems, empty if the render is right.
    """
    problems = []
    needed = frames_needed(render, 'Source')
    if needed != [[input_frame, input_frame]]:
        problems.append('Source needed at %s, expected at frame %d' % (needed, input_frame))
    # (#293) outside the sequence, no region of Source
    roi, empty = region_of_interest(render, 'Source')
    if empty != (k is None):
        problems.append('region of interest of Source %s, expected %s'
                        % (roi, 'empty' if k is None else 'not empty'))
    expected = TRANSPARENT_BLACK if k is None else sequence_color(k)
    return problems + harness.check_render_color(render, expected)


def frames_needed(render, clip):
    """The frame ranges that a render of a parsed report.json needs from a clip, as lists."""
    return ((render.get('framesNeeded') or {}).get('clips') or {}).get(clip)


def region_of_interest(render, clip):
    """The region of interest of a clip in a render of a parsed report.json, and if it is empty.

    hostDemo's rectangle is [x1, y1, x2, y2]; a missing one is [], not empty.
    """
    roi = ((render.get('regionsOfInterest') or {}).get('clips') or {}).get(clip) or []
    return roi, len(roi) == 4 and (roi[2] <= roi[0] or roi[3] <= roi[1])


def has_message(report, text):
    """Does a parsed report.json have a message (on the node) with this text?"""
    return any(text in (m.get('text') or '') for m in (report or {}).get('messages') or [])


def check_no_temporal_access(host, plugins, work):
    """Renders the plug-ins that read inputs at other frames as on a host without it (#292).

    With TEMPORAL_ACCESS_OFF, a render of SEQUENCE_PLUGIN must fail (an error exit, not a crash)
    with NO_TEMPORAL_ACCESS_ERROR on the node, or on hostDemo --ofx11, which refuses persistent
    messages, in the log (UNSHOWN_ERROR), without the length run or a region of Source (#302:
    Source's time domain, HOST_DEMO_FRAME_RANGE, and an empty region of interest); STACK_PLUGIN
    with Layer -1 at a time offset of 1 must need that layer at the frame rendered, with
    NO_TEMPORAL_ACCESS_WARNING on the node; raising Layers from Source must keep the offset that
    the user gave a layer, which the host ignores (#307). Without TEMPORAL_ACCESS_OFF, STACK_PLUGIN
    must need Layer -1 at frame 1, without the warning, and SEQUENCE_PLUGIN with
    SEQUENCE_ANIMATED_FRAMES must run with the parameters at Input Frame: frames 2 and 3 are frames
    1 and 2 of its 3 results (at the frame rendered, frame 3 would be past its 1 result,
    transparent black).

    Args:
        host: the path of hostDemo.
        plugins: the directory with GMICn.ofx.bundle.
        work: the work directory, with the user file installed.

    Returns:
        A list of problems, empty if every case was right.
    """
    problems = []
    for args in ([], ['--ofx11']):
        name = '%s%s, OFX_GMIC_TEMPORAL_ACCESS=0' % (SEQUENCE_PLUGIN, ' on hostDemo --ofx11' if args else '')
        result = render_plugins.render(host, args + SEQUENCE_ARGS, plugins, work, harness.TIMEOUT,
                                       (SEQUENCE_PLUGIN, harness.GENERAL_CONTEXT, ['Source']), frame='2',
                                       extra_env=TEMPORAL_ACCESS_OFF, expected_log=(NO_TEMPORAL_ACCESS_ERROR,))
        if result.rc is None or result.rc <= 0:
            problems.append('%s: %s, expected the render to fail' % (name, result.problem or 'rendered'))
            continue
        if args:
            if not any(UNSHOWN_ERROR in line and NO_TEMPORAL_ACCESS_ERROR in line
                       for line in result.log.splitlines()):
                problems.append('%s: no log line with %r and %r' % (name, UNSHOWN_ERROR, NO_TEMPORAL_ACCESS_ERROR))
            continue
        try:
            with open(os.path.join(render_plugins.work_dir(work, SEQUENCE_PLUGIN), 'report.json'),
                      encoding='utf-8') as f:
                report = json.load(f)
        except (OSError, ValueError) as e:
            problems.append('%s: no report: %s' % (name, e))
            continue
        if not has_message(report, NO_TEMPORAL_ACCESS_ERROR):
            problems.append('%s: no error with %r on the node' % (name, NO_TEMPORAL_ACCESS_ERROR))
        # (#302) no work for a render that fails: no length run (Source's time domain, not the
        # sequence's), and no region of Source (the size prediction is skipped with it, see
        # GMICEffect::runsNoFilter)
        time_domain = (report.get('timeDomain') or {}).get('range')
        if time_domain != HOST_DEMO_FRAME_RANGE:
            problems.append("%s: time domain %s, expected Source's, %s"
                            % (name, time_domain, HOST_DEMO_FRAME_RANGE))
        if not report.get('renders'):
            problems.append('%s: no render in the report' % name)
        for render in report.get('renders') or []:
            roi, empty = region_of_interest(render, 'Source')
            if not empty:
                problems.append('%s: region of interest of Source %s, expected empty' % (name, roi))
    # (Layer -1 one frame later; hostDemo's inputs are the same at every frame)
    args = harness.stack_inputs() + ['-s', 'Layer -1 Time Offset=1']
    for env, needed, warned in ((TEMPORAL_ACCESS_OFF, [[0.0, 0.0]], True), (None, [[1.0, 1.0]], False)):
        name = '%s, Layer -1 Time Offset 1%s' % (harness.STACK_PLUGIN, ', OFX_GMIC_TEMPORAL_ACCESS=0' if env else '')
        found, report, _ = harness.render_report(host, plugins, work, harness.STACK_PLUGIN, args, (1.0, 1.0, 2 / 16.0),
                                                 extra_env=env, clips=())
        problems += ['%s: %s' % (name, p) for p in found]
        if report is None:
            continue
        for render in report.get('renders') or []:
            if frames_needed(render, 'Layer -1') != needed:
                problems.append('%s: Layer -1 needed at %s, expected at %s'
                                % (name, frames_needed(render, 'Layer -1'), needed))
        if has_message(report, NO_TEMPORAL_ACCESS_WARNING) != warned:
            problems.append('%s: %s warning with %r on the node'
                            % (name, 'no' if warned else 'a', NO_TEMPORAL_ACCESS_WARNING))
    # (#307) Layers from Source raised to 2 keeps the offset that the user gave Layer -1, which
    # the host ignores, and gives Layer -2, still at 0, the previous frames (-2), as with access
    args = harness.stack_inputs() + ['-s', 'Layer -1 Time Offset=-3', '-s', 'Layers from Source=2']
    name = '%s, Layer -1 Time Offset -3, Layers from Source 2, OFX_GMIC_TEMPORAL_ACCESS=0' % harness.STACK_PLUGIN
    found, report, _ = harness.render_report(host, plugins, work, harness.STACK_PLUGIN, args, (1.0, 0.0, 2 / 16.0),
                                             extra_env=TEMPORAL_ACCESS_OFF, clips=())
    problems += ['%s: %s' % (name, p) for p in found]
    params = (report or {}).get('params') or {}
    for param, expected in (('Layer -1 Time Offset', -3), ('Layer -2 Time Offset', -2)):
        value = (params.get(param) or {}).get('value')
        if report is not None and value != expected:
            problems.append('%s: %s is %r, expected %r' % (name, param, value, expected))
    name = '%s, Frames animated' % SEQUENCE_PLUGIN
    result = render_plugins.render(host, SEQUENCE_ARGS + SEQUENCE_ANIMATED_FRAMES, plugins, work, harness.TIMEOUT,
                                   (SEQUENCE_PLUGIN, harness.GENERAL_CONTEXT, ['Source']), frame='2,3')
    if result.problem:
        problems.append('%s: %s %s' % (name, result.problem, ' '.join(result.errors)))
    else:
        renders = result.report.get('renders') or []
        for t, color in ((2, sequence_color(1)), (3, sequence_color(2))):
            at_t = [r for r in renders if r.get('time') == t]
            if not at_t:
                problems.append('%s: no render at frame %d' % (name, t))
            for render in at_t:
                problems += ['%s, frame %d: %s' % (name, t, p) for p in harness.check_render_color(render, color)]
    if not problems:
        print('no temporal clip access (#292, #307): 6 cases checked')
    return problems


def run(ctx):
    """Runs the checks of this case file (those without temporal clip access with the user filter file only).

    Args:
        ctx: the run's harness.Context.

    Returns:
        A list of problems, empty if every check passed.
    """
    problems = check_sequence(ctx.host, ctx.plugins, ctx.work)
    if ctx.user_file:
        problems += check_no_temporal_access(ctx.host, ctx.plugins, ctx.work)
    return problems
