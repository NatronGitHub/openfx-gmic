"""The state that a filter's preview command leaves: _persistent and its status (#206).

User File Persistent and User File Persistent Store need the _persistent variable (a string, or an
image from 'store') and the status that their preview command sets
(https://github.com/NatronGitHub/openfx-gmic/issues/206): their outputs (EXPECTED, which the driver
renders) show that the plug-in ran the preview command first, and gave both to the main command.
User File Persistent Count counts its renders in _persistent, which the plug-in keeps per node, as
G'MIC-Qt keeps it for its filter: rendered at frames 0, 1 and 2 in one hostDemo run, its outputs
must count 1, 2, 3... (one per render, each view of a frame too), but start again at each render
of an input that changes with the time (G'MIC-Qt's is for one image). User File Persistent Status's
preview fails if it gets the _persistent of an earlier run without the value that the run's status
gave its parameter, which a render can't set: its renders at frames 0 to 2 must succeed (green).
With --ofxh, two instances in one process (clip_changes_host.py) must count their own renders; a
failed render must leave the count, the press of a button must add to it (but not on a Source larger
than the press's preview image, a smaller copy), and a change of Inputs or a fave picked must start
it again, as G'MIC-Qt empties _persistent when its input mode changes or a fave is selected.
With --ofxh, the press of User File Full Image Press's button, whose preview is of the full image
("*"), must run its preview on a large Source at full size, as G'MIC-Qt does, not on its 512-pixel
preview image, and the next render must start with the _persistent that the press left.
With --ofxh, User File Persistent Size keeps Kilobytes in _persistent, with a 1 MB budget
(OFX_GMIC_FRAME_CACHE_MB): the values that the plug-in counts (its OFX_GMIC_TEST_PERSISTENT_LOG
lines) must be those of the nodes, over the budget the least recently used must go, as a reset, a
value larger than the budget must not be kept, a failed render must leave the value, a change of
Inputs or a node destroyed must free it, and none may be counted once the nodes are destroyed (not
checked: an aborted render, Natron's render clones, the purge of the caches, which ofxh can't make).
"""
import json
import os
import re
import subprocess
import sys
import render_plugins
import harness


# plug-in id: the RGB color of its output: the main command's result, with the preview's
# _persistent (red) and status (green, blue; #206), and with an image stored in _persistent
EXPECTED = {
    'eu.gmic.UserFilePersistent': (0.75, 0.5, 0.3),
    'eu.gmic.UserFilePersistentStore': (0.25, 0.5, 0.75),
}
# the filter that counts its renders in _persistent (check_persistent): with hostDemo, the frames
# of one run, with Inputs at Active, on the test's input (the same at every frame: the count goes
# on) and on hostDemo's default input, a grey level of the time (other inputs at each render: it
# starts again); with
# clip_changes_host.py, (step, [its count (None: the render failed), or Step after a change; the
# runs for the status that it made]) on two instances (0 and 1), from Inputs at All (the default of
# "*")
PERSISTENT_PLUGIN = 'eu.gmic.UserFilePersistentCount'
# its preview fails if the render starts with the _persistent of the previous render, but not the
# value that its status set (check_persistent): rendered at these frames, every output is green
PERSISTENT_STATUS_PLUGIN = 'eu.gmic.UserFilePersistentStatus'
PERSISTENT_FRAMES = '0,1,2'
PERSISTENT_FAVE = harness.fave('Twice', 'User File Persistent Count', 'fx_userfile_persistent_count',
                               ['2', '0', '0'], preview='fx_userfile_persistent_count_preview')
PERSISTENT_STEPS = [
    (['render', 0], [1, 0]),
    (['render', 0], [2, 0]),
    (['render', 1], [1, 0]),  # (another node: its own count)
    (['render', 0], [3, 0]),
    (['set', 'Fail', True], [1, 0]),
    (['render', 0], [None, 0]),  # (a failed render leaves _persistent as it was)
    (['set', 'Fail', False], [1, 0]),
    (['render', 0], [4, 0]),
    (['press', 'Add Ten'], [1, 1]),  # (the press's run reads and sets it)
    (['render', 0], [15, 0]),
    (['set', 'Inputs', 0], [1, 0]),  # Active: the count starts again
    (['render', 0], [1, 0]),
    (['render', 1], [2, 0]),
    (['set', 'Fave', 1], [2, 0]),  # Twice (Step 2): the count starts again
    (['render', 0], [2, 0]),
    (['render', 0], [4, 0]),
    (['render', 1], [3, 0]),
]
# the filter whose _persistent is Kilobytes of values (check_persistent_memory), with a 1 MB budget,
# where two nodes' 400 KB fit, not 700 + 400 KB: (step, [Kilobytes after a change, or 255 if the
# render started with its value, 0 if not (None: failed); runs], (nodes with a value, their
# total in KB) after the step, from the plug-in's OFX_GMIC_TEST_PERSISTENT_LOG lines). Over the
# budget, the least recently used value goes (a value in use stays), as a reset; a value larger
# than the budget is not kept, alone (the others stay, also with Output Layer "Frame"), with a log
# line and a warning on the node; a node destroyed, or a change of Inputs, frees its value; and all
# are freed once the nodes are destroyed.
PERSISTENT_SIZE_PLUGIN = 'eu.gmic.UserFilePersistentSize'
PERSISTENT_SIZE_ENV = {'OFX_GMIC_FRAME_CACHE_MB': '1', 'OFX_GMIC_TEST_PERSISTENT_LOG': '1'}
PERSISTENT_LOG = re.compile(r'openfx-gmic: test: _persistent: (\d+) bytes in (\d+) nodes')
PERSISTENT_SIZE_STEPS = [
    (['render', 0], [0, 0], (1, 400)),
    (['render', 0], [255, 0], (1, 400)),
    (['render', 1], [0, 0], (2, 800)),
    (['render', 1], [255, 0], (2, 800)),
    (['set', 'Fail', True], [400, 0], (2, 800)),
    (['render', 0], [None, 0], (2, 800)),  # (a failed run leaves the value, and frees its own)
    (['set', 'Fail', False], [400, 0], (2, 800)),
    (['render', 0], [255, 0], (2, 800)),
    (['set', 'Kilobytes', 700], [700, 0], (2, 800)),
    (['render', 0], [255, 0], (1, 700)),  # (node 1's value, the least recently used, goes)
    (['render', 1], [0, 0], (1, 400)),  # (... as a reset; then node 0's goes)
    (['set', 'Kilobytes', 2000], [2000, 0], (1, 400)),
    (['render', 0], [0, 0], (1, 400)),  # (larger than the budget: not kept, and node 1's stays)
    (['render', 1], [255, 0], (1, 400)),
    # (with Output Layer "Frame", whose result is kept before the run ends: node 1's still stays)
    (['set', 'Output Layer', 11], [2000, 0], (1, 400)),
    (['render', 0], [0, 0], (1, 400)),
    (['set', 'Output Layer', 0], [2000, 0], (1, 400)),
    (['render', 0], [0, 0], (1, 400)),
    (['set', 'Kilobytes', 100], [100, 0], (1, 400)),
    (['render', 0], [0, 0], (2, 500)),
    (['set', 'Inputs', 0], [100, 0], (1, 400)),  # (a reset frees it)
    (['render', 0], [0, 0], (2, 500)),
    (['destroy', 1], [None, 0], (1, 100)),  # (a node destroyed frees its value)
]
# the plug-in's log line when a value larger than the budget is not kept (PERSISTENT_SIZE_STEPS
# makes three)
PERSISTENT_TOO_LARGE = 'is larger than the memory budget (OFX_GMIC_FRAME_CACHE_MB): not kept'
# ... and the warning on the node, by the render
PERSISTENT_TOO_LARGE_WARNING = "persistent warning: The filter's _persistent variable is larger than the memory budget"
# (the same filter) with OFX_GMIC_FRAME_CACHE_MB=0, which keeps no value, without a message
PERSISTENT_NONE_ENV = {'OFX_GMIC_FRAME_CACHE_MB': '0', 'OFX_GMIC_TEST_PERSISTENT_LOG': '1'}
PERSISTENT_NONE_STEPS = [
    (['render', 0], [0, 0]),
    (['render', 0], [0, 0]),
]
# a filter whose preview is of the full image ("*"): its press, on a Source larger than G'MIC-Qt's
# preview image, must run on it at full size (check_full_image_press): (step, [Width, or the red of
# a render, runs])
FULL_PRESS_PLUGIN = 'eu.gmic.UserFileFullImagePress'
FULL_PRESS_STEPS = [
    (['press', 'Measure'], [640, 1]),
    (['render', 0], [7, 0]),  # (the press's _persistent, for the full-size inputs)
]
# (the same) on a Source larger than G'MIC-Qt's preview image: a press runs on a smaller copy,
# and what it leaves is not a full-size render's
PERSISTENT_LARGE_SIZE = '640x480'
PERSISTENT_LARGE_STEPS = [
    (['render', 0], [1, 0]),
    (['press', 'Add Ten'], [1, 1]),
    (['render', 0], [1, 0]),  # (the press's value was for the smaller copy)
    (['render', 0], [2, 0]),
]


def check_persistent(host, plugins, work, ofxh_dir):
    """Renders PERSISTENT_PLUGIN, whose output counts its renders in _persistent, kept per node.

    Args:
        host: the path of hostDemo.
        plugins: the directory with GMICn.ofx.bundle.
        work: the work directory, with the user file installed.
        ofxh_dir: the directory of the ofxh module, for the renders of two instances; None to skip
            them.

    Returns:
        A list of problems, empty if hostDemo's renders of PERSISTENT_FRAMES counted 1, 2, 3... on
        the test's input, and started again at each render on hostDemo's default input, those of
        PERSISTENT_STATUS_PLUGIN are green, and each of PERSISTENT_STEPS gave its count, or Step,
        and runs.
    """
    problems = []
    renders = 0
    # (Inputs at Active: Source alone, not hostDemo's default layer inputs, which change with the time)
    for name, host_args, clips, restarts in (('the test\'s input', ['-s', 'Inputs=0'], ['Source'], False),
                                             ("hostDemo's default input",
                                              ['-i', 'Source=default', '-s', 'Inputs=0'], [], True)):
        result = render_plugins.render(host, host_args, plugins, work, harness.TIMEOUT,
                                       (PERSISTENT_PLUGIN, harness.CONTEXT, clips), frame=PERSISTENT_FRAMES)
        if result.problem:
            problems.append('%s, %s: %s %s' % (PERSISTENT_PLUGIN, name, result.problem, ' '.join(result.errors)))
            continue
        counts = []
        for r in result.report.get('renders') or []:
            output = r.get('output') or {}
            lows, highs = output.get('min') or [0], output.get('max') or [0]
            counts.append(round(lows[0] * 255) if lows[0] == highs[0] else None)
        # (each view of a frame is a render; hostDemo's default input differs at each render: the
        # time, and the view that it draws)
        expected = [1] * len(counts) if restarts else list(range(1, len(counts) + 1))
        renders += len(counts)
        if len(counts) < 3 or counts != expected:
            problems.append('%s, %s: the renders of frames %s count %r, expected %r'
                            % (PERSISTENT_PLUGIN, name, PERSISTENT_FRAMES, counts, expected))
    result = render_plugins.render(host, [], plugins, work, harness.TIMEOUT,
                                   (PERSISTENT_STATUS_PLUGIN, harness.CONTEXT, ['Source']), frame=PERSISTENT_FRAMES)
    if result.problem:
        problems.append('%s: %s %s' % (PERSISTENT_STATUS_PLUGIN, result.problem, ' '.join(result.errors)))
    else:
        for r in result.report.get('renders') or []:
            problems += ['%s, at time %s: %s' % (PERSISTENT_STATUS_PLUGIN, r.get('time'), p)
                         for p in harness.check_render_color(r, (0.0, 1.0, 0.0, 1.0))]
            renders += 1
    if not ofxh_dir:
        print('_persistent per node: %d renders checked (two nodes: not checked, no --ofxh)' % renders)
        return problems
    path = os.path.join(work, 'home', '.config', 'gmic', harness.FAVES_FILE)
    with open(path, 'w', encoding='utf-8') as f:
        json.dump([PERSISTENT_FAVE], f, indent=4)
    try:
        problems += host_steps(plugins, work, ofxh_dir, PERSISTENT_PLUGIN, 'Step', 'two nodes', PERSISTENT_STEPS)[0]
        problems += host_steps(plugins, work, ofxh_dir, PERSISTENT_PLUGIN, 'Step', 'a large input',
                               PERSISTENT_LARGE_STEPS, PERSISTENT_LARGE_SIZE)[0]
    finally:
        os.remove(path)
    if not problems:
        print('_persistent per node: %d renders and %d steps checked'
              % (renders, len(PERSISTENT_STEPS) + len(PERSISTENT_LARGE_STEPS)))
    return problems


def check_full_image_press(plugins, work, ofxh_dir):
    """Presses FULL_PRESS_PLUGIN's button on a large Source: its full-image preview gets it at full size.

    Args:
        plugins: the directory with GMICn.ofx.bundle.
        work: the work directory, with the user file installed.
        ofxh_dir: the directory of the ofxh module.

    Returns:
        A list of problems, empty if each of FULL_PRESS_STEPS gave its Width and runs.
    """
    problems = host_steps(plugins, work, ofxh_dir, FULL_PRESS_PLUGIN, 'Width', 'a large input', FULL_PRESS_STEPS,
                          PERSISTENT_LARGE_SIZE)[0]
    if not problems:
        print('full-image preview: the press on a %s Source runs at full size' % PERSISTENT_LARGE_SIZE)
    return problems


def check_persistent_memory(plugins, work, ofxh_dir):
    """Checks that the nodes' _persistent values count in the memory budget, and are all freed.

    Args:
        plugins: the directory with GMICn.ofx.bundle.
        work: the work directory, with the user file installed.
        ofxh_dir: the directory of the ofxh module.

    Returns:
        A list of problems, empty if each of PERSISTENT_SIZE_STEPS gave its result and left its
        values counted (a stored image is its Kilobytes and a header: at most 4 KB more), and if
        none was counted once the nodes were destroyed.
    """
    cases = [(step, expected) for step, expected, _ in PERSISTENT_SIZE_STEPS]
    problems, log = host_steps(plugins, work, ofxh_dir, PERSISTENT_SIZE_PLUGIN, 'Kilobytes', 'memory', cases,
                               extra_env=PERSISTENT_SIZE_ENV)
    if problems:
        return problems
    counted, after = (0, 0), {}
    for line in log.splitlines():
        m = PERSISTENT_LOG.search(line)
        if m:
            counted = (int(m.group(2)), int(m.group(1)))
        elif line.startswith('clip_changes_host: step '):
            after[int(line.split()[-1])] = counted
        elif line == 'clip_changes_host: destroyed':
            after['destroyed'] = counted
    for k, (step, _, (nodes, kilobytes)) in enumerate(PERSISTENT_SIZE_STEPS):
        got_nodes, got_bytes = after.get(k, (None, None))
        if (got_nodes != nodes or got_bytes is None
                or not kilobytes * 1024 <= got_bytes <= kilobytes * 1024 + 4096 * nodes):
            problems.append('%s, after %s: %r nodes with %r bytes counted, expected %d with %d KB'
                            % (PERSISTENT_SIZE_PLUGIN, step, got_nodes, got_bytes, nodes, kilobytes))
    for text in (PERSISTENT_TOO_LARGE, PERSISTENT_TOO_LARGE_WARNING):
        if log.count(text) != 3:
            problems.append('%s: %d lines "%s", expected 3' % (PERSISTENT_SIZE_PLUGIN, log.count(text), text))
    found, log = host_steps(plugins, work, ofxh_dir, PERSISTENT_SIZE_PLUGIN, 'Kilobytes', 'no budget',
                            PERSISTENT_NONE_STEPS, extra_env=PERSISTENT_NONE_ENV)
    problems += found
    if 'larger than the memory budget' in log or not log.rstrip().endswith('clip_changes_host: destroyed'):
        problems.append('%s, OFX_GMIC_FRAME_CACHE_MB=0: a message that the value is too large, or no end: %s'
                        % (PERSISTENT_SIZE_PLUGIN, log[-500:]))
    if after.get('destroyed') != (0, 0):
        problems.append('%s: %r (nodes, bytes) counted once the nodes were destroyed, expected none'
                        % (PERSISTENT_SIZE_PLUGIN, after.get('destroyed')))
    if not problems:
        print('_persistent in the memory budget: %d steps checked, all freed; none kept with no budget'
              % len(PERSISTENT_SIZE_STEPS))
    return problems


def host_steps(plugins, work, ofxh_dir, pid, param, name, cases, size=None, extra_env=None):
    """Makes the steps of cases on a plug-in with clip_changes_host.py, and checks their results.

    Args:
        plugins: the directory with GMICn.ofx.bundle.
        work: the work directory, with the user file (and the faves file, if any) installed.
        ofxh_dir: the directory of the ofxh module.
        pid: the plug-in id.
        param: the parameter whose value the host reports after a change.
        name: what the cases check, for the problems.
        cases: (step, [param's value or a render's red, runs]) pairs, as PERSISTENT_STEPS.
        size: the inputs' size, 'WxH' (None: the host's default).
        extra_env: environment variables of the host, if any.

    Returns:
        (problems, log): a list of problems, empty if each step gave its result, and the host's
        stderr (with the plug-in's messages).
    """
    env = render_plugins.render_env(plugins, work)
    env.update(extra_env or {})
    env['PYTHONPATH'] = os.pathsep.join(p for p in (ofxh_dir, env.get('PYTHONPATH')) if p)
    env['OMP_NUM_THREADS'] = os.environ.get('OMP_NUM_THREADS', '2')
    cmd = [sys.executable, os.path.join(harness.HERE, 'clip_changes_host.py'), plugins, pid, param,
           json.dumps([step for step, _ in cases])] + ([size] if size else [])
    try:
        p = subprocess.run(cmd, cwd=work, env=env, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                           timeout=harness.TIMEOUT, check=False)
    except subprocess.TimeoutExpired:
        return ['%s: %s: timeout after %ds' % (pid, name, harness.TIMEOUT)], ''
    log = p.stderr.decode('utf-8', 'replace')
    if p.returncode != 0:
        return ['%s: %s: exit status %d: %s' % (pid, name, p.returncode, log[-2000:])], log
    lines = p.stdout.decode('utf-8').splitlines()
    if not lines:
        return ['%s: %s: no output' % (pid, name)], log
    results = json.loads(lines[-1])
    problems = ['%s, %s, after %s: [%s or red, runs] %r, expected %r' % (pid, name, step, param, got, expected)
                for (step, expected), got in zip(cases, results) if got != expected]
    if len(results) != len(cases):
        problems.append('%s: %s: %d results for %d steps' % (pid, name, len(results), len(cases)))
    return problems, log


def run(ctx):
    """Runs the checks of this case file (those of two nodes only with --ofxh).

    Args:
        ctx: the run's harness.Context.

    Returns:
        A list of problems, empty if every check passed.
    """
    problems = check_persistent(ctx.host, ctx.plugins, ctx.work, ctx.ofxh_dir)
    if ctx.ofxh_dir:
        problems += check_full_image_press(ctx.plugins, ctx.work, ctx.ofxh_dir)
        problems += check_persistent_memory(ctx.plugins, ctx.work, ctx.ofxh_dir)
    else:
        print('_persistent in the memory budget: not checked (no --ofxh)')
    return problems
