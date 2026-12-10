"""Regression test of #304: a user's change of a layer input runs the filter's status again.

https://github.com/NatronGitHub/openfx-gmic/issues/304: connecting a layer input didn't rerun the
status of the filters that update it on edits. With --ofxh (openfx's HostSupport Python bindings),
User File Layer Status (clip_changes_304.gmic), whose status counts the images it gets, must run
its status after a user connects or disconnects a layer input that it gets, as after a change of
Source: hostDemo can't change a clip, clip_changes_host.py does.
"""
import harness


# (#304) the filter whose status gives Count the number of images it gets, after changes of its
# inputs made by clip_changes_host.py, from Source alone: (change, [Count after it, the runs for
# the status that it made]). A user's connection or disconnection of a layer input runs the
# status, as a change of Source does (#173); a host's own (kOfxChangePluginEdited, a project
# load) doesn't; with Inputs at Active, the filter gets Source alone, and a layer input's change
# runs nothing. A user's change of Inputs runs it (#289).
LAYER_STATUS_PLUGIN = 'eu.gmic.UserFileLayerStatus'
LAYER_STATUS_STEPS = [
    (['connect', 'Layer -1', 'user'], [2, 1]),
    (['connect', 'Layer -2', 'user'], [3, 1]),
    (['disconnect', 'Layer -1', 'user'], [1, 1]),  # (an unconnected input ends the stack)
    (['connect', 'Layer -1', 'plugin'], [1, 0]),
    (['set', 'Inputs', 0], [1, 1]),  # Active
    (['disconnect', 'Layer -2', 'user'], [1, 0]),
    (['set', 'Inputs', 1], [2, 1]),  # All
    (['connect', 'Source', 'user'], [2, 1]),  # (Source changed)
]


def check_clip_changes(plugins, work, ofxh_dir):
    """Changes the inputs of LAYER_STATUS_PLUGIN as a user does, and checks its status runs (#304).

    hostDemo never tells the plug-in about a change of a clip: clip_changes_host.py does, on the
    ofxh module.

    Args:
        plugins: the directory with GMICn.ofx.bundle.
        work: the work directory, with the user file installed.
        ofxh_dir: the directory of the ofxh module.

    Returns:
        A list of problems, empty if each change of LAYER_STATUS_STEPS gave its Count and runs.
    """
    results, problems = harness.ofxh_changes(plugins, work, ofxh_dir, LAYER_STATUS_PLUGIN, 'Count',
                                             [step for step, _ in LAYER_STATUS_STEPS])
    problems += ['%s, after %s: [Count, runs] %r, expected %r' % (LAYER_STATUS_PLUGIN, step, got, expected)
                 for (step, expected), got in zip(LAYER_STATUS_STEPS, results) if got != expected]
    if not problems:
        print('status after clip changes (#304): %d changes checked' % len(LAYER_STATUS_STEPS))
    return problems


def run(ctx):
    """Runs the checks of this case file (with --ofxh only).

    Args:
        ctx: the run's harness.Context.

    Returns:
        A list of problems, empty if every check passed.
    """
    if not ctx.ofxh_dir:
        print('status after clip changes (#304): not checked (no --ofxh)')
        return []
    return check_clip_changes(ctx.plugins, ctx.work, ctx.ofxh_dir)
