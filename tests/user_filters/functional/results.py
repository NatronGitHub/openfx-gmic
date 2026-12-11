"""The renders of the filters of a user filter file, which run the commands of the file (#168).

Its filters (results.gmic) call a command that the file defines ("Unknown command" before
https://github.com/NatronGitHub/openfx-gmic/issues/168), a built-in command, and a built-in
command that the file replaces: each output must be the uniform color that the filter fills it
with (EXPECTED, which the driver renders). User File Five Channels returns 5 channels, which must
fail the render (#206). User File Depth's result has a depth of three red slices: the output must
be the first slice, red and opaque, as in G'MIC-Qt. User File Input Channels fills its output with
50 per channel of Source that it gets: 3 on an input that hostDemo says is opaque (#opaque, or
RGB), as G'MIC-Qt gets a layer without alpha; 4 on the test's input (unpremultiplied) and on a
premultiplied one; 3 with Ignore Alpha on. On an opaque Source, its output must be declared
opaque, but not User File Add Alpha's, whose result has an alpha, nor User File Opaque Crop's, a
smaller RGB result, which leaves the rest transparent. User File Keep gives its input back: on an
image with alpha 0.5 that hostDemo says is opaque, the output must be opaque; unpremultiplied, it
keeps the alpha.
User File Empty File fills its output with 50 per argument: its empty File, the last parameter, is
none for G'MIC, as in G'MIC-Qt (1), and a file name is one (2).
The file also defines a command that the plug-in hot-fixes, which must be kept, with a note. Its
User File Cpus filter fills its output with G'MIC's $_cpus, rendered without OMP_NUM_THREADS so
that the plug-in sets it (#188): the value, printed, must be the number of CPUs (hostDemo runs one
render, whose fair share is all the hardware threads). This shows that the count reaches G'MIC,
not that the plug-in's prefix is applied: the value is also G'MIC's own default.
With a copy of the whole built-in standard library before the filters (the driver's --stdlib), a
copy of the built-in commands still gets the hot fixes: no other hot-fix note, and no warning.
"""
import os
import struct
import render_plugins
import harness


# plug-in id: the RGB color of its output (G'MIC's 0..255 values, divided by 255)
EXPECTED = {
    'eu.gmic.UserFileOwnCommand': (0.25, 0.25, 0.25),
    'eu.gmic.UserFileBuiltinCommand': (0.5, 0.0, 1.0),
    'eu.gmic.UserFileOverride': (128 / 255.0,) * 3,
    # NaN, +inf and -inf in G'MIC's result: 0, 1 and 0, as in an 8-bit output
    'eu.gmic.UserFileNonFinite': (0.0, 1.0, 0.0),
    # the first slice of a result with a depth, in its own colours, opaque (as in G'MIC-Qt)
    'eu.gmic.UserFileDepth': (1.0, 0.0, 0.0, 1.0),
    # 50 per channel of Source: 4, the test's input is RGBA (see check_input_channels)
    'eu.gmic.UserFileInputChannels': (200 / 255.0,) * 3 + (1.0,),
    # 50 per argument: its empty File, last, is none, as in G'MIC-Qt (see check_empty_file)
    'eu.gmic.UserFileEmptyFile': (50 / 255.0,) * 3 + (1.0,),
}
DEFINED_BY = ' is defined by '  # the note of a kept definition of a hot-fixed command
KEPT_NOTE = "'_fx_marquetry_render'" + DEFINED_BY
HOTFIX_WARNING = 'Warning: hot fix'
CPUS_PLUGIN = 'eu.gmic.UserFileCpus'  # its output is G'MIC's $_cpus (divided by 255)
# its result has 5 channels: the render must fail with this message
CHANNELS_PLUGIN = 'eu.gmic.UserFileFiveChannels'
CHANNELS_ERROR = 'has 5 channels (should be at most 4)'
# fills its output with 50 per channel of Source that it gets (see check_input_channels)
INPUT_CHANNELS_PLUGIN = 'eu.gmic.UserFileInputChannels'
# gives its input back (see check_input_channels), on an input whose alpha is HALF_ALPHA
KEEP_PLUGIN = 'eu.gmic.UserFileKeep'
# gives its input an alpha channel (see check_input_channels)
ADD_ALPHA_PLUGIN = 'eu.gmic.UserFileAddAlpha'
# crops its RGB input to its top-left quarter (see check_input_channels)
OPAQUE_CROP_PLUGIN = 'eu.gmic.UserFileOpaqueCrop'
# the output's premultiplication in hostDemo's report (clipPreferences)
OPAQUE = 'OfxImageOpaque'
PREMULTIPLIED = 'OfxImageAlphaPremultiplied'
UNPREMULTIPLIED = 'OfxImageAlphaUnPremultiplied'
# 50 per argument that it gets (see check_empty_file)
EMPTY_FILE_PLUGIN = 'eu.gmic.UserFileEmptyFile'
HALF_ALPHA_FILE = 'half_alpha.pfm'
HALF_ALPHA = 0.5


def check_input_channels(host, plugins, work):
    """Checks the channels that the filter gets of Source, with and without Ignore Alpha.

    INPUT_CHANNELS_PLUGIN fills its output with 50 per channel: an input that the host says is
    opaque (#opaque, or RGB, #rgb) must reach it as RGB, as G'MIC-Qt gives a layer without
    alpha, an unpremultiplied or premultiplied one as RGBA (without Ignore Alpha); the output is
    opaque in every case, and declared opaque for an opaque Source (its result has no alpha), so
    that a G'MIC node after it gets RGB too, with an alpha of 1 everywhere; not for
    ADD_ALPHA_PLUGIN, whose result has an alpha, nor for OPAQUE_CROP_PLUGIN, whose smaller result
    leaves the output's other pixels transparent (with Resize Mode Fixed: padded with alpha 0).

    Args:
        host: the path of hostDemo.
        plugins: the directory with GMICn.ofx.bundle.
        work: the work directory, with the user file installed.

    Returns:
        A list of problems, empty if the filter got the expected channels.
    """
    problems = []
    # (each case: the plug-in, the input's suffix, Ignore Alpha, the output's color, and its
    # premultiplication: opaque for an opaque Source and a result without alpha)
    def channels(n):
        return (n * 50 / 255.0,) * 3 + (1.0,)
    cases = ((INPUT_CHANNELS_PLUGIN, '#opaque', 0, channels(3), OPAQUE),
             (INPUT_CHANNELS_PLUGIN, '#rgb', 0, channels(3), OPAQUE),
             (INPUT_CHANNELS_PLUGIN, '#premult', 0, channels(4), PREMULTIPLIED),
             (INPUT_CHANNELS_PLUGIN, '#unpremult', 0, channels(4), UNPREMULTIPLIED),
             (INPUT_CHANNELS_PLUGIN, '#opaque', 1, channels(3), OPAQUE),
             (INPUT_CHANNELS_PLUGIN, '#unpremult', 1, channels(3), UNPREMULTIPLIED),
             (ADD_ALPHA_PLUGIN, '#opaque', 0, None, UNPREMULTIPLIED),
             (OPAQUE_CROP_PLUGIN, '#opaque', 0, None, UNPREMULTIPLIED))
    for pid, suffix, ignore_alpha, color, premult in cases:
        name = '%s on Source%s, Ignore Alpha %d' % (pid, suffix, ignore_alpha)
        args = ['-i', 'Source=file:../input.pfm' + suffix, '-s', 'Ignore Alpha=%d' % ignore_alpha]
        found, report, _ = harness.render_report(host, plugins, work, pid, args, color or (), clips=())
        problems += ['%s: %s' % (name, p) for p in found]
        found_premult = ((report or {}).get('clipPreferences') or {}).get('outputPremultiplication')
        if report and found_premult != premult:
            problems.append('%s: the output is declared %s, expected %s'
                            % (name, found_premult, premult))
        output = (harness.first_render(report).get('output') or {}) if report else {}
        lows, highs = output.get('min') or [], output.get('max') or []
        if report and premult == OPAQUE and (len(lows) < 4 or lows[3] != 1.0 or highs[3] != 1.0):
            problems.append('%s: declared opaque, but its alpha is in [%s, %s]'
                            % (name, lows[3:4], highs[3:4]))

    # OPAQUE_CROP_PLUGIN with Resize Mode Fixed: its smaller result, padded with transparent black
    name = '%s on Source#opaque, Fixed' % OPAQUE_CROP_PLUGIN
    args = ['-i', 'Source=file:../input.pfm#opaque', '-s', 'Resize Mode=0']
    found, report, _ = harness.render_report(host, plugins, work, OPAQUE_CROP_PLUGIN, args, (), clips=())
    problems += ['%s: %s' % (name, p) for p in found]
    output = (harness.first_render(report).get('output') or {}) if report else {}
    lows, highs = output.get('min') or [], output.get('max') or []
    if report and (len(lows) < 4 or lows[3] != 0.0 or highs[3] != 1.0):
        problems.append('%s: its alpha is in [%s, %s], expected [0, 1] (padding)'
                        % (name, lows[3:4], highs[3:4]))
    # KEEP_PLUGIN on an image whose alpha is HALF_ALPHA: flagged opaque, the filter gets no alpha
    # and the output is opaque; unpremultiplied, the output keeps the alpha
    write_half_alpha(os.path.join(work, HALF_ALPHA_FILE))
    keep_cases = (('#opaque', 1.0), ('#unpremult', HALF_ALPHA))
    for suffix, alpha in keep_cases:
        name = '%s on Source with alpha %g%s' % (KEEP_PLUGIN, HALF_ALPHA, suffix)
        args = ['-i', 'Source=file:../input.pfm+../%s%s' % (HALF_ALPHA_FILE, suffix)]
        result = render_plugins.render(host, args, plugins, work, harness.TIMEOUT,
                                       (KEEP_PLUGIN, harness.CONTEXT, []))
        if result.problem:
            problems.append('%s: %s %s' % (name, result.problem, ' '.join(result.errors)))
            continue
        output = harness.first_render(result.report).get('output') or {}
        lows, highs = output.get('min') or [], output.get('max') or []
        if (len(lows) < 4 or len(highs) < 4 or abs(lows[3] - alpha) > harness.TOLERANCE
                or abs(highs[3] - alpha) > harness.TOLERANCE):
            problems.append('%s: the alpha is in [%s, %s], expected %g'
                            % (name, lows[3:4], highs[3:4], alpha))
    if not problems:
        print('channels of opaque inputs: %d cases checked' % (len(cases) + len(keep_cases) + 1))
    return problems


def check_empty_file(host, plugins, work):
    """Checks that a file name is an argument, while an empty file parameter, last, is none.

    EMPTY_FILE_PLUGIN fills its output with 50 per argument: with its File set, it gets 2 (its
    EXPECTED output, with File empty, is 1, as G'MIC-Qt's "" gives: G'MIC drops an empty last
    argument).

    Args:
        host: the path of hostDemo.
        plugins: the directory with GMICn.ofx.bundle.
        work: the work directory, with the user file installed.

    Returns:
        A list of problems, empty if the filter got 2 arguments.
    """
    found, _, _ = harness.render_report(host, plugins, work, EMPTY_FILE_PLUGIN, ['-s', 'File=out.cimg'],
                                        (100 / 255.0,) * 3 + (1.0,))
    return ['%s with a File: %s' % (EMPTY_FILE_PLUGIN, p) for p in found]


def write_half_alpha(path):
    """Writes a Pf file of the test's input size, HALF_ALPHA everywhere.

    It is an alpha file for hostDemo's file:<rgb>.pfm+<alpha>.pfm input.

    Args:
        path: the file to write.
    """
    width, height = render_plugins.INPUT_WIDTH, render_plugins.INPUT_HEIGHT
    with open(path, 'wb') as f:
        f.write(b'Pf\n%d %d\n-1.0\n' % (width, height))
        f.write(struct.pack('<%df' % (width * height), *([HALF_ALPHA] * (width * height))))


def check_cpus(host, plugins, work):
    """Renders CPUS_PLUGIN without OMP_NUM_THREADS, and prints and checks G'MIC's $_cpus.

    The value must be the number of CPUs: this catches a count that falls back to hostDemo's 1,
    but the plug-in's count for a single render is also G'MIC's own default.

    Args:
        host: the path of hostDemo.
        plugins: the directory with GMICn.ofx.bundle.
        work: the work directory, with the user file installed.

    Returns:
        A list of problems, empty if $_cpus is the number of CPUs.
    """
    result = render_plugins.render(
        host, [], plugins, work, harness.TIMEOUT, (CPUS_PLUGIN, harness.CONTEXT, ['Source']), host_threads=True)
    if result.problem:
        return ['%s: %s %s' % (CPUS_PLUGIN, result.problem, ' '.join(result.errors))]
    output = harness.first_render(result.report).get('output') or {}
    lows, highs = output.get('min') or [None], output.get('max') or [None]
    if lows[0] is None or highs[0] is None or abs(highs[0] - lows[0]) > harness.TOLERANCE:
        return ['%s: not a uniform output (%s, %s)' % (CPUS_PLUGIN, lows, highs)]
    cpus, ncpu = round(lows[0] * 255), os.cpu_count() or 1
    print("G'MIC's $_cpus in a render without OMP_NUM_THREADS: %d (%d CPUs)" % (cpus, ncpu))
    if cpus != ncpu:
        return ['%s: $_cpus is %d, not the number of CPUs (%d)' % (CPUS_PLUGIN, cpus, ncpu)]
    return []


def check_channels(host, plugins, work):
    """Renders CHANNELS_PLUGIN, whose render must fail with CHANNELS_ERROR.

    Args:
        host: the path of hostDemo.
        plugins: the directory with GMICn.ofx.bundle.
        work: the work directory, with the user file installed.

    Returns:
        A list of problems, empty if the render failed with that message.
    """
    result = render_plugins.render(
        host, [], plugins, work, harness.TIMEOUT, (CHANNELS_PLUGIN, harness.CONTEXT, ['Source']))
    if not result.problem:
        return ['%s: rendered, expected a failure (%s)' % (CHANNELS_PLUGIN, CHANNELS_ERROR)]
    if CHANNELS_ERROR not in result.log:
        return ['%s: %s, without the message %r' % (CHANNELS_PLUGIN, result.problem, CHANNELS_ERROR)]
    return []


def run(ctx):
    """Runs the checks of this case file.

    Args:
        ctx: the run's harness.Context.

    Returns:
        A list of problems, empty if every check passed.
    """
    problems = check_cpus(ctx.host, ctx.plugins, ctx.work)
    problems += check_channels(ctx.host, ctx.plugins, ctx.work)
    problems += check_input_channels(ctx.host, ctx.plugins, ctx.work)
    problems += check_empty_file(ctx.host, ctx.plugins, ctx.work)
    if not any(KEPT_NOTE in log for log in ctx.render_logs):
        problems.append("no note that the file's own definition of '_fx_marquetry_render' is kept")
    return problems


def run_with_stdlib(ctx):
    """Runs the checks of this case file with a copy of the standard library before the filters.

    Args:
        ctx: the run's harness.Context.

    Returns:
        A list of problems, empty if no render logged another hot-fix note or a hot-fix warning.
    """
    problems = []
    for log in ctx.render_logs:
        problems += ['unexpected: ' + line.strip() for line in log.splitlines()
                     if (DEFINED_BY in line and KEPT_NOTE not in line) or HOTFIX_WARNING in line]
    return problems
