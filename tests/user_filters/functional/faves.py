"""G'MIC-Qt's faves (#185), from its faves file in G'MIC's folder.

With the user file only (it is in G'MIC's folder), G'MIC-Qt's faves
(https://github.com/NatronGitHub/openfx-gmic/issues/185). A faves file (gmic_qt_faves.json, FAVES)
gives User File Faves, User File Faves Twin (the same commands, faves.gmic) and User File Own Command
(results.gmic, a fave of an older name) their faves, written with a byte-order mark: hostDemo's
description must list them in the Fave parameter, one per name and commands (the last one), sorted
by name, each on one line, as G'MIC-Qt's rich text (control characters, markup and a leading "!"
removed), and an option of its own (a fave named "-" gets a number, as G'MIC-Qt numbers a fave
whose name is taken), at the top of the panel, hidden for a filter without faves (User File
Override); picking one (-s Fave=<name>) must set the parameters (a point within Source, an empty
text; a color with a channel that is not an integer keeps its value) and the output, and the
choice goes back to "-".
A fave that doesn't have one value per argument, and one whose commands are those of two filters,
neither of its name, must be left out, with a log line.
"""
import collections
import json
import os
import harness


# G'MIC-Qt's faves (#185, check_faves): the faves of harness.FAVES_FILE. Warm and Twin Warm go to
# the filter of their original name, of the two with their commands; Renamed goes to User File Own
# Command, the only filter with its commands, whose name changed; Broken (not one value per
# argument) and Ambiguous (the commands of two filters, neither of its name) are ignored, with a log
# line; Lost (the commands of no filter) is ignored.
FAVES_PLUGIN = 'eu.gmic.UserFileFaves'
FAVES_TWIN = 'eu.gmic.UserFileFavesTwin'
FAVES_RENAMED = 'eu.gmic.UserFileOwnCommand'
FAVES_NONE = 'eu.gmic.UserFileOverride'  # a filter without faves
FAVE_PARAM = 'Fave'
FAVE_NONE = '-'  # its first option
# plug-in id: the RGB color of its output: without a fave picked, the defaults (#185)
EXPECTED = {
    'eu.gmic.UserFileFaves': (0.1, 0.0, 0.1),
    'eu.gmic.UserFileFavesTwin': (0.1, 0.0, 0.1),
}
FAVES = [
    # an earlier Warm, which the later one replaces (G'MIC-Qt keeps one fave per name and commands)
    harness.fave('Warm', 'User File Faves', 'fx_userfile_faves',
                 ['0.25', '1', '0', '0', '0,0,0', '50,50', 'replaced']),
    # (its text keeps its escape sequence: G'MIC-Qt's setValue(), not a status's unescaping, #254)
    harness.fave('Warm', 'User File Faves', 'fx_userfile_faves',
                 ['0.75', '7', '2', '1', '40,50,60', '25,75', r'after "quoted" \n'], [-1] * 7),
    # after Warm in the file, before it in the menu (sorted by name, ignoring case)
    harness.fave('cool', 'User File Faves', 'fx_userfile_faves',
                 ['0', '0', '0', '0', '0,0,0', '50,50', 'cool']),
    # an empty value empties a text (G'MIC-Qt's setValue)
    harness.fave('Twin Warm', 'User File Faves Twin', 'fx_userfile_faves',
                 ['0.5', '5', '1', '0', '1,2,3', '50,50', '']),
    # a color with a channel that is not an integer is ignored (G'MIC-Qt's ColorParameter::setValue())
    harness.fave('Bad Tint', 'User File Faves', 'fx_userfile_faves',
                 ['0.3', '2', '1', '0', '255,abc,0', '50,50', 'bad']),
    # (the Fave parameter's options: each on one line, as G'MIC-Qt's rich text shows it, and its own)
    # a fave named as the first option, "-", or as another fave, gets a number, as a fave renamed
    # in G'MIC-Qt (FavesModel::uniqueName): "- (3)", since a fave is named "- (2)"; control
    # characters become blanks, then a fave whose name needed no change keeps it
    harness.fave('-', 'User File Faves', 'fx_userfile_faves',
                 ['0.6', '4', '2', '0', '40,50,60', '50,50', 'dash']),
    harness.fave('- (2)', 'User File Faves', 'fx_userfile_faves',
                 ['0.9', '6', '1', '0', '40,50,60', '50,50', 'numbered']),
    harness.fave('Tab\tNew\nLine', 'User File Faves', 'fx_userfile_faves',
                 ['0.2', '3', '0', '0', '40,50,60', '50,50', 'control']),
    harness.fave('Tab New Line', 'User File Faves', 'fx_userfile_faves',
                 ['0.4', '5', '0', '0', '40,50,60', '50,50', 'plain']),
    harness.fave('Warm &amp;  <i>Cold</i>\u2028', 'User File Faves', 'fx_userfile_faves',
                 ['0.5', '1', '0', '0', '40,50,60', '50,50', 'rich']),
    # (a leading '!', G'MIC-Qt's warning mark, is not shown)
    harness.fave('!Bang', 'User File Faves', 'fx_userfile_faves',
                 ['0.5', '1', '0', '0', '40,50,60', '50,50', 'bang']),
    harness.fave('Broken', 'User File Faves', 'fx_userfile_faves', ['0.5', '5']),
    harness.fave('Ambiguous', 'User File Faves Old', 'fx_userfile_faves', ['0.5'] * 7),
    harness.fave('Renamed', 'User File Own Old Name', 'fx_userfile_own', ['0.5']),
    harness.fave('Lost', 'No Such Filter', 'fx_no_such_filter', ['1']),
]
# the cases of check_faves(): plug-in id, the expected options of the Fave parameter, the fave to
# pick (None: none), the output after it, and the expected parameter values
FaveCase = collections.namedtuple('FaveCase', 'pid options pick output values')
# (the options of FAVES_PLUGIN)
FAVES_OPTIONS = [FAVE_NONE, '- (2)', '- (3)', 'Bad Tint', 'Bang', 'cool', 'Tab New Line',
                 'Tab New Line (2)', 'Warm', 'Warm & Cold']
FAVE_CASES = (
    FaveCase(FAVES_PLUGIN, FAVES_OPTIONS, 'Warm', (0.75, 1.0, 0.7),
             {'Red': 0.75, 'Steps': 7, 'Pick': 2, 'Flag': True,
              'Tint': [40 / 255.0, 50 / 255.0, 60 / 255.0], 'Spot': harness.SPOT,
              'Label': r'after "quoted" \n',
              FAVE_PARAM: 0}),
    FaveCase(FAVES_PLUGIN, FAVES_OPTIONS, '- (3)', (0.6, 1.0, 0.4),
             {'Red': 0.6, 'Steps': 4, 'Pick': 2, 'Label': 'dash', FAVE_PARAM: 0}),
    FaveCase(FAVES_PLUGIN, FAVES_OPTIONS, '- (2)', (0.9, 0.5, 0.6),
             {'Red': 0.9, 'Steps': 6, 'Pick': 1, 'Label': 'numbered', FAVE_PARAM: 0}),
    FaveCase(FAVES_PLUGIN, FAVES_OPTIONS, 'Tab New Line (2)', (0.2, 0.0, 0.3),
             {'Red': 0.2, 'Steps': 3, 'Label': 'control', FAVE_PARAM: 0}),
    # (Tint keeps its default)
    FaveCase(FAVES_PLUGIN, FAVES_OPTIONS, 'Bad Tint', (0.3, 0.5, 0.2),
             {'Red': 0.3, 'Steps': 2, 'Tint': [10 / 255.0, 20 / 255.0, 30 / 255.0], 'Label': 'bad',
              FAVE_PARAM: 0}),
    FaveCase(FAVES_TWIN, [FAVE_NONE, 'Twin Warm'], 'Twin Warm', (0.5, 0.5, 0.5),
             {'Red': 0.5, 'Label': '', FAVE_PARAM: 0}),
    FaveCase(FAVES_RENAMED, [FAVE_NONE, 'Renamed'], 'Renamed', (0.5, 0.5, 0.5), {'Value': 0.5}),
    FaveCase(FAVES_NONE, [FAVE_NONE], None, (128 / 255.0,) * 3, {FAVE_PARAM: 0}),
)
FAVE_LOGS = ('the fave "Broken" of G\'MIC User File Faves has 2 values, for 7 parameters: ignored',
             'the fave "Ambiguous" has the commands of 2 filters, none named "User File Faves Old": '
             'ignored')


def check_faves(host, plugins, work):
    """Checks the Fave parameter (#185) with the faves file FAVES, for each of FAVE_CASES.

    Its options must be the faves of the filter, hidden if it has none, at the top of the panel
    (before the filter's own parameters), not animated, with no render on a change; picking a fave
    must set the parameters to its values (the point within Source), then the choice goes back to
    its first option; the faves that can't be the filter's are ignored, with FAVE_LOGS.

    Args:
        host: the path of hostDemo.
        plugins: the directory with GMICn.ofx.bundle.
        work: the work directory, with the user file installed.

    Returns:
        A list of problems, empty if the faves gave the expected parameters and outputs.
    """
    path = os.path.join(work, 'home', '.config', 'gmic', harness.FAVES_FILE)
    # (with a byte-order mark, which G'MIC-Qt's reader skips)
    with open(path, 'w', encoding='utf-8-sig') as f:
        json.dump(FAVES, f, indent=4)
    try:
        problems, logs = [], ''
        for case in FAVE_CASES:
            found, log = check_fave_case(host, plugins, work, case)
            problems += found
            logs += log
        problems += ['no log line with %r' % e for e in FAVE_LOGS if e not in logs]
    finally:
        os.remove(path)
    if not problems:
        print('faves (#185): %d cases checked' % len(FAVE_CASES))
    return problems


def check_fave_case(host, plugins, work, case):
    """Checks a case of FAVE_CASES (see check_faves()): the Fave parameter, then a pick.

    Args:
        host: the path of hostDemo.
        plugins: the directory with GMICn.ofx.bundle.
        work: the work directory, with the user file and the faves file installed.
        case: the FaveCase.

    Returns:
        (problems, log): a list of problems, empty if the case passed, and hostDemo's describe log.
    """
    problems = []
    problem, params, log = harness.describe(host, plugins, work, case.pid)
    if problem:
        return ['%s: %s' % (case.pid, problem)], log
    names = list(params)
    fave_param = params.get(FAVE_PARAM) or {}
    if fave_param.get('choiceOptions') != case.options:
        problems.append('%s: the options of %s are %r, expected %r'
                        % (case.pid, FAVE_PARAM, fave_param.get('choiceOptions'), case.options))
    if fave_param.get('secret') is not (len(case.options) == 1):
        problems.append('%s: %s has secret %r' % (case.pid, FAVE_PARAM, fave_param.get('secret')))
    if fave_param.get('animates') is not False or fave_param.get('evaluateOnChange') is not False:
        problems.append('%s: %s animates (%r) or renders on a change (%r)'
                        % (case.pid, FAVE_PARAM, fave_param.get('animates'),
                           fave_param.get('evaluateOnChange')))
    first = [n for n in names if not (params[n].get('secret') or n == FAVE_PARAM)][:1]
    if FAVE_PARAM in names and first and names.index(FAVE_PARAM) > names.index(first[0]):
        problems.append('%s: %s comes after %s' % (case.pid, FAVE_PARAM, first[0]))
    args = ['-s', '%s=%s' % (FAVE_PARAM, case.pick)] if case.pick else []
    found, report, _ = harness.render_report(host, plugins, work, case.pid, args, case.output)
    name = '%s, fave %s' % (case.pid, case.pick)
    problems += ['%s: %s' % (name, f) for f in found]
    if report is None:
        return problems, log
    values = report.get('params') or {}
    par = harness.source_par(report)
    for param, expected in case.values.items():
        if expected == harness.SPOT:
            expected = [0.25 * 160 * par, (1 - 0.75) * 120]
        value = (values.get(param) or {}).get('value')
        if not harness.same_value(value, expected):
            problems.append('%s: %s is %r, expected %r' % (name, param, value, expected))
    return problems, log


def run(ctx):
    """Runs the checks of this case file (with the user filter file only).

    Args:
        ctx: the run's harness.Context.

    Returns:
        A list of problems, empty if every check passed.
    """
    return check_faves(ctx.host, ctx.plugins, ctx.work) if ctx.user_file else []
