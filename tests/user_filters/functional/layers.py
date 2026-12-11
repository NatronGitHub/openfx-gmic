"""Layer inputs and output layers: what a filter for several layers gets and gives (#187, #207, #289, #336).

User File Layers has two results: Output Layer must give each, and Merged, the default, both
composited (EXPECTED, which the driver renders; #207). User File Layer Stack gets Source and its 15
layer inputs (https://github.com/NatronGitHub/openfx-gmic/issues/187), each a solid color: its
output shows how many images it got, and whether they came in order; with Layer -9 unconnected, it
gets the first 9 only. User File Layer Pair, the same filter with G'MIC-Qt's input mode "+" (Active
and below), must have Layer -1 only, and get Source and Layer -1, as G'MIC-Qt's active layer and the
one below it (#336; 4 layer inputs before). Inputs at Active must give Source alone (#289). User
File Merge Fails's results can't be merged: its warning must be on the node on hostDemo, and logged
on hostDemo --ofx11, which refuses persistent messages (#274).
"""
import render_plugins
import harness


# (#207) the filter with two layers: Output Layer, and the RGB value of its output (Merged, the
# default, is in EXPECTED)
LAYERS_PLUGIN = 'eu.gmic.UserFileLayers'
# plug-in id: the RGB color of its output: Output Layer Merged, the default (#207), the red layer
# at 50% over the blue one
EXPECTED = {LAYERS_PLUGIN: (0.5, 0.0, 0.5)}
LAYER_CASES = [
    ('Layer 0', ['-s', 'Output Layer=1'], (1.0, 0.0, 0.0)),
    ('Layer -1', ['-s', 'Output Layer=2'], (0.0, 0.0, 1.0)),
]
# the same filter with input mode "+" (Active and below): Layer -1 only (#336), and $_input_layers 3
# (#286)
PAIR_PLUGIN = 'eu.gmic.UserFileLayerPair'
PAIR_LAYERS = 1
# the same filter with no input mode, whose Inputs defaults to Active (#289)
DEFAULT_PLUGIN = 'eu.gmic.UserFileLayerDefault'
# (#289) Inputs, with every layer input connected: (case, plug-in, its number of layer inputs, the
# hostDemo arguments, whether Inputs is Active, the RGB value of the output). Active (option 0)
# gives Source alone, and $_input_layers 1, also with Layers from Source; the other option gives
# the layers, and $_input_layers 2 (All) or 3 (Active and below).
INPUTS_CASES = [
    ('no input mode, default Active', DEFAULT_PLUGIN, harness.STACK_LAYERS, [], True, (1 / 16.0, 1.0, 1 / 16.0)),
    ('no input mode, All', DEFAULT_PLUGIN, harness.STACK_LAYERS, ['-s', 'Inputs=1'], False, (1.0, 1.0, 2 / 16.0)),
    ('"*", Active', harness.STACK_PLUGIN, harness.STACK_LAYERS, ['-s', 'Inputs=0'], True, (1 / 16.0, 1.0, 1 / 16.0)),
    ('"*", Active, Layers from Source 15', harness.STACK_PLUGIN, harness.STACK_LAYERS,
     ['-s', 'Inputs=0', '-s', 'Layers from Source=15'], True, (1 / 16.0, 1.0, 1 / 16.0)),
    ('"+", Active', PAIR_PLUGIN, PAIR_LAYERS, ['-s', 'Inputs=0'], True, (1 / 16.0, 1.0, 1 / 16.0)),
]
STACK_CASES = [
    ('all %d layer inputs' % harness.STACK_LAYERS, harness.stack_inputs(), (1.0, 1.0, 2 / 16.0)),
    ('Layer -9 unconnected', harness.stack_inputs(unconnected=(9,)), (9 / 16.0, 1.0, 2 / 16.0)),
    # Layer Times: no layer input connected, every layer from Source (black): 16 images only if all
    # 15 come from Source (5 if it stopped at 4), not in order (whatever their time offsets: -1 to
    # -15 if hostDemo's -s is a user edit, else 0; Source is the same at every frame)
    ('Layers from Source 15', harness.stack_inputs(unconnected=range(1, harness.STACK_LAYERS + 1)) +
     ['-s', 'Layers from Source=15'], (1.0, 0.0, 2 / 16.0)),
]
# (#260) results that G'MIC can't merge: Merged gives Layer 0 (green), with this warning on the node
MERGE_FAILS_PLUGIN = 'eu.gmic.UserFileMergeFails'
MERGE_FAILS_OUTPUT = (0.0, 1.0, 0.0)
MERGE_FAILED_WARNING = "couldn't merge the results"
# (the plug-in's log, #274) a render warning that the host didn't show: it lacks or refuses
# persistent messages
UNSHOWN_WARNING = 'warning (the host shows no persistent message): '


def check_inputs(pid, report, layers):
    """Checks that a plug-in's input clips are Source and Layer -1 to Layer -layers.

    Args:
        pid: the plug-in id, for the problems.
        report: hostDemo's parsed report.json, or None (a failed render, already a problem).
        layers: the number of layer inputs that the plug-in must have.

    Returns:
        A list of problems, empty if the inputs are these.
    """
    if report is None:
        return []
    expected = ['Source'] + ['Layer -%d' % k for k in range(1, layers + 1)]
    found = sorted(report.get('inputs') or {})
    if found != sorted(expected):
        return ['%s: input clips %s, expected %s' % (pid, found, expected)]
    return []


def check_active_inputs(pid, report):
    """Checks that Inputs at Active (#289) leaves the layer inputs out of a render.

    Args:
        pid: the plug-in id, for the problems.
        report: hostDemo's parsed report.json, or None (a failed render, already a problem).

    Returns:
        A list of problems, empty if every layer clip got an empty region of interest and the
        Layer Times group was hidden.
    """
    if report is None:
        return []
    problems = []
    for render in report.get('renders') or []:
        clips = (render.get('regionsOfInterest') or {}).get('clips') or {}
        asked = sorted(c for c, roi in clips.items() if c.startswith('Layer ') and roi != [0, 0, 0, 0])
        if asked:
            problems.append('%s: regions of interest asked of %s at Active' % (pid, ', '.join(asked)))
    if not ((report.get('params') or {}).get('Layer Times') or {}).get('secret'):
        problems.append('%s: the Layer Times group is not hidden at Active' % pid)
    return problems


def check_pair_params(host, plugins, work):
    """Checks the layer time parameters of PAIR_PLUGIN (input mode "+"), which has Layer -1 only.

    Layers from Source must go up to 1, and Layer -1 must be the only layer input with a time
    offset.

    Args:
        host: the path of hostDemo.
        plugins: the directory with GMICn.ofx.bundle.
        work: the work directory, with the user file installed.

    Returns:
        A list of problems, empty if the parameters are these.
    """
    problem, params, _ = harness.describe(host, plugins, work, PAIR_PLUGIN)
    if problem:
        return ['%s: %s' % (PAIR_PLUGIN, problem)]
    problems = []
    from_source_max = (params.get('Layers from Source') or {}).get('max')
    if from_source_max != PAIR_LAYERS:
        problems.append('%s: Layers from Source goes up to %r, expected %d'
                        % (PAIR_PLUGIN, from_source_max, PAIR_LAYERS))
    offsets = sorted(n for n in params if n.endswith(' Time Offset'))
    expected = ['Layer -%d Time Offset' % k for k in range(1, PAIR_LAYERS + 1)]
    if offsets != expected:
        problems.append('%s: time offsets %s, expected %s' % (PAIR_PLUGIN, offsets, expected))
    return problems


def check_layers(host, plugins, work):
    """Renders LAYERS_PLUGIN with each Output Layer of LAYER_CASES, and the other layer plug-ins.

    MERGE_FAILS_PLUGIN, whose results G'MIC can't merge, must output Layer 0 with a warning: on
    hostDemo, on the node, without the log line of a warning that the host didn't show; on
    hostDemo --ofx11, which refuses persistent messages, in that log line (#274).
    STACK_PLUGIN must get its layer inputs in order, up to the first unconnected one (STACK_CASES).
    PAIR_PLUGIN (input mode "+") must have Layer -1 only, and get Source and Layer -1; its layer
    times, Layers from Source up to 1 and Layer -1's time offset only (check_pair_params). Inputs at
    Active must give Source alone, ask nothing of the layer clips and hide Layer Times, the other
    option must give the layers (INPUTS_CASES).

    Args:
        host: the path of hostDemo.
        plugins: the directory with GMICn.ofx.bundle.
        work: the work directory, with the user file installed.

    Returns:
        A list of problems, empty if every case gave its output.
    """
    problems = []
    for name, args, output in LAYER_CASES:
        found, _, _ = harness.render_report(host, plugins, work, LAYERS_PLUGIN, args, output)
        problems += ['%s, %s: %s' % (LAYERS_PLUGIN, name, p) for p in found]
    found, report, log = harness.render_report(host, plugins, work, MERGE_FAILS_PLUGIN, [],
                                               MERGE_FAILS_OUTPUT)
    problems += ['%s: %s' % (MERGE_FAILS_PLUGIN, p) for p in found]
    if report is not None and not any(MERGE_FAILED_WARNING in (m.get('text') or '')
                                      for m in report.get('messages') or []):
        problems.append('%s: no warning with %r on the node'
                        % (MERGE_FAILS_PLUGIN, MERGE_FAILED_WARNING))
    if UNSHOWN_WARNING in log:
        problems.append('%s: the warning, shown on the node, is also logged as not shown'
                        % MERGE_FAILS_PLUGIN)
    # (#274) a host that refuses persistent messages: the warning is in the log. (Not the output:
    # hostDemo --ofx11 pads Source to its project frame, see result_size.py's NO_MULTIRES_HOSTS.)
    name = '%s on hostDemo --ofx11' % MERGE_FAILS_PLUGIN
    result = render_plugins.render(host, ['--ofx11'], plugins, work, harness.TIMEOUT,
                                   (MERGE_FAILS_PLUGIN, harness.CONTEXT, ['Source']))
    if result.problem:
        problems.append('%s: %s %s' % (name, result.problem, ' '.join(result.errors)))
    elif not any(UNSHOWN_WARNING in line and MERGE_FAILED_WARNING in line
                 for line in result.log.splitlines()):
        problems.append('%s: no log line with %r and %r' % (name, UNSHOWN_WARNING, MERGE_FAILED_WARNING))
    if not problems:
        print('Output Layer (#207, #260, #274): %d cases checked' % (len(LAYER_CASES) + 2))
    stack_problems = []
    for name, args, output in STACK_CASES:
        found, report, _ = harness.render_report(host, plugins, work, harness.STACK_PLUGIN, args, output, clips=())
        stack_problems += ['%s, %s: %s' % (harness.STACK_PLUGIN, name, p) for p in found]
        stack_problems += check_inputs(harness.STACK_PLUGIN, report, harness.STACK_LAYERS)
    found, report, _ = harness.render_report(host, plugins, work, PAIR_PLUGIN, harness.stack_inputs(layers=PAIR_LAYERS),
                                             ((PAIR_LAYERS + 1) / 16.0, 1.0, 3 / 16.0), clips=())
    stack_problems += ['%s: %s' % (PAIR_PLUGIN, p) for p in found]
    stack_problems += check_inputs(PAIR_PLUGIN, report, PAIR_LAYERS)
    stack_problems += check_pair_params(host, plugins, work)
    if not stack_problems:
        print('layer inputs (#187, #336): %d cases checked' % (len(STACK_CASES) + 2))
    inputs_problems = []
    for name, pid, layers, args, active, output in INPUTS_CASES:
        found, report, _ = harness.render_report(host, plugins, work, pid, harness.stack_inputs(layers=layers) + args,
                                                 output, clips=())
        found += check_inputs(pid, report, layers)
        if active:
            found += check_active_inputs(pid, report)
        inputs_problems += ['%s, Inputs %s: %s' % (pid, name, p) for p in found]
    if not inputs_problems:
        print('Inputs (#289): %d cases checked' % len(INPUTS_CASES))
    return problems + stack_problems + inputs_problems


def run(ctx):
    """Runs the checks of this case file.

    Args:
        ctx: the run's harness.Context.

    Returns:
        A list of problems, empty if every check passed.
    """
    return check_layers(ctx.host, ctx.plugins, ctx.work)
