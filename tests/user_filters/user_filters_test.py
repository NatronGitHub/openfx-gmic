#!/usr/bin/env python3
"""Renders the filters of the user-filter test's case files, and runs their checks (#168).

The case files are in functional/ (the contracts: what a user filter file gives the plug-in, and
the plug-in G'MIC, as G'MIC-Qt) and regression/ (each reproduces one past bug, and names its
issue). A case file is a <name>.py, whose docstring says what it checks, with its filters in
<name>.gmic next to it, if it has any. The filter file is the .gmic files of functional/ then
regression/, joined in the order of their names; each starts with its folder line (#@gui _<folder>),
so that its filters land in the same folder whatever comes before it.

The file is installed as ~/.config/gmic/gmic_ofx.gmic in a temporary HOME (on Windows, the test
sets APPDATA so that G'MIC's folder, %APPDATA%/gmic, is that one), or with --update-file as G'MIC's
filter update file (update<major><minor><patch>.gmic for gmic_sources.txt's GMICVER, see
update_file_name(), read with OFX_GMIC_UPDATE_FILE=1, #180), which replaces the built-in filters,
or with --user-source as the user source ~/.gmic (Windows: %USERPROFILE%/user.gmic), whose filters
and commands come after the built-in ones (#206). The driver renders each filter of the case files'
EXPECTED (each output must be the uniform color given there), then runs each case file's run(ctx),
which returns its problems.

With --stdlib, the same filters are then rendered with a copy of the whole built-in standard
library before them in the file, as in a user's copied gmic_stdlib.gmic: the outputs must be the
same, the case files' run_with_stdlib(ctx) checks run, and the render times with both files are
printed (G'MIC parses the file on every render).

usage: user_filters_test.py --host <hostDemo, or the CMake build directory> [--config <config>]
                            --plugins <dir with GMICn.ofx.bundle>
                            [--stdlib <gmic_stdlib_community.h>] [--runs N] [--work <dir>]
                            [--update-file | --user-source] [--ofxh <dir>]
"""
import argparse
import glob
import importlib.util
import os
import re
import shutil
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.dont_write_bytecode = True  # no __pycache__ in the checkout
sys.path.insert(0, HERE)  # harness, for the case files too
import harness  # pylint: disable=wrong-import-position
import render_plugins  # pylint: disable=wrong-import-position  (tests/functional, see harness)

TOP = os.path.join(HERE, '..', '..')  # the top-level directory of the repository
CASE_DIRS = ('functional', 'regression')
# (install_user_file) the user source, read after the built-in filters: ~/.gmic (Windows:
# %USERPROFILE%/user.gmic)
USER_SOURCE = 'user.gmic' if os.name == 'nt' else '.gmic'


def load_cases():
    """Loads the case files.

    Returns:
        (cases, user_file): cases, the (name, module) of each case file, <dir>/<name> in CASE_DIRS
        and in the order of the names; user_file, the text of their .gmic files, in that order.
    """
    cases, user_file = [], ''
    for case_dir in CASE_DIRS:
        for path in sorted(glob.glob(os.path.join(HERE, case_dir, '*.py'))):
            name = case_dir + '/' + os.path.splitext(os.path.basename(path))[0]
            spec = importlib.util.spec_from_file_location(name.replace('/', '.'), path)
            module = importlib.util.module_from_spec(spec)
            spec.loader.exec_module(module)
            cases.append((name, module))
        for path in sorted(glob.glob(os.path.join(HERE, case_dir, '*.gmic'))):
            with open(path, encoding='latin-1') as f:
                user_file += f.read()
    return cases, user_file


def expected_outputs(cases):
    """The EXPECTED of every case file, merged.

    Args:
        cases: the (name, module) of each case file (load_cases).

    Returns:
        {plug-in id: the RGB(A) value of its output}.

    Raises:
        ValueError: two case files have the same plug-in in their EXPECTED.
    """
    expected = {}
    for name, module in cases:
        for pid, color in getattr(module, 'EXPECTED', {}).items():
            if pid in expected:
                raise ValueError('%s: %s is in the EXPECTED of another case file' % (name, pid))
            expected[pid] = color
    return expected


def update_file_name():
    """Returns the name of G'MIC's update file for gmic_sources.txt's GMICVER.

    Returns:
        update<major><minor><patch>.gmic, e.g. update411.gmic for G'MIC 4.1.1.

    Raises:
        ValueError: gmic_sources.txt has no GMICVER = <major>.<minor>.<patch> line.
    """
    with open(os.path.join(TOP, 'gmic_sources.txt'), encoding='utf-8') as f:
        match = re.search(r'^GMICVER *= *(\d+)\.(\d+)\.(\d+) *$', f.read(), re.MULTILINE)
    if not match:
        raise ValueError('gmic_sources.txt has no GMICVER = <major>.<minor>.<patch> line')
    return 'update%s.gmic' % ''.join(match.groups())


def install_user_file(work, text, name):
    """Makes G'MIC's folder (harness.gmic_folder()) hold only a filter file with the given name and text.

    Args:
        work: the work directory (render_plugins.render() sets HOME and USERPROFILE to work/home).
        text: the contents of the filter file.
        name: its name: gmic_ofx.gmic, G'MIC's update file (update_file_name()), or USER_SOURCE
            for the user source, in work/home, which the plug-in reads after the built-in filters
            (then G'MIC's folder is left empty).
    """
    rc_dir = harness.gmic_folder(work)
    shutil.rmtree(rc_dir, ignore_errors=True)
    os.makedirs(rc_dir)
    path = os.path.join(work, 'home', USER_SOURCE) if name == USER_SOURCE else os.path.join(rc_dir, name)
    with open(path, 'w', encoding='latin-1', newline='') as f:
        f.write(text)


def render_all(host, plugins, work, runs, expected):
    """Renders every plug-in of expected runs times, and checks their outputs.

    Args:
        host: the path of hostDemo.
        plugins: the directory with GMICn.ofx.bundle.
        work: the work directory, with the user file installed.
        runs: the number of renders of each plug-in.
        expected: {plug-in id: the RGB(A) value of its output}.

    Returns:
        (problems, logs, seconds): a list of problems, the log of the first render of each
        plug-in, and the shortest render time of each plug-in (in seconds).
    """
    problems, logs, seconds = [], [], {}
    for pid in sorted(expected):
        for run in range(runs):
            result = render_plugins.render(host, [], plugins, work, harness.TIMEOUT, (pid, harness.CONTEXT, ['Source']))
            if run == 0:
                logs.append(result.log)
            if result.problem:
                problems.append('%s: %s %s' % (pid, result.problem, ' '.join(result.errors)))
                break
            seconds[pid] = min(result.seconds, seconds.get(pid, result.seconds))
            problems += ['%s: %s' % (pid, p) for p in harness.check_output(result.report, expected[pid])]
    return problems, logs, seconds


def run_cases(cases, ctx, what, entry):
    """Runs a function of each case file, and prints its problems.

    Args:
        cases: the (name, module) of each case file.
        ctx: the run's harness.Context.
        what: the run, for the FAIL lines.
        entry: the name of the function (run or run_with_stdlib); a case file may have none.

    Returns:
        The names of the case files that failed.
    """
    failed = []
    for name, module in cases:
        check = getattr(module, entry, None)
        if check is None:
            continue
        problems = check(ctx)
        for p in problems:
            print('FAIL (%s) %s: %s' % (what, name, p))
        if problems:
            failed.append(name)
    return failed


def run_test(host, plugins, stdlib, runs, work, name, ofxh_dir):
    """Runs both renders of the test (see the module docstring).

    Args:
        host: the path of hostDemo.
        plugins: the directory with GMICn.ofx.bundle.
        stdlib: gmic_stdlib_community.h, or None to skip the copy of the standard library.
        runs: the number of renders of each plug-in with each file.
        work: the work directory.
        name: the name of the filter file (see install_user_file()).
        ofxh_dir: the directory of the ofxh module, for the checks that need a host that tells the
            plug-in about clip changes, or two instances in one process; None to skip them.

    Returns:
        (passed, rendered): True if the test passed, and the number of plug-ins of the case files'
        EXPECTED.
    """
    cases, user_file = load_cases()
    expected = expected_outputs(cases)
    render_plugins.write_input(os.path.join(work, 'input.pfm'))
    render_plugins.write_input(os.path.join(work, harness.PLACE_LAYER_FILE), *harness.PLACE_LAYER_SIZE)
    render_plugins.write_input(os.path.join(work, harness.PRESS_LAYER_FILE), *harness.PRESS_LAYER_SIZE)

    install_user_file(work, user_file, name)
    problems, logs, small = render_all(host, plugins, work, runs, expected)
    for p in problems:
        print('FAIL (user file): ' + p)
    ctx = harness.Context(host, plugins, work, ofxh_dir, name == harness.USER_FILE, logs)
    failed = run_cases(cases, ctx, 'user file', 'run')
    passed = not problems and not failed
    counts = ', '.join('%d %s' % (sum(1 for n, _ in cases if n.startswith(d + '/')), d) for d in CASE_DIRS)
    print('%d case files (%s): %d passed' % (len(cases), counts, len(cases) - len(failed)))
    if not stdlib:
        return passed, len(expected)

    install_user_file(work, render_plugins.stdlib_text(stdlib) + '\n' + user_file, name)
    problems, logs, full = render_all(host, plugins, work, runs, expected)
    for p in problems:
        print('FAIL (user file with a copy of the standard library): ' + p)
    ctx = ctx._replace(render_logs=logs)
    failed = run_cases(cases, ctx, 'user file with a copy of the standard library', 'run_with_stdlib')
    passed = passed and not problems and not failed
    for pid in sorted(set(small) & set(full)):
        print('%s, shortest of %d renders: %.3f s with the user file, %.3f s with a copy of the '
              'standard library in it (%+.3f s)'
              % (pid, runs, small[pid], full[pid], full[pid] - small[pid]))
    return passed, len(expected)


def main():
    """Runs the test.

    Returns:
        The exit status: 0 if the test passed.
    """
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--host', required=True)
    parser.add_argument('--config', default='Release')
    parser.add_argument('--plugins', required=True)
    parser.add_argument('--stdlib')
    parser.add_argument('--runs', type=int, default=3)
    parser.add_argument('--work')
    parser.add_argument('--update-file', action='store_true',
                        help="install the file as G'MIC's update file, not as gmic_ofx.gmic")
    parser.add_argument('--user-source', action='store_true',
                        help='install the file as the user source ~/.gmic, read after the '
                             'built-in filters, not as gmic_ofx.gmic')
    parser.add_argument('--ofxh',
                        help='the directory of the ofxh module (openfx built with '
                             '-DOFX_PYTHON_BINDINGS=ON), for the status after clip changes (#304) '
                             'and the _persistent of two nodes')
    args = parser.parse_args()
    if args.update_file and args.user_source:
        parser.error('--update-file and --user-source are exclusive')
    # the renders inherit this environment (render_plugins.render() leaves out GMIC_PATH and
    # XDG_CONFIG_HOME, so that G'MIC's folder, where the plug-in looks for the update file, is the
    # HOME's .config/gmic): the update file only with --update-file, and hostDemo's own
    # multi-resolution support and temporal clip access but where a check sets MULTIRES_OFF
    # (result_size.py) or TEMPORAL_ACCESS_OFF (sequences.py)
    for var in ('OFX_GMIC_UPDATE_FILE', harness.STATUS_VISIBILITY_VAR, 'OFX_GMIC_MULTIRES',
                'OFX_GMIC_TEMPORAL_ACCESS'):
        os.environ.pop(var, None)
    name = harness.USER_FILE
    if args.update_file:
        name = update_file_name()
        os.environ['OFX_GMIC_UPDATE_FILE'] = '1'
    elif args.user_source:
        name = USER_SOURCE
    host = render_plugins.host_demo_path(args.host, args.config)
    if host is None:
        parser.error('no hostDemo-path.txt or hostDemo-path-%s.txt in %s'
                     % (args.config, args.host))
    if args.work:
        work = os.path.abspath(args.work)
        os.makedirs(work, exist_ok=True)
    else:
        work = tempfile.mkdtemp(prefix='user_filters.')
    if os.name == 'nt':
        # G'MIC's folder on Windows is %APPDATA%/gmic (render_plugins.render_env() leaves APPDATA
        # as it is): the test's, harness.gmic_folder(), not the user's
        os.environ['APPDATA'] = os.path.dirname(harness.gmic_folder(work))
    try:
        passed, rendered = run_test(host, os.path.abspath(args.plugins), args.stdlib, args.runs, work, name,
                                    args.ofxh and os.path.abspath(args.ofxh))
    finally:
        if not args.work:
            shutil.rmtree(work, ignore_errors=True)
    if not passed:
        print('FAIL: see above' + (' (renders in %s)' % work if args.work else ''))
        return 1
    print('%s filters: %d rendered with the expected output' % (name, rendered))
    return 0


if __name__ == '__main__':
    sys.exit(main())
