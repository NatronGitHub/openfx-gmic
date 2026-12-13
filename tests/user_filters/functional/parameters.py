"""The parameters of a filter: labels, the Randomize button, color defaults, and many parameters.

The labels, the parameter count and the Randomize button came with
https://github.com/NatronGitHub/openfx-gmic/pull/344, $_randomized with #345.
User File Labels has HTML entities in a parameter's name and in its choice options: hostDemo's
description must show their plain text as the labels and options, as G'MIC-Qt, and keep the name
as written, which saved projects use. User File Many Parameters has 300 parameters, more than the
plug-in had room for before: hostDemo's description must have them all, and the render gets the
last ones (EXPECTED, which the driver renders).
User File Randomize has "~" parameters of each type: it must have a Randomize push button, which
User File Button (status.gmic), without any, must not have. A press of it (hostDemo's
-s RandomizeParameters) must give each of them a value in its range, as G'MIC-Qt's randomize button
(a color's alpha in 164..255, a point within Source, a text of 5 to 30 letters, digits and spaces),
keep Kept, which has no "~", and, pressed at frame 5, give an animated parameter a key there.
User File Color Clamp's color default has channels below 0 and above 255: each must be clamped
to 0..255, as G'MIC-Qt does (EXPECTED), and so must a value typed outside 0..1 in the host
(COLOR_TYPED); a value whose channels are fractional in 0..255 must reach G'MIC unrounded, unlike
G'MIC-Qt's integer channels, for float hosts (COLOR_FRACTIONAL). User File Color Fields' default
has five channels: as G'MIC-Qt, the filter must get RGB, without alpha. User File Color
Malformed's default has a channel that is not an integer: a hidden black, which keeps the later
arguments in their positions (EXPECTED).
User File Randomized's status gives Randomized G'MIC-Qt's $_randomized: it must be 1 after a press
of Randomize, and 0 after an edit, also after a press then an edit, and in renders.
"""
import harness


LABELS_PLUGIN = 'eu.gmic.UserFileLabels'
RANDOMIZED_PLUGIN = 'eu.gmic.UserFileRandomized'
RANDOMIZE_PARAM = 'RandomizeParameters'  # the Randomize push button
# plug-in id: the RGB color of its output
EXPECTED = {
    LABELS_PLUGIN: (0.5, 0.5, 0.0),
    # Kept, also after a press of Randomize
    'eu.gmic.UserFileRandomize': (0.0, 0.5, 0.0),
    # without an edit, no status run: Randomized's default, and the render's _randomized (0)
    RANDOMIZED_PLUGIN: (0.0, 0.5, 0.0),
    # its color default (-20,128,270,300), each channel clamped to 0..255 as in G'MIC-Qt
    'eu.gmic.UserFileColorClamp': (0.0, 128 / 255.0, 1.0),
    # Tint without alpha: four arguments
    'eu.gmic.UserFileColorFields': (10 / 255.0, 20 / 255.0, 40 / 255.0),
    # Bad passes black: four arguments
    'eu.gmic.UserFileColorMalformed': (40 / 255.0, 0.0, 0.5),
    # its last three parameters (of 300)
    'eu.gmic.UserFileManyParameters': (64 / 255.0, 128 / 255.0, 192 / 255.0),
}
# User File Color Clamp with a Tint typed outside 0..1: its channels clamped to 0..255, as G'MIC-Qt's
# colors (unclamped, the render would be -255 + 382.5 - 255, 127.5 and 510): the host's arguments,
# then the RGB color of the output
COLOR_TYPED = (['-s', 'Tint=-1,0.5,2,1.5'], (0.0, 0.5, 1.0))
# User File Color Clamp with a Tint inside 0..1 whose channels are fractional in 0..255 (51, 76.5,
# 102, alpha 255): passed unrounded, the green is 0.3 (G'MIC-Qt's rounded 77 would give 0.30196,
# beyond the harness's TOLERANCE)
COLOR_FRACTIONAL = (['-s', 'Tint=0.2,0.3,0.4,1'], (0.2, 0.3, 0.4))
RANDOMIZED_CASES = (
    # G'MIC-Qt's _randomized: 1 for the run after a press of Randomize, 0 for the run after an
    # edit, also one that follows a press, and for the render (red)
    harness.StatusCase(RANDOMIZED_PLUGIN, ['-s', RANDOMIZE_PARAM], False, (0.0, 0.1, 0.0),
                       {'Randomized': 1}, {}, {}, 1),
    harness.StatusCase(RANDOMIZED_PLUGIN, ['-s', 'Level=0.5'], False, (0.0, 0.0, 0.0),
                       {'Randomized': 0}, {}, {}, 1),
    harness.StatusCase(RANDOMIZED_PLUGIN, ['-s', RANDOMIZE_PARAM, '-s', 'Level=0.5'], False, (0.0, 0.0, 0.0),
                       {'Randomized': 0}, {}, {}, 2),
)
# parameter name: its expected label, and its expected choice options (None: not a choice)
LABELS = {
    'Density &#40;&#37;&#41;': ('Density (%)', None),
    'Mode': ('Mode', ['Off', 'On (Extrapolate)', 'All 90\u00b0 Rotations']),
}


def check_labels(host, plugins, work):
    """Checks the labels and choice options of LABELS_PLUGIN (see LABELS).

    Args:
        host: the path of hostDemo.
        plugins: the directory with GMICn.ofx.bundle.
        work: the work directory, with the user file installed.

    Returns:
        A list of problems, empty if every parameter has its name, label and options.
    """
    problem, params, _ = harness.describe(host, plugins, work, LABELS_PLUGIN)
    if problem:
        return ['%s: %s' % (LABELS_PLUGIN, problem)]
    problems = []
    for name, (label, options) in LABELS.items():
        param = params.get(name)
        if param is None:
            problems.append('%s: no parameter named %r' % (LABELS_PLUGIN, name))
            continue
        if param.get('label') != label:
            problems.append('%s: %r has the label %r, expected %r'
                            % (LABELS_PLUGIN, name, param.get('label'), label))
        if options is not None and param.get('choiceOptions') != options:
            problems.append('%s: %r has the options %r, expected %r'
                            % (LABELS_PLUGIN, name, param.get('choiceOptions'), options))
    if not problems:
        print('labels: %d parameters checked' % len(LABELS))
    return problems


RANDOMIZE_PLUGIN = 'eu.gmic.UserFileRandomize'
RANDOMIZE_PRESSES = 3
RANDOMIZE_CHARSET = set('ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789 ')


def randomized_problems(params, par):
    """Checks the values of RANDOMIZE_PLUGIN's parameters after a press of Randomize.

    Args:
        params: the report's parameters (name: {'value': ...}).
        par: Source's pixel aspect ratio.

    Returns:
        A list of problems, empty if each value is one that G'MIC-Qt's randomize can give.
    """
    def value(name):
        return (params.get(name) or {}).get('value')

    def channels(name, count):
        v = value(name)
        return v if isinstance(v, list) and len(v) == count else None

    problems = []
    if value('Kept') != 0.5:
        problems.append('Kept is %r, expected 0.5' % value('Kept'))
    level = value('Level')
    if not (isinstance(level, (int, float)) and 0 <= level <= 1):
        problems.append('Level %r is not in 0..1' % level)
    if value('Steps') not in range(0, 11):
        problems.append('Steps %r is not an integer in 0..10' % value('Steps'))
    if value('Mode') not in range(0, 3):
        problems.append('Mode %r is not an option' % value('Mode'))
    if not isinstance(value('Flag'), bool):
        problems.append('Flag %r is not a boolean' % value('Flag'))
    for name, count in (('Tint', 3), ('Glass', 4)):
        v = channels(name, count)
        if v is None or not all(0 <= c <= 1 and abs(c * 255 - round(c * 255)) < 1e-3 for c in v):
            problems.append('%s %r is not %d channels of 0..255' % (name, value(name), count))
        elif count == 4 and v[3] < 164 / 255.0 - harness.TOLERANCE:
            problems.append('Glass %r has an alpha under 164' % v)
    spot = channels('Spot', 2)
    if spot is None or not (0 <= spot[0] <= 160 * par + harness.TOLERANCE and 0 <= spot[1] <= 120 + harness.TOLERANCE):
        problems.append('Spot %r is not within Source' % value('Spot'))
    label = value('Label')
    if not isinstance(label, str) or not 5 <= len(label) <= 30 or not set(label) <= RANDOMIZE_CHARSET:
        problems.append('Label %r is not 5 to 30 letters, digits and spaces' % label)
    return problems


def check_randomize(host, plugins, work):
    """Checks RANDOMIZE_PLUGIN's Randomize button (see the module docstring).

    Args:
        host: the path of hostDemo.
        plugins: the directory with GMICn.ofx.bundle.
        work: the work directory, with the user file installed.

    Returns:
        A list of problems, empty if the button is where it must be and its presses gave values
        that G'MIC-Qt's randomize can give.
    """
    problems = []
    for pid, expected in ((RANDOMIZE_PLUGIN, True), ('eu.gmic.UserFileButton', False)):
        problem, params, _ = harness.describe(host, plugins, work, pid)
        if problem:
            problems.append('%s: %s' % (pid, problem))
            continue
        button = params.get(RANDOMIZE_PARAM)
        is_button = bool(button) and button.get('type') == harness.PUSH_BUTTON
        if expected and not (is_button and button.get('label') == 'Randomize'):
            problems.append('%s: no Randomize push button (%r)' % (pid, button))
        elif not expected and button:
            problems.append('%s: a Randomize button, but no "~" parameter' % pid)
    levels = set()
    for k in range(RANDOMIZE_PRESSES):
        found, report, _ = harness.render_report(host, plugins, work, RANDOMIZE_PLUGIN, ['-s', RANDOMIZE_PARAM],
                                                 EXPECTED[RANDOMIZE_PLUGIN])
        name = '%s, press %d' % (RANDOMIZE_PLUGIN, k + 1)
        problems += ['%s: %s' % (name, p) for p in found]
        if report is None:
            continue
        params = report.get('params') or {}
        problems += ['%s: %s' % (name, p) for p in randomized_problems(params, harness.source_par(report))]
        levels.add((params.get('Level') or {}).get('value'))
    if levels == {0.25}:
        problems.append('%s: %d presses kept Level at its default' % (RANDOMIZE_PLUGIN, RANDOMIZE_PRESSES))
    # pressed at 5, an animated parameter gets a key there, as a user's edit at 5 does
    found, report, _ = harness.render_report(host, plugins, work, RANDOMIZE_PLUGIN,
                                             ['-s', 'Level@0=0.25', '-s', 'Level@10=0.5',
                                              '-s', RANDOMIZE_PARAM + '@5'],
                                             EXPECTED[RANDOMIZE_PLUGIN])
    name = '%s, pressed at 5' % RANDOMIZE_PLUGIN
    problems += ['%s: %s' % (name, p) for p in found]
    if report is not None:
        keys = ((report.get('params') or {}).get('Level') or {}).get('keys') or []
        if [k[0] for k in keys] != [0.0, 5.0, 10.0]:
            problems.append('%s: the keys of Level are %r, expected keys at 0, 5 and 10' % (name, keys))
    if not problems:
        print('randomize: %d presses checked' % (RANDOMIZE_PRESSES + 1))
    return problems


MANY_PARAMS_PLUGIN = 'eu.gmic.UserFileManyParameters'
MANY_PARAMS = 300


def check_many_params(host, plugins, work):
    """Checks that MANY_PARAMS_PLUGIN has its MANY_PARAMS parameters, P1 to P300.

    Args:
        host: the path of hostDemo.
        plugins: the directory with GMICn.ofx.bundle.
        work: the work directory, with the user file installed.

    Returns:
        A list of problems, empty if the description has every parameter.
    """
    problem, params, _ = harness.describe(host, plugins, work, MANY_PARAMS_PLUGIN)
    if problem:
        return ['%s: %s' % (MANY_PARAMS_PLUGIN, problem)]
    missing = ['P%d' % k for k in range(1, MANY_PARAMS + 1) if 'P%d' % k not in params]
    if missing:
        return ['%s: no parameters %s' % (MANY_PARAMS_PLUGIN, ', '.join(missing))]
    print('many parameters: %d described' % MANY_PARAMS)
    return []


def check_color_typed(host, plugins, work):
    """Checks that a color typed in the host reaches G'MIC clamped, not rounded.

    A color typed outside 0..1 must reach G'MIC clamped to 0..255 (COLOR_TYPED), and one whose
    channels are fractional in 0..255 unrounded (COLOR_FRACTIONAL).

    Args:
        host: the path of hostDemo.
        plugins: the directory with GMICn.ofx.bundle.
        work: the work directory, with the user file installed.

    Returns:
        A list of problems, empty if the renders got the clamped and the unrounded colors.
    """
    pid = 'eu.gmic.UserFileColorClamp'
    problems = []
    for (args, color), what in ((COLOR_TYPED, 'a color typed outside 0..1: clamped'),
                                (COLOR_FRACTIONAL, 'a fractional color: unrounded')):
        found, _, _ = harness.render_report(host, plugins, work, pid, args, color)
        if not found:
            print(what)
        problems += ['%s, typed %s: %s' % (pid, args[1], p) for p in found]
    return problems


def run(ctx):
    """Runs the checks of this case file.

    Args:
        ctx: the run's harness.Context.

    Returns:
        A list of problems, empty if every check passed.
    """
    problems = check_labels(ctx.host, ctx.plugins, ctx.work)
    problems += check_randomize(ctx.host, ctx.plugins, ctx.work)
    problems += check_many_params(ctx.host, ctx.plugins, ctx.work)
    problems += check_color_typed(ctx.host, ctx.plugins, ctx.work)
    status_problems = harness.check_status(ctx.host, ctx.plugins, ctx.work, RANDOMIZED_CASES)
    if not status_problems:
        print("G'MIC-Qt's _randomized in the runs for the status: %d cases checked" % len(RANDOMIZED_CASES))
    return problems + status_problems
