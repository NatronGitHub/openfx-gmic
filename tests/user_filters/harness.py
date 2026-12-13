"""The shared code of the user-filter test (user_filters_test.py and its case files).

The renders, and the checks of their reports, that several case files use: hostDemo through
render_plugins.render() (tests/functional/render_plugins.py, the render test), clip_changes_host.py
through the ofxh module, and the runners of the table-driven cases (check_geometry, check_buttons,
check_status), whose cases are in the case files. Not a test.
"""
import collections
import json
import os
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.dont_write_bytecode = True  # no __pycache__ in the checkout
sys.path.insert(0, os.path.join(HERE, '..', 'functional'))  # render_plugins, the render test's module
import render_plugins  # pylint: disable=wrong-import-position

# What a case file's run() gets: host, the path of hostDemo; plugins, the directory with
# GMICn.ofx.bundle; work, the work directory, with the case files' filters installed (see
# user_filters_test.install_user_file); ofxh_dir, the directory of the ofxh module, None without
# --ofxh; user_file, whether the filters are installed as the user filter file (USER_FILE), the
# only run that has the result-size checks and those of G'MIC's folder; render_logs, the log of
# the first render of each plug-in of the case files' EXPECTED, by the driver.
Context = collections.namedtuple('Context', 'host plugins work ofxh_dir user_file render_logs')


CONTEXT = 'OfxImageEffectContextFilter'
TOLERANCE = 1e-4
# (#175) the cases of check_geometry(): plug-in id, hostDemo arguments (a Source input that
# doesn't start at 0,0: OFFSET_SOURCE), the expected output size relative to Source's and its
# position: the pos(x,y) of a result of a layout run (some result with a non-zero pos: pixels
# from Source's top-left corner, y down), or AT_SOURCE_BOTTOM, Source's bottom-left corner, for
# the results of other runs (#238), the RGBA value of every output pixel (Padded(color): the
# result's color in part of the output, transparent black elsewhere, both checked through the
# minimum and maximum; SPLIT: the top half of the output red, the bottom half green, checked in
# the output file), and whether the render must warn that the result doesn't match the output.
# With Resize Mode Fixed, the output is Source's rectangle, with Dynamic's placement (#238).
OFFSET_SOURCE = ['-i', 'Source=file:../input.pfm@20,10']
AT_SOURCE_BOTTOM = 'at Source bottom'
Padded = collections.namedtuple('Padded', ['color'])
SPLIT = 'split'
# (each case: plug-in id, hostDemo arguments, the output's size and pos as above, its color, whether
# the render warns, how the size is found: EXACT, with no note (exact fractions; the test's small
# Source is probed at its own size), CONFIRMED by a probe at full size after a failed fit, or
# NO_PROBE (Fixed, Downsample), the frame, and optionally the render's environment variables and a
# text that its log must have)
GeometryCase = collections.namedtuple('GeometryCase', ['pid', 'args', 'geometry', 'color', 'warns', 'path',
                                                       'frame', 'env', 'note'], defaults=(None, None))
EXACT, CONFIRMED, NO_PROBE = 'exact', 'confirmed', 'no probe'
# a Source made by hostDemo, 1920x1080 canonical, 1800x1080 pixels (hostDemo's pixel aspect ratio is
# 16/15); the tests take the pixels from the report
LARGE_SOURCE = (1920, 1080)
LARGE_SOURCE_ARGS = ['-i', 'Source=rod:0,0,%d,%d' % LARGE_SOURCE]
# (#253, #267) over the plug-in's limit, G'MIC keeps only the frame's result, which the plug-in logs
# at Log Verbosity Level 1. OVER_LIMIT: no cache, the probes and the render are over it;
# OVER_AT_FULL_SIZE (functional/result_size.py), on the large Source: the probes (at most 256 pixels
# wide) are under 1 MB, the render at full size is over it. The result must land where it does with
# all the results kept.
OVER_LIMIT = {'OFX_GMIC_FRAME_CACHE_MB': '0'}
FRAME_SELECTED_NOTE = "G'MIC kept only this frame's result"
GEOMETRY_WARNING = "doesn't match the output"
# the plug-in's notes when it refines a prediction with thin probes, or confirms it with a probe at
# full size (see resultGeometry)
REFINED_NOTE = 'refined with thin probes'
CONFIRMED_NOTE = 'confirmed at full size'
ROD_TOLERANCE = 1e-3
TIMEOUT = 120
RENDER_SCALE = 0.5
# (#187) the filter that counts its layers (its .gmic definition has the same 16), with Source and
# Layer -1 to Layer -15 connected, Layer -k to a solid red k/16: (case, the inputs, the RGB value of
# its output): red, the number of images over 16; green, 1 if they came in order. An unconnected
# input ends the stack; with Layers from Source, every layer is Source. Blue: $_input_layers over
# 16 (#286), 2 (All) for input mode "*".
STACK_PLUGIN = 'eu.gmic.UserFileLayerStack'
STACK_LAYERS = 15
PLACE_LAYER_FILE = 'place-layer.pfm'  # (in the work directory)
PLACE_LAYER_SIZE = (40, 30)
# the positions of PLACE_LAYER_FILE as Layer -1, hostDemo's pixels from the bottom-left corner of
# the 160x120 Source: 60 pixels from its top, 16 pixels right, and 16 pixels left of it
PLACE_LAYER_POSITIONS = ((16, 30), (-16, 30))


def layer_inputs(name, at):
    """hostDemo's arguments of a filter that gets Layer -1, with Inputs at All.

    Args:
        name: the file of Layer -1, in the work directory.
        at: its position, hostDemo's pixels from Source's bottom-left corner.

    Returns:
        The -i and -s arguments: Layer -1 the file at that position, the other layer inputs
        unconnected, and Inputs at All (#289), so that the filter gets Layer -1.
    """
    # (hostDemo runs in a directory of the work directory, see render_plugins.work_dir)
    args = ['-i', 'Layer -1=file:../%s@%d,%d' % ((name,) + tuple(at)), '-s', 'Inputs=1']
    for k in range(2, STACK_LAYERS + 1):
        args += ['-i', 'Layer -%d=none' % k]
    return args


def stack_inputs(unconnected=(), layers=STACK_LAYERS):
    """hostDemo's inputs of STACK_PLUGIN or PAIR_PLUGIN (functional/layers.py).

    Args:
        unconnected: the layer inputs k that get none.
        layers: the number of layer inputs of the plug-in.

    Returns:
        The -i arguments: Source black, Layer -1 to Layer -layers red k/16 (or none).
    """
    args = ['-i', 'Source=solid:0,0,0,1']
    for k in range(1, layers + 1):
        spec = 'none' if k in unconnected else 'solid:%g,0,0,1' % (k / 16.0)
        args += ['-i', 'Layer -%d=%s' % (k, spec)]
    return args


PUSH_BUTTON = 'OfxParamTypePushButton'
# (the plug-in): follow the status's visibilities on any host, not only on Natron (#173)
STATUS_VISIBILITY_VAR = 'OFX_GMIC_TEST_STATUS_VISIBILITY'
STATUS_PROGRESS_ID = 'eu.gmic.status'  # (the plug-in) the progress of a run for the status


class ButtonCase(collections.namedtuple(
        'ButtonCase', 'pid button args output values keys secret large exact',
        defaults=(False, {}))):
    """A render after the press of a push button (#174), and what it must give.

    Attributes:
        pid: the plug-in id.
        button: the push button that is pressed, with an optional time (name[@time]).
        args: hostDemo's arguments before the press (-s name=value...).
        output: the RGB value of every output pixel.
        values: the values of parameters after the press (in the report: canonical coordinates for
            a point, 0..1 for a color), SPOT for the point that the status moves.
        keys: the keys of parameters after the press ([[time, value]...]).
        secret: the secret flag of parameters after the press.
        large: on a LARGE_SOURCE Source made by hostDemo, not the 160x120 input.
        exact: values of parameters after the press, compared exactly (no TOLERANCE).
    """


class StatusCase(collections.namedtuple(
        'StatusCase', 'pid args visibility output values secret enabled runs expected_log',
        defaults=((),))):
    """A render after user edits of a filter that sets a status (#173), and what it must give.

    Attributes:
        pid: the plug-in id.
        args: hostDemo's arguments: the edits (-s name=value...), or none.
        visibility: run with STATUS_VISIBILITY_VAR=1, so that the plug-in applies the status's
            visibilities as on Natron.
        output: the RGB value of every output pixel.
        values: the values of parameters after the edits.
        secret: the secret flag of parameters after the edits.
        enabled: the enabled flag of parameters after the edits.
        runs: the number of runs for the status (progresses with STATUS_PROGRESS_ID).
        expected_log: the texts of log lines that the case must give (e.g. a status mismatch),
            which are then no problem; empty for none.
    """


PRESS_LAYER_FILE = 'press-layer.pfm'  # (in the work directory)
PRESS_LAYER_SIZE = (450, 225)
SPOT = 'spot'  # User File Button's point: at 60%, 40% of the 160x120 input (y down in G'MIC)
USER_FILE = 'gmic_ofx.gmic'  # (install_user_file): the user filter file
# G'MIC-Qt's faves file (#185), in G'MIC's folder (functional/faves.py, functional/persistent.py)
FAVES_FILE = 'gmic_qt_faves.json'


def gmic_folder(work):
    """G'MIC's folder in the renders (gmic::path_rc()), where the plug-in reads its filter files.

    work/home/.config/gmic: HOME's .config/gmic, and on Windows %APPDATA%/gmic, as
    user_filters_test.main() sets APPDATA to work/home/.config.
    """
    return os.path.join(work, 'home', '.config', 'gmic')


def fave(name, original, command, values, visibilities=(), preview=None):
    """A fave of the faves file, as G'MIC-Qt writes it (FavesModelWriter::faveToJsonObject)."""
    if preview is None:
        preview = command + '_preview' if command == 'fx_userfile_faves' else command
    return {'Name': name, 'originalName': original, 'command': command, 'preview': preview,
            'defaultParameters': list(values), 'defaultVisibilities': list(visibilities)}


GENERAL_CONTEXT = render_plugins.GENERAL_CONTEXT


def first_render(report):
    """The first render of a parsed report.json (hostDemo --report), an empty dict if none."""
    renders = (report or {}).get('renders') or []
    return renders[0] if renders else {}


def source_rod(render):
    """Source's region of definition ([x1, y1, x2, y2]) in a render of a report, [] if none."""
    return ((render.get('inputs') or {}).get('Source') or {}).get('regionOfDefinition') or []


def output_rod(render):
    """The output's region of definition ([x1, y1, x2, y2]) in a render of a report, [] if none."""
    return (render.get('regionOfDefinition') or {}).get('rod') or []


def source_par(report):
    """Source's pixel aspect ratio in a parsed report.json, 1 if none."""
    return (((report.get('clipPreferences') or {}).get('clips') or {}).get('Source') or {}).get(
        'pixelAspectRatio') or 1.0


def expected_rod(src, par, width, height, pos):
    """The canonical region of definition of a result of width x height pixels.

    Args:
        src: Source's region of definition [x1, y1, x2, y2].
        par: the pixel aspect ratio.
        width: the result's width in pixels.
        height: the result's height in pixels.
        pos: the result's position, as in GeometryCase: the pos(x,y) of a layout's result, in
            pixels from Source's top-left corner (y down), or AT_SOURCE_BOTTOM (Source's
            bottom-left corner).

    Returns:
        [x1, y1, x2, y2].
    """
    if pos == AT_SOURCE_BOTTOM:
        x1, y1 = src[0], src[1]
    else:
        x1, y1 = src[0] + pos[0] * par, src[3] - pos[1] - height
    return [x1, y1, x1 + width * par, y1 + height]


def check_split(report, directory):
    """Checks an output whose top half is opaque red and bottom half opaque green (SPLIT).

    Args:
        report: the parsed report.json of the render.
        directory: the render's directory, with its output files.

    Returns:
        A list of problems, empty if every row of the output file (bottom row first) has its color.
    """
    output = first_render(report).get('output') or {}
    files = [f for f in output.get('files') or [] if not f.endswith('.alpha.pfm')]
    image = render_plugins.read_pfm(os.path.join(directory, files[0])) if files else None
    if not image or image[2] != 3:
        return ['no RGB output file (%s)' % output.get('files')]
    width, height, _, values = image
    problems = []
    for row in range(height):
        # (PFM: bottom row first)
        expected = (0.0, 1.0, 0.0) if row < height // 2 else (1.0, 0.0, 0.0)
        pixels = values[row * width * 3:(row + 1) * width * 3]
        if any(abs(v - expected[k % 3]) > TOLERANCE for k, v in enumerate(pixels)):
            problems.append('row %d from the bottom (of %d) is not %s' % (row, height, expected))
            break
    lows, highs = output.get('min') or [], output.get('max') or []
    if len(lows) < 4 or len(highs) < 4 or None in (lows[3], highs[3]) or min(lows[3], highs[3]) < 1.0 - TOLERANCE:
        problems.append('not opaque (alpha in %s, %s)' % (lows[3:4], highs[3:4]))
    return problems


def check_output(report, expected):
    """Checks that the first output of a render has every pixel of the expected color.

    Args:
        report: the parsed report.json of the render (hostDemo --report).
        expected: the RGB value of every output pixel.

    Returns:
        A list of problems, empty if the output is right.
    """
    output = first_render(report).get('output') or {}
    if not output.get('files'):
        return ['no output file in the report']
    width, height = output.get('w') or 0, output.get('h') or 0
    if width * height <= 0:
        return ['empty output (%sx%s)' % (width, height)]
    problems = []
    lows, highs = output.get('min') or [], output.get('max') or []
    for c, value in enumerate(expected):
        if c >= len(lows) or c >= len(highs) or lows[c] is None or highs[c] is None:
            problems.append('no channel %d in the output (%s)' % (c, output.get('comps')))
        elif abs(lows[c] - value) > TOLERANCE or abs(highs[c] - value) > TOLERANCE:
            problems.append('channel %d is in [%g, %g], expected %g'
                            % (c, lows[c], highs[c], value))
    return problems


def check_padded(report, color):
    """Checks an output with a part of an opaque color and the rest transparent black.

    Args:
        report: the parsed report.json of the render.
        color: the RGBA value of the result's pixels.

    Returns:
        A list of problems, empty if every channel goes from 0 to its value in color.
    """
    renders = report.get('renders') or []
    output = (renders[0].get('output') if renders else None) or {}
    lows, highs = output.get('min') or [], output.get('max') or []
    if len(lows) < 4 or len(highs) < 4 or None in lows[:4] or None in highs[:4]:
        return ['no RGBA output (%s, %s)' % (lows, highs)]
    expected = [(0.0, v) for v in color]
    return ['channel %d is in [%g, %g], expected [%g, %g]' % (c, lows[c], highs[c], lo, hi)
            for c, (lo, hi) in enumerate(expected)
            if abs(lows[c] - lo) > TOLERANCE or abs(highs[c] - hi) > TOLERANCE]


def check_geometry(host, plugins, work, cases):
    """Renders each of the cases, and checks the output's size and region of definition.

    Args:
        host: the path of hostDemo.
        plugins: the directory with GMICn.ofx.bundle.
        work: the work directory, with the user file installed.
        cases: the GeometryCase's.

    Returns:
        A list of problems, empty if every output has the expected size, position and color.
    """
    problems = []
    for pid, args, geometry, color, warns, path, frame, env, note in cases:
        name = '%s %s frame %s%s' % (pid, ' '.join(args), frame,
                                     ''.join(' %s=%s' % kv for kv in sorted((env or {}).items())))
        large = LARGE_SOURCE_ARGS[1] in args
        clips = [] if large or args is OFFSET_SOURCE else ['Source']
        result = render_plugins.render(host, args, plugins, work, TIMEOUT, (pid, CONTEXT, clips), frame=frame,
                                       extra_env=env)
        problem, errors, log = result.problem, result.errors, result.log
        if problem:
            problems.append('%s: %s %s' % (name, problem, ' '.join(errors)))
            continue
        if note and note not in log:
            problems.append('%s: no "%s" in the log' % (name, note))
        if REFINED_NOTE in log:
            problems.append('%s: refined with thin probes (expected %s)' % (name, path))
        if (CONFIRMED_NOTE in log) != (path == CONFIRMED):
            problems.append('%s: %s' % (name, 'not confirmed at full size' if path == CONFIRMED
                                        else 'confirmed at full size (expected %s)' % path))
        if (GEOMETRY_WARNING in log) != warns:
            problems.append('%s: %s' % (name, 'no warning that the result does not match the output'
                                        if warns else 'the result does not match the output'))
        report = result.report
        if isinstance(color, Padded):
            problems += ['%s: %s' % (name, p) for p in check_padded(report, color.color)]
        elif color == SPLIT:
            problems += ['%s: %s' % (name, p) for p in check_split(report, render_plugins.work_dir(work, pid))]
        else:
            problems += ['%s: %s' % (name, p) for p in check_output(report, color)]
        first = first_render(report)
        output = first.get('output') or {}
        # ([x1, y1, x2, y2] in canonical coordinates)
        rod = output_rod(first)
        src = source_rod(first)
        if len(src) != 4:
            problems.append('%s: no region of definition of Source' % name)
            continue
        if large:
            # (made by hostDemo: its pixel aspect ratio from the report)
            par = source_par(report)
            src_w, src_h = round((src[2] - src[0]) / par), round(src[3] - src[1])
        else:
            # Source's pixels: the file's (render scale 1), so the pixel aspect ratio is its RoD
            # width over its pixel width
            src_w, src_h = render_plugins.INPUT_WIDTH, render_plugins.INPUT_HEIGHT
            par = (src[2] - src[0]) / src_w
        sx, sy, pos = geometry
        width, height = round(src_w * sx), round(src_h * sy)
        expected = expected_rod(src, par, width, height, pos)
        if (output.get('w'), output.get('h')) != (width, height):
            problems.append('%s: the output is %sx%s, expected %dx%d'
                            % (name, output.get('w'), output.get('h'), width, height))
        if len(rod) != 4 or any(abs(r - e) > ROD_TOLERANCE for r, e in zip(rod, expected)):
            problems.append('%s: the region of definition is %s, expected %s (Source: %s)'
                            % (name, rod, expected, src))
    return problems


def same_value(value, expected):
    """Is a parameter value of the report the expected one (numbers within TOLERANCE)?"""
    if isinstance(expected, bool) or isinstance(value, bool):
        return value is expected
    if isinstance(expected, (int, float)):
        return isinstance(value, (int, float)) and abs(value - expected) <= TOLERANCE
    if isinstance(expected, list):
        return (isinstance(value, list) and len(value) == len(expected) and
                all(same_value(v, e) for v, e in zip(value, expected)))
    return value == expected


def render_report(host, plugins, work, pid, host_args, output, extra_env=None, expected_log=(),
                  clips=('Source',)):
    """Renders a plug-in of the user file, and checks that its output is uniform.

    Args:
        host: the path of hostDemo.
        plugins: the directory with GMICn.ofx.bundle.
        work: the work directory, with the user file installed.
        pid: the plug-in id.
        host_args: hostDemo's arguments before the render (-s name=value...).
        output: the RGB value of every output pixel.
        extra_env: environment variables of the render, if any.
        expected_log: texts of log lines that are no problem (see render_plugins.render()).
        clips: the input clips that get the 160x120 input (none: hostDemo makes them).

    Returns:
        (problems, report, log): a list of problems, empty if the render gave the output, the
        parsed report.json (None if the render failed), and hostDemo's log.
    """
    result = render_plugins.render(host, host_args, plugins, work, TIMEOUT,
                                   (pid, CONTEXT, list(clips)), extra_env=extra_env,
                                   expected_log=expected_log)
    problem, errors, log = result.problem, result.errors, result.log
    if problem:
        return ['%s %s' % (problem, ' '.join(errors))], None, log
    return check_output(result.report, output), result.report, log


def check_buttons(host, plugins, work, cases):
    """Renders each of the cases after the press of its button, and checks the result.

    Args:
        host: the path of hostDemo.
        plugins: the directory with GMICn.ofx.bundle.
        work: the work directory, with the user file installed.
        cases: the ButtonCase's.

    Returns:
        A list of problems, empty if every press gave the expected parameters and output.
    """
    problems = []
    for case in cases:
        name = '%s, %s pressed' % (case.pid, case.button)
        button = case.button.split('@')[0]
        if case.large:
            name += ' on the large Source'
            source_args, clips = LARGE_SOURCE_ARGS, []
        else:
            source_args, clips = [], ['Source']
        found, report, _ = render_report(host, plugins, work, case.pid,
                                         source_args + case.args + ['-s', case.button],
                                         case.output, clips=clips)
        problems += ['%s: %s' % (name, p) for p in found]
        if report is None:
            continue
        params = report.get('params') or {}
        if (params.get(button) or {}).get('type') != PUSH_BUTTON:
            problems.append('%s: %s is not a push button (%s)'
                            % (name, button, params.get(button)))
        par = source_par(report)
        for param, expected in case.values.items():
            if expected == SPOT:
                expected = [0.6 * 160 * par, (1 - 0.4) * 120]
            value = (params.get(param) or {}).get('value')
            if not same_value(value, expected):
                problems.append('%s: %s is %r, expected %r' % (name, param, value, expected))
        for param, expected in case.exact.items():
            value = (params.get(param) or {}).get('value')
            if value != expected:
                problems.append('%s: %s is %r, expected exactly %r'
                                % (name, param, value, expected))
        for param, expected in case.keys.items():
            keys = (params.get(param) or {}).get('keys')
            if not same_value(keys, expected):
                problems.append('%s: the keys of %s are %r, expected %r'
                                % (name, param, keys, expected))
        for param, expected in case.secret.items():
            secret = (params.get(param) or {}).get('secret')
            if secret is not expected:
                problems.append('%s: %s has secret %r, expected %r'
                                % (name, param, secret, expected))
    return problems


def check_status(host, plugins, work, cases):
    """Renders each of the cases after its edits, and checks the result.

    Args:
        host: the path of hostDemo.
        plugins: the directory with GMICn.ofx.bundle.
        work: the work directory, with the user file installed.
        cases: the StatusCase's.

    Returns:
        A list of problems, empty if the edits gave the expected parameters and output.
    """
    problems = []
    for case in cases:
        name = '%s, %s%s' % (case.pid, ' '.join(case.args) or 'no edit',
                             ', %s=1' % STATUS_VISIBILITY_VAR if case.visibility else '')
        extra_env = {STATUS_VISIBILITY_VAR: '1'} if case.visibility else None
        found, report, log = render_report(host, plugins, work, case.pid, case.args,
                                           case.output, extra_env, case.expected_log)
        problems += ['%s: no log line with %r' % (name, e) for e in case.expected_log
                     if e not in log]
        problems += ['%s: %s' % (name, p) for p in found]
        if report is None:
            continue
        runs = sum(1 for p in report.get('progress') or [] if p.get('id') == STATUS_PROGRESS_ID)
        if runs != case.runs:
            problems.append('%s: %d runs for the status, expected %d' % (name, runs, case.runs))
        params = report.get('params') or {}
        for flag, expectations in (('value', case.values), ('secret', case.secret),
                                   ('enabled', case.enabled)):
            for param, expected in expectations.items():
                value = (params.get(param) or {}).get(flag)
                if not same_value(value, expected):
                    problems.append('%s: %s has %s %r, expected %r'
                                    % (name, param, flag, value, expected))
    return problems


def ofxh_changes(plugins, work, ofxh_dir, pid, param, steps):
    """Makes changes to an instance of a plug-in with clip_changes_host.py, on the ofxh module.

    Args:
        plugins: the directory with GMICn.ofx.bundle.
        work: the work directory, with the user file installed.
        ofxh_dir: the directory of the ofxh module.
        pid: the plug-in id.
        param: the parameter whose value is reported after each change.
        steps: the changes (see clip_changes_host.py).

    Returns:
        (results, problems): for each change, [the value of param after it, the number of runs for
        the status it made], and a list of problems, empty if the host ran.
    """
    env = render_plugins.render_env(plugins, work)
    env['PYTHONPATH'] = os.pathsep.join(p for p in (ofxh_dir, env.get('PYTHONPATH')) if p)
    env['OMP_NUM_THREADS'] = os.environ.get('OMP_NUM_THREADS', '2')
    cmd = [sys.executable, os.path.join(HERE, 'clip_changes_host.py'), plugins, pid, param,
           json.dumps(steps)]
    try:
        p = subprocess.run(cmd, cwd=work, env=env, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                           timeout=TIMEOUT, check=False)
    except subprocess.TimeoutExpired:
        return [], ['%s: changes: timeout after %ds' % (pid, TIMEOUT)]
    if p.returncode != 0:
        return [], ['%s: changes: exit status %d: %s'
                    % (pid, p.returncode, p.stderr.decode('utf-8', 'replace')[-2000:])]
    results = json.loads(p.stdout.decode('utf-8').splitlines()[-1])
    if len(results) != len(steps):
        return results, ['%s: %d results for %d changes' % (pid, len(results), len(steps))]
    return results, []


def check_render_color(render, expected):
    """Checks that every pixel of a render's output has the expected RGBA value.

    Args:
        render: a render of a parsed report.json (hostDemo --report).
        expected: the RGBA value of every output pixel.

    Returns:
        A list of problems, empty if the output is right.
    """
    output = render.get('output') or {}
    lows, highs = output.get('min') or [], output.get('max') or []
    if len(lows) < len(expected) or len(highs) < len(expected):
        return ['%d channels in the output (%s), expected %d'
                % (min(len(lows), len(highs)), output.get('comps'), len(expected))]
    return ['channel %d is in [%g, %g], expected %g' % (c, lows[c], highs[c], value)
            for c, value in enumerate(expected)
            if abs(lows[c] - value) > TOLERANCE or abs(highs[c] - value) > TOLERANCE]


def describe(host, plugins, work, pid, extra_env=None):
    """Describes a plug-in with hostDemo --describe, in the environment of render_plugins.render().

    Args:
        host: the path of hostDemo.
        plugins: the directory with GMICn.ofx.bundle.
        work: the work directory, with the user file installed.
        pid: the plug-in id.
        extra_env: environment variables to set, if any.

    Returns:
        (problem, params, log): None and the parameters of the filter context (name: parsed
        descriptor), or a problem and None; and hostDemo's output.
    """
    d = render_plugins.work_dir(work, pid + '.describe')
    shutil.rmtree(d, ignore_errors=True)
    os.makedirs(d)
    env = render_plugins.render_env(plugins, work)
    env.update(extra_env or {})
    cmd = [host, '--no-std-paths', '--no-cache', '--quiet', '-p', pid, '--describe', 'describe.json']
    try:
        p = subprocess.run(cmd, cwd=d, env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                           timeout=TIMEOUT)
    except subprocess.TimeoutExpired:
        return 'describe: timeout', None, ''
    log = p.stdout.decode('utf-8', 'replace')
    if p.returncode != 0:
        return 'describe: exit status %d' % p.returncode, None, log
    try:
        with open(os.path.join(d, 'describe.json'), encoding='utf-8') as f:
            desc = json.load(f)
    except (OSError, ValueError) as e:
        return 'describe: no description: %s' % e, None, log
    params = ((desc.get('contexts') or {}).get(CONTEXT) or {}).get('params') or []
    return None, collections.OrderedDict((q.get('name'), q) for q in params), log
