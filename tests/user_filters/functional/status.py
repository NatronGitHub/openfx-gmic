"""The status that a filter's preview command sets, after edits and button presses (#173, #174).

User File Run Variables fills its output with what the plug-in gives G'MIC on every run, as
G'MIC-Qt ($_host, $_input_layers, $_output_mode, the input's layer name): its output is in EXPECTED,
which the driver renders.
User File Button and User File Status Visibility have push buttons
(https://github.com/NatronGitHub/openfx-gmic/issues/174): renders get 0 for them, and a press
(hostDemo's -s <button>, an instance changed action) runs the preview command once with 1, whose
status sets parameter values, which the report's params then show, also as a key of an animated
parameter. User File Press Size's press gets G'MIC-Qt's preview image, at most 512 pixels.
User File Status Edit sets a status after each edit (hostDemo's -s name=value,
https://github.com/NatronGitHub/openfx-gmic/issues/173): the plug-in runs the preview command at
the end of the edit, and sets the values and, with OFX_GMIC_TEST_STATUS_VISIBILITY=1 (as on
Natron), the secret and enabled flags that it gives. User File Status Text's status gives its texts
escape sequences (\\n, \\t...), which a text() decodes and a file(), folder() or value() keeps,
as G'MIC-Qt (#254).
User File Status Color's status gives its colors values that G'MIC-Qt ignores (a channel that is
not an integer): they must keep theirs; a fourth value is ignored for a color without alpha, and
a color with alpha that gets 3 values is clamped to 0..255 and opaque.
User File Status Folders' status gives its folder() and fileout() back, and reads its file: after
edits, on hostDemo and (with --ofxh) on clip_changes_host.py, they must keep the user's values and
the runs for the status must have read the user's file (only the probes get temporary copies), and
the render's main command, after its preview command, must get the user's folder and file (with
the user filter file only). With a copy of the standard library before the filters (the driver's
--stdlib), the press of Premade Palette's Export Palette, whose status also gives its Output
Location back, must export into that folder. Outside Windows, these folders have a backslash in
their names, as Windows paths have: the status must give them back as they are.
User File Status Stuck's run for the status after an edit is stuck for 40 s, where G'MIC sees
that it was stopped only at the end: the plug-in must give up about 4 s after G'MIC-Qt's 16 s
preview timeout (its timeout line within STUCK_STATUS_BOUND of hostDemo's start, not after 40 s),
with the host's progress updated meanwhile, Level keep its value, and hostDemo exit cleanly, its
unload waiting for the run that goes on (STUCK_STATUS_JOINED: about 40 s). User File Press Stuck's
press is stuck for 15 s the same way, and cancelled after about 1 s (OFX_GMIC_TEST_CANCEL_POLLS,
since hostDemo never cancels): the plug-in must give up about 2 s after the Cancel (within
STUCK_PRESS_BOUND), Level keep its value, and the unload wait for the run (STUCK_PRESS_JOINED).
With the user filter file only (once: about 55 s).
"""
import os
import shutil
import tempfile
import render_plugins
import harness


# plug-in id: the RGB color of its output
EXPECTED = {
    'eu.gmic.UserFileRunVariables': (1.0, 10 / 255.0, 1.0),
    # without a press: the parameters' defaults, and 0 for the push button (green; #174)
    'eu.gmic.UserFileButton': (0.25, 0.0, 0.1),
    'eu.gmic.UserFileStatusVisibility': (0.2, 0.0, 0.0),
    # without an edit, no status run: the defaults (#173)
    'eu.gmic.UserFileStatusEdit': (0.2, 0.0, 0.3),
    'eu.gmic.UserFileStatusDown': (0.5, 0.0, 0.1),
    'eu.gmic.UserFileStatusVariable': (0.1, 0.0, 0.0),
    'eu.gmic.UserFileStatusExpression': (0.1, 0.0, 0.0),
    'eu.gmic.UserFileStatusMainOnly': (0.1, 0.0, 0.0),
    'eu.gmic.UserFilePressSize': (0.0, 0.0, 1.0),
}
VISIBILITY_MISMATCH = 'visibilities, for'  # (the plug-in's log) a status's visibility count
BUTTON_CASES = (
    # a value of each type, past a separator; the render gets 0 for the button (green)
    harness.ButtonCase('eu.gmic.UserFileButton', 'Press', [], (0.75, 0.0, 0.4),
                       {'Level': 0.75, 'Steps': 4, 'Mode': 2, 'Flag': True,
                        'Tint': [40 / 255.0, 50 / 255.0, 60 / 255.0], 'Spot': harness.SPOT, 'Label': 'after'},
                       {}, {}),
    # animated parameters, pressed at 5: Level gets a key there; Steps is 4 at 5 (between its keys
    # 3 and 5), the value that the status gives, so it is unchanged and gets no key. The render, at
    # 0, gets the keys' values there (Level 0.25, Steps 3)
    harness.ButtonCase('eu.gmic.UserFileButton', 'Press@5',
                       ['-s', 'Level@0=0.25', '-s', 'Level@10=0.5', '-s', 'Steps@0=3', '-s', 'Steps@10=5'],
                       (0.25, 0.0, 0.3), {'Level': 0.25, 'Steps': 3},
                       {'Level': [[0.0, 0.25], [5.0, 0.75], [10.0, 0.5]],
                        'Steps': [[0.0, 3], [10.0, 5]]},
                       {}),
    # "_0" hides the parameter in G'MIC-Qt: its value is set, and it stays shown on hosts other
    # than Natron (see STATUS_CASES for Natron's, #173); the status removes the removable point
    # Target (its checkbox goes off, the render gets nan,nan)
    harness.ButtonCase('eu.gmic.UserFileStatusVisibility', 'Hide', [], (0.6, 0.0, 1.0),
                       {'Hidden Level': 0.6, 'Target Enabled': False}, {}, {'Hidden Level': False}),
    # the press's image on a 1800x1080-pixel Source: scaled down so that it fits in 512 pixels
    # (512x307), also with Downsample 1/2 (1024x614, which the filter gets downsampled to 512x307);
    # a float status value is set as it is
    harness.ButtonCase('eu.gmic.UserFilePressSize', 'Size', [], (0.0, 0.0, 1.0),
                       {'Width': 512, 'Height': 307}, {}, {}, True, {'Exact': 0.3}),
    harness.ButtonCase('eu.gmic.UserFilePressSize', 'Size', ['-s', 'Resize Mode=2'], (0.0, 0.0, 1.0),
                       {'Width': 512, 'Height': 307}, {}, {}, True),
)
# the runs for the status get the user's folder() and fileout() (see check_status_folders)
STATUS_FOLDERS_PLUGIN = 'eu.gmic.UserFileStatusFolders'
# a built-in filter whose status gives its folder() back, and whose press exports into it (see
# check_premade_palette)
PREMADE_PALETTE_PLUGIN = 'eu.gmic.PremadePalette'
# the start of the names of the folders that a status gives back: none on Windows, where a
# backslash is a separator (MSYS2's Python included, whose os.sep is '/'); elsewhere one with a
# backslash, as in a Windows path: G'MIC must get it as it is (not "\f", a form feed, as an escape
# sequence), and the status must give it back as it is (not doubled, which each run would double
# again). On Windows the backslash comes from the work directory's path: a native Python's has
# backslashes, MSYS2 UCRT64's has '/', so only the native-Windows jobs check it there.
BACKSLASH_FOLDER = '' if os.name == 'nt' else 'win\\'
STATUS_EDIT = 'eu.gmic.UserFileStatusEdit'
# (check_stuck_status) its status run after an edit is stuck for 40 s; its render's red is Level
STATUS_STUCK = 'eu.gmic.UserFileStatusStuck'
# the plug-in's log line when it gives up on the run for the status after an edit
STATUS_TIMEOUT_NOTE = 'the run for the status after an edit took more than'
# seconds from hostDemo's start to that line: the 16 s timeout, the plug-in's 2 s grace, and the
# start, far below the run's 40 s. Only the plug-in's log lines (gmicLog: stderr, flushed) are
# timed when written.
STUCK_STATUS_BOUND = 30.0
# the least run time of hostDemo: its unload waits for the stuck run's 40 s
STUCK_STATUS_JOINED = 38.0
# (check_stuck_press) its press is stuck for 15 s; its render's red is Level
PRESS_STUCK = 'eu.gmic.UserFilePressStuck'
# the test aid that cancels the run of a press or after an edit at its Nth progress update (one
# every 50 ms: about 1 s)
CANCEL_POLLS_VAR = 'OFX_GMIC_TEST_CANCEL_POLLS'
CANCEL_POLLS = '20'
# the plug-in's log line when it leaves a stopped run in the background
BACKGROUND_NOTE = 'it goes on in the background'
# seconds from hostDemo's start to that line: the Cancel after about 1 s, the 2 s grace, and the
# start, far below the run's 15 s; and the least run time of hostDemo (its unload waits for them)
STUCK_PRESS_BOUND = 10.0
STUCK_PRESS_JOINED = 13.0
STATUS_DOWN = 'eu.gmic.UserFileStatusDown'
# User File Status Color: its render (Tint) and its colors' values, after a status whose colors
# G'MIC-Qt ignores (their defaults)
STATUS_COLOR = 'eu.gmic.UserFileStatusColor'
STATUS_COLOR_TINT = (10 / 255.0, 20 / 255.0, 30 / 255.0)
STATUS_COLOR_KEPT = {'Tint': list(STATUS_COLOR_TINT), 'Alpha': [10 / 255.0, 20 / 255.0, 30 / 255.0, 40 / 255.0]}
# (#254) the text that User File Status Text's status gives each of its texts, as the status has it
# (STATUS_TEXT_RAW), and as a text() decodes it (STATUS_TEXT)
STATUS_TEXT_RAW = r'a\nb\tc\\d\"e'
STATUS_TEXT = 'a\nb\tc\\d"e'
STATUS_CASES = (
    # the initial states: Amount and the note before it hidden, Echo disabled; other hosts show
    # and enable every parameter of such a filter
    harness.StatusCase(STATUS_EDIT, [], True, (0.2, 0.0, 0.3), {},
                       {'Amount': True, 'note': True, 'Echo': False, 'Tail': False}, {'Echo': False}, 0),
    harness.StatusCase(STATUS_EDIT, [], False, (0.2, 0.0, 0.3), {},
                       {'Amount': False, 'note': False, 'Echo': False}, {'Echo': True}, 0),
    # Mode On: the status shows Amount (and its note) and enables Echo, gives Echo Amount's value
    # and Tail 7
    harness.StatusCase(STATUS_EDIT, ['-s', 'Mode=1'], True, (0.2, 0.2, 0.7),
                       {'Echo': 0.2, 'Tail': 7},
                       {'Amount': False, 'note': False, 'Echo': False, 'Tail': False}, {'Echo': True}, 1),
    # the values without the visibilities on other hosts
    harness.StatusCase(STATUS_EDIT, ['-s', 'Mode=1'], False, (0.2, 0.2, 0.7),
                       {'Echo': 0.2, 'Tail': 7}, {'Amount': False, 'note': False}, {'Echo': True}, 1),
    # Mode Off again: a status without visibilities gives every parameter its initial state; the
    # values stay
    harness.StatusCase(STATUS_EDIT, ['-s', 'Mode=1', '-s', 'Mode=0'], True, (0.2, 0.2, 0.7),
                       {'Echo': 0.2, 'Tail': 7},
                       {'Amount': True, 'note': True, 'Echo': False}, {'Echo': False}, 2),
    # "+": Level gives its visibility to the note after it; "_1" disables Other
    harness.StatusCase(STATUS_DOWN, ['-s', 'Mode=1'], True, (0.5, 0.0, 0.1), {},
                       {'Level': True, 'note': True, 'Other': False}, {'Other': False}, 1),
    # then 2 values and visibilities for 3 parameters: ignored (both logged), the states stay
    harness.StatusCase(STATUS_DOWN, ['-s', 'Mode=1', '-s', 'Mode=0'], True, (0.5, 0.0, 0.1), {},
                       {'Level': True, 'note': True, 'Other': False}, {'Other': False}, 2,
                       (render_plugins.STATUS_MISMATCH, VISIBILITY_MISMATCH)),
    # visibility markers in the main command only: every parameter shown, as #170
    harness.StatusCase('eu.gmic.UserFileStatusMainOnly', ['-s', 'A=0.3'], True, (0.3, 0.0, 0.0), {},
                       {'A': False, 'B': False}, {'B': True}, 1),
    # a status list held in a variable (status=\{...}, u $status)
    harness.StatusCase('eu.gmic.UserFileStatusVariable', ['-s', 'A=0.3'], False, (0.3, 0.0, 0.7),
                       {'B': 7}, {}, {}, 1),
    # "u {expr}" is no status list: an edit runs nothing
    harness.StatusCase('eu.gmic.UserFileStatusExpression', ['-s', 'A=0.3'], True, (0.3, 0.0, 0.0),
                       {}, {}, {}, 0),
    # (#254) a text() decodes the escape sequences of the status's value (single-line or
    # multi-line); a file(), a folder() and a value() keep them
    harness.StatusCase('eu.gmic.UserFileStatusText', ['-s', 'Mode=1'], False, (0.0, 0.0, 1.0),
                       {'Label': STATUS_TEXT, 'Lines': STATUS_TEXT, 'Path': STATUS_TEXT_RAW,
                        'Folder': STATUS_TEXT_RAW, 'Constant': STATUS_TEXT_RAW}, {}, {}, 1),
    # a color with a channel that is not an integer keeps its value (G'MIC-Qt's
    # ColorParameter::setValue()); a fourth value of a color without alpha is ignored, and a color
    # with alpha that gets 3 values is clamped and opaque
    harness.StatusCase(STATUS_COLOR, ['-s', 'Mode=1'], False, STATUS_COLOR_TINT, STATUS_COLOR_KEPT, {}, {}, 1),
    harness.StatusCase(STATUS_COLOR, ['-s', 'Mode=2'], False, STATUS_COLOR_TINT, STATUS_COLOR_KEPT, {}, {}, 1),
    harness.StatusCase(STATUS_COLOR, ['-s', 'Mode=3'], False, STATUS_COLOR_TINT, STATUS_COLOR_KEPT, {}, {}, 1),
    harness.StatusCase(STATUS_COLOR, ['-s', 'Mode=4'], False, (1 / 255.0, 2 / 255.0, 3 / 255.0),
                       {'Tint': [1 / 255.0, 2 / 255.0, 3 / 255.0], 'Alpha': [1.0, 0.0, 3 / 255.0, 1.0]}, {}, {}, 1),
    # a press's status hides Hidden Level ("_0")
    harness.StatusCase('eu.gmic.UserFileStatusVisibility', ['-s', 'Hide'], True, (0.6, 0.0, 1.0),
                       {'Hidden Level': 0.6}, {'Hidden Level': True}, {}, 1),
)


def check_status_folders(host, plugins, work, ofxh_dir):
    """Checks that the runs of the preview command for the status get the user's folders and files.

    Only the size and length probes give the folder() and fileout() parameters a temporary folder
    (#291, #314); the status run after an edit and the preview command before a render's main
    command get the user's, as G'MIC-Qt's preview. STATUS_FOLDERS_PLUGIN's status gives its Folder
    and File back, and sets Value to 0.75 if File is a file in that run (an input the preview
    reads), else 0.25: after edits on hostDemo, Folder and File must keep the user's values (a
    folder and a file of the work directory, or empty) and Value must show that the run read the
    user's file; the render's main command, after the preview command, must get them (the
    output's red and green). With ofxh_dir, the same edits on clip_changes_host.py, in their own
    instance changed brackets, as Natron makes them, must give the same values after each edit.

    Args:
        host: the path of hostDemo.
        plugins: the directory with GMICn.ofx.bundle.
        work: the work directory, with the user file installed.
        ofxh_dir: the directory of the ofxh module, or None to skip the edits on it.

    Returns:
        A list of problems, empty if every case was right.
    """
    problems = []
    folder = tempfile.mkdtemp(prefix=BACKSLASH_FOLDER + 'folders.', dir=work)
    try:
        path = os.path.join(folder, 'openfx_test_file.txt')
        with open(path, 'w', encoding='utf-8'):
            pass
        # (each case: the values that the edits set, Value after them, and the render's output:
        # whether Folder is a folder and File a file, and Value; an empty Folder is the home
        # folder)
        cases = (({'Folder': folder, 'File': path}, 0.75, (1.0, 1.0, 0.75)),
                 ({'Folder': '', 'File': ''}, 0.25, (1.0, 0.0, 0.25)))
        for values, status_value, output in cases:
            args = []
            for param, value in values.items():
                if value:
                    args += ['-s', '%s=%s' % (param, value)]
            args += ['-s', 'Value=0.25']
            name = '%s, %s' % (STATUS_FOLDERS_PLUGIN, ' '.join(args))
            found, report, _ = harness.render_report(host, plugins, work, STATUS_FOLDERS_PLUGIN, args, output)
            problems += ['%s: %s' % (name, p) for p in found]
            params = (report or {}).get('params') or {}
            for param, expected in dict(values, Value=status_value).items():
                value = (params.get(param) or {}).get('value')
                if report is not None and not harness.same_value(value, expected):
                    problems.append('%s: %s is %r, expected %r' % (name, param, value, expected))
        if ofxh_dir:
            steps = [['set', 'Folder', folder], ['set', 'File', path], ['set', 'Value', 0.25]]
            for param, expected in (('Folder', [folder] * 3), ('File', ['', path, path]),
                                    ('Value', [0.25, 0.75, 0.75])):
                results, found = harness.ofxh_changes(plugins, work, ofxh_dir, STATUS_FOLDERS_PLUGIN, param, steps)
                problems += found
                problems += ['%s, ofxh, after %s: [%s, runs] %r, expected %r'
                             % (STATUS_FOLDERS_PLUGIN, step, param, got, [value, 1])
                             for step, value, got in zip(steps, expected, results)
                             if len(got) != 2 or not harness.same_value(got[0], value) or got[1] != 1]
    finally:
        shutil.rmtree(folder, ignore_errors=True)
    if not problems:
        print('the user\'s folders in the runs for the status: checked%s'
              % ('' if ofxh_dir else ' (not on ofxh: no --ofxh)'))
    return problems


def check_stuck_status(host, plugins, work):
    """Checks that a stuck run for the status after an edit holds the host only until its limit.

    Args:
        host: the path of hostDemo.
        plugins: the directory with GMICn.ofx.bundle.
        work: the work directory, with the user file installed.

    Returns:
        A list of problems, empty if, after the edit, the run timed out within STUCK_STATUS_BOUND
        of hostDemo's start, Level kept its value (the render's red too), and hostDemo exited
        cleanly after STUCK_STATUS_JOINED at least (the unload joined the run).
    """
    name = '%s, -s Mode=1' % STATUS_STUCK
    result = render_plugins.render(host, ['-s', 'Mode=1'], plugins, work, harness.TIMEOUT,
                                   (STATUS_STUCK, harness.CONTEXT, ['Source']), timed_lines=True)
    if result.problem:
        return ['%s: %s %s' % (name, result.problem, ' '.join(result.errors))]
    problems = ['%s: %s' % (name, p) for p in harness.check_output(result.report, (0.2, 0.0, 0.0))]
    times = [t for t, line in result.line_times if STATUS_TIMEOUT_NOTE in line]
    if not times:
        problems.append('%s: the run for the status did not time out' % name)
    elif times[0] > STUCK_STATUS_BOUND:
        problems.append('%s: the run for the status gave up %.1f s after the start, expected at most %g s'
                        % (name, times[0], STUCK_STATUS_BOUND))
    progresses = [p for p in result.report.get('progress') or [] if p.get('id') == harness.STATUS_PROGRESS_ID]
    if len(progresses) != 1 or not progresses[0].get('updates'):
        problems.append('%s: the runs for the status had progresses %r, expected one with updates'
                        % (name, progresses))
    level = ((result.report.get('params') or {}).get('Level') or {}).get('value')
    if not harness.same_value(level, 0.2):
        problems.append('%s: Level is %r, expected 0.2 (the timed-out status must change nothing)' % (name, level))
    if result.seconds < STUCK_STATUS_JOINED:
        problems.append('%s: hostDemo exited after %.1f s: its unload did not wait for the run (%g s at least)'
                        % (name, result.seconds, STUCK_STATUS_JOINED))
    if not problems:
        print('%s: the stuck run for the status gave up after %.1f s' % (STATUS_STUCK, times[0]))
    return problems


def check_stuck_press(host, plugins, work):
    """Checks that a stuck run of a press, cancelled, holds the host only until a little after the Cancel.

    Args:
        host: the path of hostDemo.
        plugins: the directory with GMICn.ofx.bundle.
        work: the work directory, with the user file installed.

    Returns:
        A list of problems, empty if, after the Cancel, the run went on in the background within
        STUCK_PRESS_BOUND of hostDemo's start, Level kept its value (the render's red too), and
        hostDemo exited cleanly after STUCK_PRESS_JOINED at least (the unload joined the run).
    """
    name = '%s, -s Press, %s=%s' % (PRESS_STUCK, CANCEL_POLLS_VAR, CANCEL_POLLS)
    result = render_plugins.render(host, ['-s', 'Press'], plugins, work, harness.TIMEOUT,
                                   (PRESS_STUCK, harness.CONTEXT, ['Source']),
                                   extra_env={CANCEL_POLLS_VAR: CANCEL_POLLS}, timed_lines=True)
    if result.problem:
        return ['%s: %s %s' % (name, result.problem, ' '.join(result.errors))]
    problems = ['%s: %s' % (name, p) for p in harness.check_output(result.report, (0.2, 0.0, 0.0))]
    times = [t for t, line in result.line_times if BACKGROUND_NOTE in line]
    if not times:
        problems.append('%s: the cancelled run did not go on in the background' % name)
    elif times[0] > STUCK_PRESS_BOUND:
        problems.append('%s: the cancelled run was left %.1f s after the start, expected at most %g s'
                        % (name, times[0], STUCK_PRESS_BOUND))
    level = ((result.report.get('params') or {}).get('Level') or {}).get('value')
    if not harness.same_value(level, 0.2):
        problems.append('%s: Level is %r, expected 0.2 (the cancelled status must change nothing)' % (name, level))
    if result.seconds < STUCK_PRESS_JOINED:
        problems.append('%s: hostDemo exited after %.1f s: its unload did not wait for the run (%g s at least)'
                        % (name, result.seconds, STUCK_PRESS_JOINED))
    if not problems:
        print('%s: the cancelled run was left after %.1f s' % (PRESS_STUCK, times[0]))
    return problems


def check_premade_palette(host, plugins, work):
    """Checks that PREMADE_PALETTE_PLUGIN exports into the user's Output Location.

    Its status gives its Output Location back: after the edit, which runs the status (see
    check_status_folders), the parameter must keep the user's folder, so that the press of Export
    Palette writes a .gpl palette there.

    Args:
        host: the path of hostDemo.
        plugins: the directory with GMICn.ofx.bundle.
        work: the work directory, with a copy of the standard library in the user file.

    Returns:
        A list of problems, empty if the palette was exported into the folder.
    """
    problems = []
    folder = tempfile.mkdtemp(prefix=BACKSLASH_FOLDER + 'palette.', dir=work)
    try:
        args = ['-s', 'Output Location=' + folder, '-s', 'Palette=0', '-s', 'Export Palette']
        result = render_plugins.render(host, args, plugins, work, harness.TIMEOUT,
                                       (PREMADE_PALETTE_PLUGIN, harness.CONTEXT, ['Source']))
        if result.problem:
            return ['%s: %s %s' % (PREMADE_PALETTE_PLUGIN, result.problem, ' '.join(result.errors))]
        found = sorted(os.listdir(folder))
        if len(found) != 1 or not found[0].endswith('.gpl'):
            problems.append('%s: the Output Location has %s, expected a .gpl palette'
                            % (PREMADE_PALETTE_PLUGIN, found))
        location = ((result.report.get('params') or {}).get('Output Location') or {}).get('value')
        if location != folder:
            problems.append('%s: Output Location is %r, expected %r'
                            % (PREMADE_PALETTE_PLUGIN, location, folder))
    finally:
        shutil.rmtree(folder, ignore_errors=True)
    if not problems:
        print('%s: exported into its Output Location' % PREMADE_PALETTE_PLUGIN)
    return problems


def run(ctx):
    """Runs the checks of this case file (those of the user's folders with the user filter file only).

    Args:
        ctx: the run's harness.Context.

    Returns:
        A list of problems, empty if every check passed.
    """
    problems = harness.check_buttons(ctx.host, ctx.plugins, ctx.work, BUTTON_CASES)
    status_problems = harness.check_status(ctx.host, ctx.plugins, ctx.work, STATUS_CASES)
    if not status_problems:
        print('status after edits (#173): %d cases checked' % len(STATUS_CASES))
    problems += status_problems
    if ctx.user_file:
        problems += check_status_folders(ctx.host, ctx.plugins, ctx.work, ctx.ofxh_dir)
        problems += check_stuck_status(ctx.host, ctx.plugins, ctx.work)
        problems += check_stuck_press(ctx.host, ctx.plugins, ctx.work)
    return problems


def run_with_stdlib(ctx):
    """Runs the checks of this case file with a copy of the standard library before the filters.

    Args:
        ctx: the run's harness.Context.

    Returns:
        A list of problems, empty if every check passed.
    """
    return check_premade_palette(ctx.host, ctx.plugins, ctx.work)
