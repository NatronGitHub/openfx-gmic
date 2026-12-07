"""Regression test of #231: a status value "{}" keeps the parameter's value, whatever its type.

https://github.com/NatronGitHub/openfx-gmic/issues/231: an empty status value "{}" set booleans
to off and texts to empty. User File Status Keep (status_keep_231.gmic) gives the empty value "{}"
for every parameter but one, which must keep its value whatever its type, also with a visibility
("{}_0", "{}_1"), after edits and in a render, which runs its preview command first (#206).
"""
import harness

STATUS_KEEP = 'eu.gmic.UserFileStatusKeep'
# plug-in id: the RGB color of its output: the preview's status, which the render runs first, gives
# Steps 7 and keeps Flag on
EXPECTED = {STATUS_KEEP: (0.25, 1.0, 0.7)}
# (#231) User File Status Keep's edits of a parameter of each type but Steps, which its status
# sets to 7 (Flag keeps its default, on), and the values that the parameters must have after them
KEEP_EDITS = ['-s', 'Level=0.6', '-s', 'Pick=2', '-s', 'Tint=0.2,0.4,0.6', '-s', 'Spot=40,30',
              '-s', 'Label=edited', '-s', 'Path=edited.txt', '-s', 'Folder=edited']
KEEP_VALUES = {'Level': 0.6, 'Steps': 7, 'Pick': 2, 'Flag': True, 'Tint': [0.2, 0.4, 0.6],
               'Spot': [40.0, 30.0], 'Label': 'edited', 'Path': 'edited.txt', 'Folder': 'edited'}
STATUS_CASES = (
    # no edit: only the render applies the status of its preview, in its own copy of the values
    # (Steps 7, Flag on); the parameters keep theirs
    harness.StatusCase(STATUS_KEEP, [], True, (0.25, 1.0, 0.7), {'Steps': 3, 'Flag': True}, {}, {}, 0),
    # Mode Keep, after each edit: "{}" keeps each parameter's value (the edits'), "{7}" sets Steps;
    # every parameter keeps its initial state (shown and enabled)
    harness.StatusCase(STATUS_KEEP, KEEP_EDITS, True, (0.6, 1.0, 0.7), dict(KEEP_VALUES, Mode=0),
                       {p: False for p in KEEP_VALUES}, {p: True for p in list(KEEP_VALUES) + ['Mode']},
                       len(KEEP_EDITS) // 2),
    # Mode Visibility: the values stay, and every other parameter is hidden or disabled, but the
    # point Spot, which stays shown and enabled (Parameter::followsStatus)
    harness.StatusCase(STATUS_KEEP, KEEP_EDITS + ['-s', 'Mode=1'], True, (0.6, 1.0, 0.7),
                       dict(KEEP_VALUES, Mode=1),
                       {'Level': True, 'Pick': True, 'Tint': True, 'Label': True, 'Folder': True,
                        'Steps': False},
                       {'Steps': False, 'Flag': False, 'Spot': True, 'Path': False},
                       len(KEEP_EDITS) // 2 + 1),
)


def run(ctx):
    """Runs the checks of this case file.

    Args:
        ctx: the run's harness.Context.

    Returns:
        A list of problems, empty if every check passed.
    """
    problems = harness.check_status(ctx.host, ctx.plugins, ctx.work, STATUS_CASES)
    if not problems:
        print('status values that keep the parameter\'s value (#231): %d cases checked' % len(STATUS_CASES))
    return problems
