"""Regression test of #308: GMIC_PATH the home folder with a trailing separator reads ~/.gmic once.

https://github.com/NatronGitHub/openfx-gmic/issues/308: GMIC_PATH pointing to the home folder with a
trailing separator loaded ~/.gmic twice: every user filter appeared twice. With GMIC_PATH the home
folder followed by a separator, or by a separator and ".", ~/.gmic must be read once: its filter
User Gmic Path Home (HOME_FILTER_SOURCE, written there by the check) renders, and has no duplicate
plug-in (with the user filter file only, as functional/gmic_path.py).
"""
import os
import render_plugins
import harness

# (#308) a user source in the home folder, with GMIC_PATH the home folder in other forms (each
# suffix after it): read once, so that its filter is one plug-in, not two (the second one would be
# HOME_FILTER_PLUGIN + '2')
HOME_FILTER_SOURCE = '''#@gui User Gmic Path Home : fx_gmic_path_home, fx_gmic_path_home
fx_gmic_path_home :
  fill_color 255,255,0
'''
HOME_FILTER_PLUGIN = 'eu.gmic.UserGmicPathHome'
HOME_FILTER_EXPECTED = (1.0, 1.0, 0.0)
HOME_FORMS = (os.sep, os.sep + '.')


def check_gmic_path_home(host, plugins, work):
    """Renders the filter of HOME_FILTER_SOURCE with GMIC_PATH the home folder (#308).

    Args:
        host: the path of hostDemo.
        plugins: the directory with GMICn.ofx.bundle.
        work: the work directory, with the user file installed.

    Returns:
        A list of problems, empty if the filter is one plug-in for each of HOME_FORMS.
    """
    home = os.path.join(work, 'home')
    home_source = os.path.join(home, 'user.gmic' if os.name == 'nt' else '.gmic')
    with open(home_source, 'w', encoding='utf-8', newline='') as f:
        f.write(HOME_FILTER_SOURCE)
    problems = []
    try:
        for form in HOME_FORMS:
            env = {'GMIC_PATH': home + form}
            name = '%s with GMIC_PATH=<home>%s' % (HOME_FILTER_PLUGIN, form)
            found, _, _ = harness.render_report(host, plugins, work, HOME_FILTER_PLUGIN, [], HOME_FILTER_EXPECTED,
                                                extra_env=env)
            problems += ['%s: %s' % (name, p) for p in found]
            duplicate = HOME_FILTER_PLUGIN + '2'
            result = render_plugins.render(host, [], plugins, work, harness.TIMEOUT,
                                           (duplicate, harness.CONTEXT, ['Source']), extra_env=env)
            if not result.problem:
                problems.append('%s: %s rendered: the user source was read twice' % (name, duplicate))
    finally:
        os.remove(home_source)
    if not problems:
        print('GMIC_PATH (#308): the home folder\'s user source read once, %d forms' % len(HOME_FORMS))
    return problems


def run(ctx):
    """Runs the checks of this case file (with the user filter file only).

    Args:
        ctx: the run's harness.Context.

    Returns:
        A list of problems, empty if every check passed.
    """
    return check_gmic_path_home(ctx.host, ctx.plugins, ctx.work) if ctx.user_file else []
