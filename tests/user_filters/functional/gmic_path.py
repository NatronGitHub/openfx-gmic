"""G'MIC's folder moved by GMIC_PATH (#206).

GMIC_PATH moves G'MIC's folder (https://github.com/NatronGitHub/openfx-gmic/issues/206): the filters
of $GMIC_PATH/gmic_ofx.gmic and of the user source $GMIC_PATH/.gmic must render, with a command that
~/.gmic, read after it, replaces, and the user file in ~/.config/gmic must not be read (with the
user filter file only, which is in G'MIC's folder). Its filters are in GMIC_PATH_FILTERS and
GMIC_PATH_SOURCE, written there by the check.
"""
import os
import shutil
import render_plugins
import harness


# (check_gmic_path) the files in $GMIC_PATH (#206): a filter file and a user source, whose
# command the user source in the home folder (read after it) replaces, so that User Gmic Path
# Source is green, not red; the home folder's .config/gmic, which holds the user file, is not read
GMIC_PATH_FILTERS = '''#@gui User Gmic Path File : fx_gmic_path_file, fx_gmic_path_file
fx_gmic_path_file :
  fill_color 0,0,255
'''
GMIC_PATH_SOURCE = '''#@gui User Gmic Path Source : fx_gmic_path_source, fx_gmic_path_source
fx_gmic_path_source :
  _fx_gmic_path_color
_fx_gmic_path_color :
  fill_color 255,0,0
'''
HOME_SOURCE = '''_fx_gmic_path_color :
  fill_color 0,255,0
'''
GMIC_PATH_EXPECTED = {
    'eu.gmic.UserGmicPathFile': (0.0, 0.0, 1.0),
    'eu.gmic.UserGmicPathSource': (0.0, 1.0, 0.0),
}
# a filter of the user file (results.gmic), which must not render with GMIC_PATH set
USER_FILE_PLUGIN = 'eu.gmic.UserFileBuiltinCommand'


def check_gmic_path(host, plugins, work):
    """Renders the filters of GMIC_PATH_EXPECTED with GMIC_PATH set (#206), and a user file filter.

    G'MIC's folder is then $GMIC_PATH: its gmic_ofx.gmic gives the filters, and its user source
    ($GMIC_PATH/.gmic) is read before the home folder's; the home folder's .config/gmic, which
    holds the user file, is not read: its filters are no plug-ins.

    Args:
        host: the path of hostDemo.
        plugins: the directory with GMICn.ofx.bundle.
        work: the work directory, with the user file installed.

    Returns:
        A list of problems, empty if the renders gave the expected outputs.
    """
    gmic_path = os.path.join(work, 'gmic-path')
    shutil.rmtree(gmic_path, ignore_errors=True)
    os.makedirs(gmic_path)
    source = 'user.gmic' if os.name == 'nt' else '.gmic'
    home_source = os.path.join(work, 'home', source)
    for path, text in ((os.path.join(gmic_path, harness.USER_FILE), GMIC_PATH_FILTERS),
                       (os.path.join(gmic_path, source), GMIC_PATH_SOURCE), (home_source, HOME_SOURCE)):
        with open(path, 'w', encoding='utf-8', newline='') as f:
            f.write(text)
    env = {'GMIC_PATH': gmic_path}
    problems = []
    try:
        for pid, expected in sorted(GMIC_PATH_EXPECTED.items()):
            found, _, _ = harness.render_report(host, plugins, work, pid, [], expected, extra_env=env)
            problems += ['%s with GMIC_PATH: %s' % (pid, p) for p in found]
        pid = USER_FILE_PLUGIN
        result = render_plugins.render(host, [], plugins, work, harness.TIMEOUT, (pid, harness.CONTEXT, ['Source']),
                                       extra_env=env)
        if not result.problem:
            problems.append('%s with GMIC_PATH: rendered, but the user file in the home folder '
                            'should not be read' % pid)
    finally:
        os.remove(home_source)
    if not problems:
        print('GMIC_PATH (#206): G\'MIC\'s folder and its user source, %d filters rendered'
              % len(GMIC_PATH_EXPECTED))
    return problems


def run(ctx):
    """Runs the checks of this case file (with the user filter file only).

    Args:
        ctx: the run's harness.Context.

    Returns:
        A list of problems, empty if every check passed.
    """
    return check_gmic_path(ctx.host, ctx.plugins, ctx.work) if ctx.user_file else []
