#!/usr/bin/env python3
"""Render the G'MIC plug-ins with openfx's hostDemo, as a load-and-render test.

Each plug-in is rendered at frame 0 with its default parameters, on a small fixed test input
(160x120 float RGB with gradients, stripes and a rectangle: every input clip, the extra layers
included, gets the same image), in its own directory, which keeps the host's output (hostDemo.log),
with a timeout. A plug-in with layer inputs is rendered in each case of LAYER_CASES (#287): Source
alone, Source and Layer -1, and every input (if more). The test fails on any load, describe,
instance or render error, and on a missing output (a crash is reported as "at exit" when hostDemo
had written report.json and the outputs), on NaN pixels in an output, and on NaN or infinite
values in G'MIC's result (which the plug-in writes as an 8-bit output does, NaN and -inf as 0 and
+inf as 1, and counts in its log), except for the plug-ins of KNOWN_NAN. A few plug-ins are skipped
(SKIP), are expected to fail with a given error (EXPECTED_FAIL), or have a longer timeout
(TIMEOUT), with the reason; the test also fails when an expected failure renders (XPASS), when a
plug-in of KNOWN_NAN renders without them (with --subset all; a warning otherwise), or when fewer
than --min-rendered plug-ins rendered (default: 100 with --subset pr, 700 with --subset all). It
warns when a listed plug-in, or a filter that uses the FFT, is not in the list of plug-ins, except
for COMMERCIAL builds (--stdlib is their standard library), which leave many out. A plug-in whose
result's size was not predicted (#228) is listed in a note, with a warning unless its prediction
timed out (the time depends on the runner's speed): warnings and notes, not failures.

usage: render_plugins.py --host <hostDemo, or the CMake build directory> [--config <config>]
                         --plugins <dir with GMICn.ofx.bundle>
                         --list <plug-in list> [--subset pr|all] [--stdlib <gmic_stdlib_community.h>]
                         [--jobs N] [--timeout S] [--min-rendered N] [--work <dir>]
                         [--only <id>[,<id>...]] [--host-arg <arg>]... [--host-threads]
--host <build dir> reads hostDemo-path.txt there (written by CMake with GMIC_BUILD_TESTS=ON), or
hostDemo-path-<config>.txt with a multi-config generator (--config, default Release).
The plug-in list (one line per plug-in: id, context and input clips, tab-separated) is written
by describe_plugins.sh with PLUGIN_LIST=<file>. --subset pr (the default) renders a
representative subset: the filters whose command uses the FFT (found in the G'MIC standard
library given by --stdlib), those that run their preview command before their main command (the
list's "#previewFirst<tab><id>" lines, from the plug-in's log), the multi-layer filters, the
sequence generators (its "#sequence<tab><id><tab><Input Frame>" lines), and every 30th plug-in
(sorted by id). A render whose preview command, run first, failed, or whose preview
status didn't have one value per parameter (the plug-in's log says so), is a failure.
A sequence generator (#255) is rendered at its default Input Frame, the first frame of its
sequence, which must not be transparent black, also in the general context: there the time domain
must start at that frame and have at least one frame (#294), its last frame must not be
transparent black, and the frame after it must be, with no region of interest (#293; a third
hostDemo run renders these two). When a measurement timed out (the plug-in's log says so, #397),
the length is unknown: a time domain that starts elsewhere (it is Source's) only gets a warning if
the second run's measurement timed out, and the frame after it if the second or the third run's
did; both are counted in the summary.
--only renders just the given plug-ins, also those in SKIP (e.g. the ones that download data),
and fails unless they all render. --host-arg passes an extra argument to hostDemo (repeatable),
e.g. --host-arg=--ofx14 (an OFX 1.4-only host).
hostDemo gets OMP_NUM_THREADS=2 unless it is set; with --host-threads, OMP_NUM_THREADS is unset,
so that the plug-in sets G'MIC's thread count (hostDemo's multithread suite reports 1 CPU, and the
plug-in's fair share gives the single render of a hostDemo process all the hardware threads).
--jobs (renders at a time) defaults to the core count, at most 4 (DEFAULT_JOBS).
"""
import argparse
import array
import concurrent.futures
import json
import math
import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import threading
import time
import typing
import zlib

# Plug-ins that can't render in a headless host, or that fail by design outside G'MIC-Qt
SKIP = {
    'eu.gmic.ToutInteractif': 'needs a display (x_paint)',
    'eu.gmic.GamesDemos': 'needs a display (interactive demos, e.g. x_pacman)',
    'eu.gmic.SamjSelectionHermiteSpline': 'needs a display (x_spline)',
    'eu.gmic.Comicbook': "needs a display ('This filter requires the X11 or GDI32 graphic library')",
    'eu.gmic.Lineart': "needs a display ('This filter requires the X11 or GDI32 graphic library')",
    'eu.gmic.PinkTestOperatorBianca': "runs the external executable 'pink.asf'",
    'eu.gmic.PinkOperator': "runs Pink's external executables (pink)",
    'eu.gmic.PinkOperatorBinary': "runs Pink's external executables (pink)",
    'eu.gmic.CImgNLMeans': "runs the external executable 'use_nlmeans'",
    'eu.gmic.CImgSkeleton': "runs the external executable 'use_skeleton'",
    # they download data at render time (G'MIC's input_cached, from gmic.eu, or another site),
    # which CI runners may not reach (UpscaleCNN2x failed on Windows)
    'eu.gmic.GmickyRoddy': 'downloads its mascot images (sp gmicky...: img/sample_*.png)',
    'eu.gmic.GenerateRandomPortrait': 'downloads its image (portrait: thispersondoesnotexist.com)',
    'eu.gmic.UpscaleCNN2x': 'downloads its network (gmic_scale2x_cnn.gmz)',
    'eu.gmic.DenoiseCNN': 'downloads its network (gmic_denoise_cnn.gmz)',
    'eu.gmic.AddGrain': 'downloads its grain images (gmic_grain.gmz)',
    'eu.gmic.LightLeaks': 'downloads its light leaks (gmic_lightleaks.gmz)',
    'eu.gmic.SampleImage': 'downloads its sample images (img/sample_*.png)',
    'eu.gmic.ColorPresets': 'downloads CLUTs (clut: gmic_cluts.gmz)',
    'eu.gmic.SimulateFilm': 'downloads CLUTs (clut: gmic_cluts.gmz)',
    'eu.gmic.SaveNoisePrint': 'two passes on 2 input images, the first one saves a noise print file',
}
# The renders of the plug-ins with layer inputs (#287): (case, the number of layer inputs connected
# after Source, None for all of them, the hostDemo arguments). Source alone keeps the defaults
# (Inputs at Active, #289, or at the layers for the filters that declare them); the others set
# Inputs to its second option (Inputs=1: All, or Active and below), so that the filter gets the
# layers. The other plug-ins are rendered once, with every input connected.
SOURCE_ALONE, TWO_INPUTS, ALL_INPUTS = 'Source alone', 'Source and Layer -1', 'every input'
LAYER_CASES = (
    (SOURCE_ALONE, 0, []),
    (TWO_INPUTS, 1, ['-s', 'Inputs=1']),
    (ALL_INPUTS, None, ['-s', 'Inputs=1']),
)
# Plug-ins that fail with their default parameters, checked with G'MIC 4.1.0 (each entry again with
# 4.1.1) and the hot fixes of gmic_hotfixes.gmic: in G'MIC itself (also with the gmic command
# line), in the plug-in ("plug-in:"), or because of this test ("test:", e.g. every layer input is
# connected). Each entry is (the error that the plug-in's log must contain, the reason[, the cases
# of LAYER_CASES where it fails, all of them if not given]). An expected failure only counts if the
# render exits with an error status and its log contains that error: a crash, a timeout, a
# missing output or another error is a failure. A listed plug-in that renders is a failure too
# (XPASS), so that the list never goes stale: remove it from the list.
EXPECTED_FAIL = {
    # point defaults outside the input: the plug-in moves them into Source only when the user
    # connects or changes it (#78); a host that connects Source when it creates the instance, as
    # hostDemo does, keeps them relative to the project (720x576), not to the 160x120 Source
    'eu.gmic.KaleidoscopeReptorianPolar': ("Invalid Number - Variable 3",
                                           "plug-in (hosts that connect Source at creation): point default "
                                           "outside the input"),
    'eu.gmic.SolveMaze': ("Command 'minimal_path': Invalid argument '22.5%,-356%,0,427.5%,76%,0'",
                          "plug-in (hosts that connect Source at creation): point defaults outside the input"),
    # no file by default: its Filename (filein()) is empty
    'eu.gmic.ImportData': ("Unknown filename", "imports a file chosen by the user, none by default"),
    # (#287) filters for two layers or more: with Source alone, they fail as in G'MIC-Qt until the user
    # picks All. Their Inputs defaults to Active (#289) if they declare no input mode (CLUT from After
    # Before Layers, Fourier Picture Watermark, Stylize), and Source alone is all they get anyway
    # with "*" (Drawn Montage, Transfer Colors Multi)
    'eu.gmic.CLUTfromAfterBeforeLayers': ("At least two input layers are needed to run this filter",
                                          "filter: needs 2 layers", (SOURCE_ALONE,)),
    'eu.gmic.FourierPictureWatermark': ("Invalid selection [1] (not in range -1...0)",
                                        "filter: needs 2 layers", (SOURCE_ALONE,)),
    'eu.gmic.Stylize': ("At least two layers are required in this mode",
                        "filter: its default mode needs 2 layers", (SOURCE_ALONE,)),
    'eu.gmic.DrawnMontage': ("A top layout layer is missing", "filter: needs a layout layer", (SOURCE_ALONE,)),
    'eu.gmic.TransferColorsMulti': ("At least two layers are required", "filter: needs 2 layers", (SOURCE_ALONE,)),
    # filters for 1 or 2 layers, which fail with every layer input connected
    'eu.gmic.Softlight': ("softlight: Select 1-2 images",
                          "test: afre_softlight takes 1 or 2 images, and gets the 16 connected inputs", (ALL_INPUTS,)),
    'eu.gmic.DOFManipulation': ("This option is available for single layer only",
                                "test: its default mode needs a single layer, and gets the connected layer inputs",
                                (TWO_INPUTS, ALL_INPUTS)),
}
# Plug-ins whose G'MIC result has NaN or infinite values with their default parameters, as seen
# with G'MIC 4.1.0 in the weekly full Linux run (--subset all) and in one full macOS run (the same
# four, the counts below), and before with G'MIC 4.0.8 in every full Linux run: what is known, with
# the counts of NaN or infinite values in the plug-in's log (NONFINITE_LOG: the plug-in replaces
# them, see resultToPixel), summed over the renders of a run. With 4.0.8, the counts of NaN output
# values were the same in every run (6 Linux runs checked), so they are not from a race; except for
# Shaded Segmentation (see its reason), their cause in the filters is not found yet. Any other
# plug-in with NaN or infinite values fails. A listed plug-in that renders without them fails with
# --subset all, so that the list never goes stale, and only gets a warning in the pr subsets, which
# run on other platforms and FFT libraries.
KNOWN_NAN = {
    'eu.gmic.MSPatchNR': '288 on Linux, 292 on macOS (288 NaN output values with 4.0.8)',
    'eu.gmic.PosterizeRelief': '6 (2 NaN output values with 4.0.8)',
    'eu.gmic.ShadedSegmentation': '115200 (3 channels of every pixel): segment_watershed finds no seed on the '
                                  'test input\'s plateaus and gives one region, whose distance to an edge is '
                                  '3.4e38, then NaN (38400 NaN output values with 4.0.8)',
    'eu.gmic.TargetColorSpot': '12 (4 NaN output values with 4.0.8)',
}
# The default of --jobs: the core count, at most 4. Each render is a hostDemo process with 2 G'MIC
# threads (OMP_NUM_THREADS=2), so at most twice as many threads as cores, which keeps the cores
# busy while a process starts, loads the plug-in and parses the standard library. A render's input
# is 160x120, and the largest results (generators of up to about 4700x4700) need less than 1 GB, so
# 4 at a time fit in a CI runner's memory (16 GB; 7 GB on macOS arm64), and the timeouts
# (DEFAULT_TIMEOUT, and TIMEOUT's longer ones) stay far above the render times. With
# --host-threads, each render has all the threads: pass --jobs 2.
DEFAULT_JOBS = min(os.cpu_count() or 2, 4)
# The default of --timeout: the time a render may take (seconds), but for TIMEOUT's plug-ins
DEFAULT_TIMEOUT = 300
# Slow plug-ins (minutes on a CI runner): their own timeout (seconds); not in the pr subset
TIMEOUT = {
    'eu.gmic.NonscapeWoods': 900,
}

# the warning of a render whose result doesn't fit the region of definition that the plug-in
# declared (#175: a size that depends on the pixels); listed, not a failure
GEOMETRY_MISMATCH = "doesn't match the output"
# the plug-in's log line (gmic_ofx.cpp, render) with the number of NaN or infinite values in
# G'MIC's result (after its alpha handling), which it replaces (resultToPixel): the output no longer
# has them
NONFINITE_LOG = re.compile(r'^openfx-gmic: .*: at frame \S+: (\d+) values of the result \(alpha applied\) are NaN '
                           r'or infinite$', re.MULTILINE)
# the end of that warning when there was no prediction (#228), and the plug-in's log lines that
# tell why: the prediction ran out of time (a slow filter), or its probe failed in G'MIC (a filter
# that fails on the probe's gradient). Listed apart: the next frames get the result's size.
GEOMETRY_UNPREDICTED = 'Its size could not be predicted'
PREDICTION_TIMED_OUT = "measuring the result's size took more than"
PREDICTION_FAILED = "the run that measures the result's size failed"
# The reason of a render whose log has PREDICTION_TIMED_OUT. Such a prediction is a full render of
# a filter whose result has a fixed size (a large generator), which can take longer than the
# plug-in's 10 s budget in an interactive host: the render is only listed in the run's NOTE line,
# since its time depends on the runner's speed and load (#375). Any other reason also warns.
TIMED_OUT = 'timed out'
ERROR_LINE = re.compile(r'\*\*\* Error|\bOfxMessageError\b|\bError\b|\berror:')
COMMERCIAL_MARKER = ' #  openfx-gmic : COMMERCIAL standard library'
FFT_COMMANDS = re.compile(r'(?<![A-Za-z0-9_])(fft|ifft|deconvolve|deconvolve_fft|convolve_fft|bandpass|watermark_fourier)(?![A-Za-z0-9_])')
# the plug-in's log lines (gmic_plugin.cpp: kPreviewFirstFailed, gmicCommand()) when the preview
# command that it runs before the main command fails, or when its status doesn't have one value
# per parameter: both are render failures
PREVIEW_FIRST_FAILED = 'run before the main command, failed'
STATUS_MISMATCH = "the preview's status has"
EVERY = 30
ID_PREFIX = 'eu.gmic.'
# the context of the sequence generators' renders (#294: the only one with a time domain)
GENERAL_CONTEXT = 'OfxImageEffectContextGeneral'


# a PFM file's header (read_pfm): its type, width, height and scale
PFM_HEADER = re.compile(rb'(P[Ff])\s+(\d+)\s+(\d+)\s+([-+0-9.eE]+)\s')
INPUT_WIDTH, INPUT_HEIGHT = 160, 120  # the size of the input image (write_input)


def write_input(path, w=INPUT_WIDTH, h=INPUT_HEIGHT):
    """Float RGB PFM, bottom row first: gradients, stripes and a red rectangle (edges)."""
    rows = []
    for y in range(h - 1, -1, -1):
        row = []
        for x in range(w):
            if 60 <= x < 100 and 40 <= y < 80:
                r, g, b = 0.9, 0.2, 0.1
            else:
                r, g = x / (w - 1), y / (h - 1)
                b = 0.5 + 0.5 * math.sin(x / 7.0) * math.cos(y / 5.0)
            row += (r, g, b)
        rows.append(struct.pack('<%df' % len(row), *row))
    with open(path, 'wb') as f:
        f.write(b'PF\n%d %d\n-1.0\n' % (w, h))
        f.write(b''.join(rows))


def read_pfm(path):
    """Returns (width, height, channels, values) of a PFM file, or None if it can't be read."""
    try:
        with open(path, 'rb') as stream:
            data = stream.read()
    except OSError:
        return None
    # one whitespace byte after the scale: the pixels may start with bytes that look like more
    header = PFM_HEADER.match(data)
    if not header:
        return None
    width, height, channels = int(header.group(2)), int(header.group(3)), 3 if header.group(1) == b'PF' else 1
    size = width * height * channels * 4
    if len(data) - header.end() < size:
        return None
    values = array.array('f')
    values.frombytes(data[header.end():header.end() + size])
    if float(header.group(4)) > 0:  # big-endian
        values.byteswap()
    return width, height, channels, values


def stdlib_text(stdlib_header):
    """The text of the G'MIC standard library in stdlib_header (gmic_stdlib_community.h)."""
    with open(stdlib_header, encoding='latin-1') as f:
        return stdlib_text_of(f.read())


def stdlib_text_of(src):
    """The text of the G'MIC standard library that a gmic_stdlib_community.h embeds.

    Args:
        src: the text of the header, decoded as Latin-1. Its data_gmic array is a CImg-serialized
            image of the library, zlib-compressed if its second line gives the compressed size,
            followed by a null byte.

    Returns:
        The library's text (str), decoded as Latin-1 (encode it as Latin-1 to get its bytes back),
        without the trailing null bytes.
    """
    body = src[src.index('data_gmic[] = {') + len('data_gmic[] = {'):]
    data = bytes(int(v) for v in re.findall(r'\d+', body[:body.index('};')]))
    nl1 = data.index(b'\n')
    nl2 = data.index(b'\n', nl1 + 1)
    m = re.search(rb'#(\d+)', data[nl1 + 1:nl2])  # CImg serialization: compressed size
    payload = data[nl2 + 1:]
    return (zlib.decompress(payload[:int(m.group(1))]) if m else payload).decode('latin-1').rstrip('\0')


def host_demo_path(host, config):
    """hostDemo's path: host itself, or read from a CMake build directory host (None if not found)."""
    host = os.path.abspath(host)
    if not os.path.isdir(host):
        return host
    for n in ('hostDemo-path.txt', 'hostDemo-path-%s.txt' % config):
        if os.path.exists(os.path.join(host, n)):
            with open(os.path.join(host, n)) as f:
                return f.read().strip()
    return None


def plugin_id(filter_name):
    """The plug-in id of a G'MIC filter, from its name in its '#@gui <name> :' line.

    The plug-in's rule (getUniqueId, Helpers/gmic_parser.cpp) on a plain name: main() warns about
    the FFT filters whose id is not a plug-in.
    """
    return ID_PREFIX + re.sub(r'[^A-Za-z0-9]', '', filter_name)


def fft_plugins(stdlib_header):
    """Ids of the filters whose command (or its _<command> helpers) uses the FFT."""
    text = stdlib_text(stdlib_header)
    defs, cur = {}, None
    for line in text.split('\n'):
        d = re.match(r'^([A-Za-z_][A-Za-z0-9_]*)\s*:(?!=)', line)
        if d and not line.startswith('#'):
            cur = d.group(1)
            defs.setdefault(cur, []).append(line[d.end():])
        elif cur and not line.startswith('#'):
            defs[cur].append(line)
    bodies = {k: '\n'.join(v) for k, v in defs.items()}
    ids = set()
    for line in text.split('\n'):
        gui = re.match(r'#@gui ([^:_][^:]*?)\s*:\s*([A-Za-z_][A-Za-z0-9_]*)', line)
        if not gui or gui.group(2) == '_none_':
            continue
        cmd = gui.group(2)
        body = bodies.get(cmd, '') + ''.join(v for k, v in bodies.items() if k.startswith('_' + cmd))
        if FFT_COMMANDS.search(body):
            ids.add(plugin_id(gui.group(1)))
    return ids


def _is_transparent_black(report, at=None):
    """Is every output of a render report (hostDemo --report) transparent black?

    Args:
        report: the parsed report.json.
        at: only the renders at this time, if given.

    Returns:
        True or False; None if at is given and no render is at that time.
    """
    renders = [r for r in (report or {}).get('renders') or [] if at is None or r.get('time') == at]
    if at is not None and not renders:
        return None
    return not any(any(v for v in ((r.get('output') or {}).get('max') or [])) for r in renders)


def _progress_problem(report):
    """The problem with the host's progress in a hostDemo report (None if there is none).

    Each progress (G'MIC's progress index) must be ended exactly once, and the last value given to
    the host must be in [0, 1].

    Args:
        report: the parsed report.json of a render (hostDemo --report).

    Returns:
        A description of the first problem found, or None.
    """
    for pr in report.get('progress', []):
        last = pr.get('lastValue')
        if pr.get('ends') != 1:
            return 'progress ended %s times instead of once' % pr.get('ends')
        if last is not None and not 0 <= last <= 1:
            return 'last progress value %s outside [0, 1]' % last
    return None


def layer_case_renders(plugin):
    """The renders of a plug-in: one per case of LAYER_CASES if it has layer inputs.

    Args:
        plugin: (id, context, input clips), as in the plug-in list.

    Returns:
        A list of (case, plugin with the connected input clips, more hostDemo arguments): the other
        layer inputs get none. The case is None for a plug-in without layer inputs. A case that
        connects the same inputs as the one before, with the same arguments (every input, for a
        plug-in with Layer -1 only), is left out.
    """
    pid, context, clips = plugin
    layers = [c for c in clips if c.startswith('Layer ')]
    if not layers:
        return [(None, plugin, [])]
    renders = []
    previous = None
    for case, connected, args in LAYER_CASES:
        n = len(layers) if connected is None else connected
        if (n, args) == previous:
            continue
        previous = (n, args)
        unconnected = []
        for c in layers[n:]:
            unconnected += ['-i', c + '=none']
        renders.append((case, (pid, context, [c for c in clips if c not in layers[n:]]), args + unconnected))
    return renders


def expected_failure(pid, case):
    """The expected failure of a render.

    Args:
        pid: the plug-in id.
        case: the case of LAYER_CASES, None for a plug-in without layer inputs.

    Returns:
        The EXPECTED_FAIL entry (error, reason) if the plug-in is expected to fail in this case,
        else None.
    """
    entry = EXPECTED_FAIL.get(pid)
    if entry is None or (len(entry) > 2 and case not in entry[2]):
        return None
    return entry[:2]


class RenderResult(typing.NamedTuple):
    """The result of render().

    Attributes:
        pid: the plug-in id.
        rc: hostDemo's exit status (negative: a signal), None if it timed out.
        problem: why the render failed, None if it rendered.
        nan: the number of NaN or infinite values in the results, alpha applied (the plug-in's log).
        seconds: the render time.
        errors: the first error lines of the log.
        log: hostDemo's output, with the plug-in's log.
        updates: the number of progress updates that the host got.
        timed_out: whether the render timed out.
        report: the parsed report.json (hostDemo --report), None if there is none.
        warning: a problem that is only a warning (render_sequence()), None if there is none.
        line_times: with render(timed_lines=True), (seconds since hostDemo started, line) for each
            line of log; else None.
    """
    pid: str
    rc: typing.Optional[int]
    problem: typing.Optional[str]
    nan: int
    seconds: float
    errors: typing.List[str]
    log: str
    updates: int
    timed_out: bool
    report: typing.Optional[dict]
    warning: typing.Optional[str] = None
    line_times: typing.Optional[typing.List[typing.Tuple[float, str]]] = None


def _run_timed(cmd, cwd, env, timeout):
    """Runs cmd as subprocess.run() with its output piped and a timeout, timing each output line.

    Only lines that the program flushes at once get their own time (the plug-in's log, on stderr);
    lines that it buffers (hostDemo's stdout on a pipe) get the time of the flush.

    Args:
        cmd: the command line.
        cwd: its working directory.
        env: its environment.
        timeout: seconds after which it is terminated (SIGTERM), then waited for at most 30 s.

    Returns:
        (rc, log, timed_out, line_times): the exit status (None if it timed out), the output,
        whether it timed out, and (seconds since the start, line) for each line.
    """
    start = time.monotonic()
    p = subprocess.Popen(cmd, cwd=cwd, env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    line_times = []

    def read():
        for line in p.stdout:
            line_times.append((time.monotonic() - start, line.decode('utf-8', 'replace').rstrip('\r\n')))

    reader = threading.Thread(target=read, daemon=True)
    reader.start()
    timed_out = False
    try:
        p.wait(timeout=timeout)
    except subprocess.TimeoutExpired:
        timed_out = True
    finally:
        if p.poll() is None:
            p.terminate()
            try:
                p.wait(timeout=30)
            except subprocess.TimeoutExpired:
                pass
        reader.join(timeout=30)
        p.stdout.close()
    log = ''.join(line + '\n' for _, line in line_times)
    return (None if timed_out else p.returncode), log, timed_out, line_times


def work_dir(work, pid, case=None):
    """The directory of the renders of plug-in pid (in a case of LAYER_CASES), in the work directory work."""
    name = pid[len(ID_PREFIX):]
    return os.path.join(work, name if case is None else name + '.' + re.sub(r'\W+', '-', case))


def _outputs_written(d):
    """True if d has report.json and every output file it lists."""
    try:
        with open(os.path.join(d, 'report.json')) as f:
            report = json.load(f)
    except (OSError, ValueError):
        return False
    files = [f for r in report.get('renders', []) for f in ((r.get('output') or {}).get('files') or [])]
    return bool(files) and all(os.path.exists(os.path.join(d, f)) for f in files)


def render_env(plugins, work):
    """The environment of a render: os.environ, with OFX_PLUGIN_PATH and HOME set.

    The home folder (Windows: USERPROFILE), where filters with an empty folder parameter write
    their files (e.g. Valeur Moyenne LCH), is in the work directory; so is G'MIC's folder
    (gmic::path_rc(): HOME's .config/gmic, without GMIC_PATH and XDG_CONFIG_HOME), except on
    Windows, where it is the runner's %APPDATA%/gmic (APPDATA is not changed).

    Args:
        plugins: the directory with GMICn.ofx.bundle.
        work: the work directory (its home is HOME and USERPROFILE).

    Returns:
        A dict of the environment variables.
    """
    home = os.path.join(work, 'home')
    env = dict(os.environ, OFX_PLUGIN_PATH=plugins, HOME=home, USERPROFILE=home)
    for var in ('GMIC_PATH', 'XDG_CONFIG_HOME'):
        env.pop(var, None)
    return env


def render(host, host_args, plugins, work, timeout, plugin, host_threads=False, frame='0', extra_env=None,
           expected_log=(), case=None, timed_lines=False):
    """Renders a plug-in at frame 0 with hostDemo, in its own directory, and checks the render.

    Args:
        host: the path of hostDemo.
        host_args: more hostDemo arguments.
        plugins: the directory with GMICn.ofx.bundle.
        work: the work directory, with input.pfm (the input of every clip) and home (HOME and
            USERPROFILE of the render).
        timeout: the timeout of the render, in seconds.
        plugin: (id, context, input clips), as in the plug-in list.
        host_threads: if True, render without OMP_NUM_THREADS (the plug-in sets G'MIC's thread
            count); else OMP_NUM_THREADS is 2 unless it is set.
        frame: the frame to render (hostDemo's --frames).
        extra_env: environment variables to set, or to remove (None), for this render only (after
            the ones that render() removes).
        expected_log: texts of log lines that the caller expects (e.g. a test of a status
            mismatch): those lines are no problem.
        case: the case of LAYER_CASES, for the directory's name (None: the plug-in's name alone).
        timed_lines: if True, the result has the time of each log line (RenderResult.line_times).

    Returns:
        A RenderResult.
    """
    pid, context, clips = plugin
    d = work_dir(work, pid, case)
    shutil.rmtree(d, ignore_errors=True)
    os.makedirs(d)
    cmd = [host] + host_args + ['--no-std-paths', '--no-cache', '--quiet', '--allow-unwritten', '--format', 'pfm',
           '-d', 'float', '-p', pid, '-c', 'general' if 'General' in context else 'filter',
           '--frames', frame, '-o', 'out',
           '--report', 'report.json']
    for c in clips:
        cmd += ['-i', c + '=file:../input.pfm']
    env = render_env(plugins, work)
    # extra_env: variables to set, or to remove (None), for this render only
    for name, value in (extra_env or {}).items():
        if value is None:
            env.pop(name, None)
        else:
            env[name] = value
    if host_threads:
        env.pop('OMP_NUM_THREADS', None)
    else:
        env['OMP_NUM_THREADS'] = os.environ.get('OMP_NUM_THREADS', '2')
    start = time.monotonic()
    timed_out = False
    line_times = None
    if timed_lines:
        rc, log, timed_out, line_times = _run_timed(cmd, d, env, timeout)
    else:
        try:
            p = subprocess.run(cmd, cwd=d, env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                               timeout=timeout)
            rc, log = p.returncode, p.stdout.decode('utf-8', 'replace')
        except subprocess.TimeoutExpired as e:
            rc, log, timed_out = None, (e.stdout or b'').decode('utf-8', 'replace'), True
    seconds = time.monotonic() - start
    # the host's output (with the plug-in's log), kept for the failures' triage
    with open(os.path.join(d, 'hostDemo.log'), 'w', encoding='utf-8') as f:
        f.write(log)
    problem, nan, updates, report = None, 0, 0, None
    if timed_out:
        problem = 'timeout after %ds' % timeout
    elif rc < 0:
        # hostDemo writes report.json after the renders and before it unloads the plug-in: a
        # crash after it and all the output files were written is a crash at exit (#213)
        when = 'at exit' if _outputs_written(d) else 'during the render'
        problem = 'crash %s (signal %d)' % (when, -rc)
    elif rc > 0:
        problem = 'exit status %d' % rc
    else:
        try:
            with open(os.path.join(d, 'report.json'), encoding='utf-8') as f:
                report = json.load(f)
            outputs = [r.get('output') for r in report.get('renders', [])]
            if not outputs or any(not o or not o.get('files') for o in outputs):
                problem = 'no output image'
            else:
                for o in outputs:
                    for name in o['files']:
                        if not os.path.exists(os.path.join(d, name)):
                            problem = 'missing output file ' + name
                    out_nan = sum(o.get('nan') or 0) if isinstance(o.get('nan'), list) else (o.get('nan') or 0)
                    if out_nan and problem is None:
                        problem = '%d NaN values in the output (the plug-in should write them as 0)' % out_nan
            updates = sum(pr.get('updates') or 0 for pr in report.get('progress', []))
            if problem is None:
                problem = _progress_problem(report)
        except (OSError, ValueError) as e:
            problem = 'no report: %s' % e
    nan = sum(int(n) for n in NONFINITE_LOG.findall(log.replace('\r', '')))
    # the log lines that the caller expects (e.g. a test of a status mismatch) are no problem
    checked = '\n'.join(l for l in log.splitlines() if not any(e in l for e in expected_log))
    if problem is None and PREVIEW_FIRST_FAILED in checked:
        problem = 'the preview command, run before the main command, failed'
    if problem is None and STATUS_MISMATCH in checked:
        problem = "the preview's status doesn't have one value per parameter"
    errors = [line for line in checked.splitlines()
              if ERROR_LINE.search(line) or PREVIEW_FIRST_FAILED in line or STATUS_MISMATCH in line][:3]
    return RenderResult(pid, rc, problem, nan, seconds, errors, log, updates, timed_out, report,
                        line_times=line_times)


def render_sequence(host, host_args, plugins, work, timeout, plugin, first, host_threads=False, case=None):
    """Renders a sequence generator (#255) at its first frame, and checks its frame range (#294).

    The first frame of the sequence must not be transparent black, in the plug-in's listed
    context and in the general context; there the time domain must start at that frame and have
    at least one frame, its last frame must not be transparent black, and the frame after it must
    be, with an empty region of interest on every input (#293), unless a measurement of the
    result's size or of the sequence's length timed out in the second run (which gives the time
    domain) or the third (#397: the length is then unknown): those two checks then give a
    warning. Three hostDemo runs (each runs the filter once): the first frame in each context,
    then the last frame and the next one. Only the last run's files stay in the plug-in's
    directory (render() empties it).

    Args:
        host: the path of hostDemo.
        host_args: more hostDemo arguments.
        plugins: the directory with GMICn.ofx.bundle.
        work: the work directory (see render()).
        timeout: the timeout of each run, in seconds.
        plugin: (id, context, input clips), as in the plug-in list.
        first: the first frame of its sequence (its "#sequence" line's default Input Frame).
        host_threads: as in render().
        case: as in render(): the case of LAYER_CASES, for the directory's name.

    Returns:
        A RenderResult: the last run's, with the checks' problem or warning, if any, and the NaN
        values, progress updates, time, error lines and log of all the runs.
    """
    pid, _, clips = plugin
    general = (pid, GENERAL_CONTEXT, clips)
    runs = []

    def result(problem, warning=None):
        return runs[-1]._replace(problem=problem, warning=warning, nan=sum(r.nan for r in runs),
                                 updates=sum(r.updates for r in runs),
                                 seconds=sum(r.seconds for r in runs),
                                 errors=[e for r in runs for e in r.errors][:3],
                                 log='\n'.join(r.log for r in runs))

    for p in (plugin, general):
        runs.append(render(host, host_args, plugins, work, timeout, p, host_threads=host_threads, frame=first,
                           case=case))
        if runs[-1].problem:
            return result('%s context: %s' % (p[1], runs[-1].problem))
        if _is_transparent_black(runs[-1].report):
            return result('%s context: the first frame of its sequence (frame %s) is transparent black'
                          % (p[1], first))
    domain = (runs[-1].report.get('timeDomain') or {}).get('range')
    if not domain or domain[0] != float(first) or domain[1] < domain[0]:
        problem = 'time domain %s, expected from frame %s, with at least one frame' % (domain, first)
        if domain and domain[1] >= domain[0] and PREDICTION_TIMED_OUT in runs[-1].log:
            # the length is unknown, so the time domain is Source's (#397)
            return result(None, problem + ', but its measurement timed out (#397)')
        return result(problem)
    last = domain[1]
    runs.append(render(host, host_args, plugins, work, timeout, general, host_threads=host_threads,
                       frame='%g,%g' % (last, last + 1), case=case))
    end = runs[-1]
    if end.problem:
        return result('frames %g and %g: %s' % (last, last + 1, end.problem))
    black_last = _is_transparent_black(end.report, last)
    black_after = _is_transparent_black(end.report, last + 1)
    after = [r for r in end.report.get('renders') or [] if r.get('time') == last + 1]
    rois = [roi for r in after for roi in (((r.get('regionsOfInterest') or {}).get('clips') or {}).values())]
    if black_last is None or black_after is None:
        problem = 'no render at frame %g or %g' % (last, last + 1)
    elif black_last:
        problem = 'the last frame of its sequence (frame %g, time domain %s) is transparent black' % (last, domain)
    elif not black_after:
        problem = 'frame %g, after its sequence (time domain %s), is not transparent black' % (last + 1, domain)
    elif not rois or any(len(roi) == 4 and roi[2] > roi[0] and roi[3] > roi[1] for roi in rois):
        problem = 'frame %g, after its sequence (time domain %s), has a region of interest (#293)' % (last + 1, domain)
    else:
        problem = None
    if (problem and black_last is False and black_after is not None
            and any(PREDICTION_TIMED_OUT in r.log for r in runs[1:])):
        # the frame after the sequence, when the length is unknown (#397)
        return result(None, problem + ', but its measurement timed out (#397)')
    return result(problem)


def main():
    """Runs the test (see the module docstring).

    Returns:
        The exit status: 0 if the test passed.
    """
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--host', required=True)
    parser.add_argument('--config', default='Release')
    parser.add_argument('--plugins', required=True)
    parser.add_argument('--list', required=True)
    parser.add_argument('--subset', choices=('pr', 'all'), default='pr')
    parser.add_argument('--stdlib')
    parser.add_argument('--jobs', type=int, default=DEFAULT_JOBS)
    parser.add_argument('--timeout', type=int, default=DEFAULT_TIMEOUT)
    parser.add_argument('--min-rendered', type=int)
    parser.add_argument('--work')
    parser.add_argument('--only')
    parser.add_argument('--host-arg', action='append', default=[])
    parser.add_argument('--host-threads', action='store_true')
    args = parser.parse_args()

    host = host_demo_path(args.host, args.config)
    if host is None:
        parser.error('no hostDemo-path.txt or hostDemo-path-%s.txt in %s (configure with GMIC_BUILD_TESTS=ON)'
                     % (args.config, os.path.abspath(args.host)))
    min_rendered = args.min_rendered if args.min_rendered is not None else (700 if args.subset == 'all' else 100)
    commercial = False
    if args.stdlib:
        with open(args.stdlib, encoding='latin-1') as f:
            commercial = any(line.startswith(COMMERCIAL_MARKER) for line in f.readlines()[:20])
    plugins_dir = os.path.abspath(args.plugins)
    work = os.path.abspath(args.work) if args.work else tempfile.mkdtemp(prefix='render_plugins.')
    os.makedirs(os.path.join(work, 'home'), exist_ok=True)
    write_input(os.path.join(work, 'input.pfm'))

    listed = {}  # id: (id, context, input clips)
    preview_first = set()  # the plug-ins that run their preview command first
    sequence_frame = {}  # id: the first frame of a sequence generator's sequence (#255)
    with open(args.list, encoding='utf-8') as lst:
        for line in lst:
            fields = line.rstrip('\r\n').split('\t')
            if fields[0] == '#previewFirst' and len(fields) > 1:
                preview_first.add(fields[1])
            elif fields[0] == '#sequence' and len(fields) > 2:
                sequence_frame[fields[1]] = fields[2]
            elif fields[0] and not fields[0].startswith('#'):
                listed[fields[0]] = (fields[0], fields[1] if len(fields) > 1 else 'filter', fields[2:])
    ids = sorted(listed)
    for pid in sorted(set(SKIP) | set(EXPECTED_FAIL) | set(TIMEOUT) | set(KNOWN_NAN)):
        if pid not in listed and not commercial:
            print('WARNING: %s is in the skip, expected-failure, timeout or NaN list, but is not a '
                  'plug-in' % pid)
    if args.only:
        selected = sorted(set(args.only.split(',')))
        missing = [p for p in selected if p not in listed]
        if missing:
            parser.error('--only: not in the plug-in list: ' + ' '.join(missing))
        min_rendered = len(selected)
    elif args.subset == 'all':
        selected = ids
    else:
        if not args.stdlib:
            parser.error('--subset pr needs --stdlib')
        fft = fft_plugins(args.stdlib)
        for pid in sorted(fft - set(listed)):
            if not commercial:
                print('WARNING: %s uses the FFT, but is not a plug-in (a hidden filter, or another id '
                      'rule than the plug-in\'s?)' % pid)
        fft &= set(ids)
        multi = {p for p in ids if any(c.startswith('Layer ') for c in listed[p][2])}
        every = set(ids[::EVERY])
        first = preview_first & set(ids)
        sequences = set(sequence_frame) & set(ids)
        # (the slow ones: --subset all only)
        selected = sorted((fft | first | multi | sequences | every) - set(TIMEOUT))
        print('subset: %d plug-ins (%d using the FFT, %d running their preview command first, '
              '%d multi-layer, %d sequence generators, every %dth of %d)'
              % (len(selected), len(fft), len(first), len(multi), len(sequences), EVERY, len(ids)))
    todo = [listed[p] for p in selected if args.only or p not in SKIP]
    skipped = len(selected) - len(todo)
    # (#287) the renders: one per case of LAYER_CASES for the plug-ins with layer inputs
    renders = [r for plugin in todo for r in layer_case_renders(plugin)]
    print('rendering %d plug-ins (%d skipped), %d renders, %d at a time, in %s'
          % (len(todo), skipped, len(renders), args.jobs, work))
    sys.stdout.flush()

    start = time.time()
    fails, xfails, xpasses, nans, times, mismatches, unpredicted = [], [], [], [], [], [], []
    warned = []  # the renders whose check only gave a warning (render_sequence(), #397)
    rendered_ids = set()
    nan_ids = set()
    progressed = set()  # plug-ins that updated the host's progress
    with concurrent.futures.ThreadPoolExecutor(args.jobs) as ex:
        def run(item):
            case, plugin, case_args = item
            timeout = TIMEOUT.get(plugin[0], args.timeout)
            if plugin[0] in sequence_frame:
                return case, render_sequence(host, args.host_arg + case_args, plugins_dir, work, timeout, plugin,
                                             sequence_frame[plugin[0]], host_threads=args.host_threads, case=case)
            return case, render(host, args.host_arg + case_args, plugins_dir, work, timeout, plugin,
                                host_threads=args.host_threads, case=case)

        for case, result in ex.map(run, renders):
            pid, problem = result.pid, result.problem
            name = pid if case is None else '%s (%s)' % (pid, case)
            times.append((result.seconds, name))
            if len(times) % 25 == 0:
                print('... %d/%d (%.0fs)' % (len(times), len(renders), time.time() - start))
                sys.stdout.flush()
            expected_fail = expected_failure(pid, case)
            if problem and expected_fail:
                expected, reason = expected_fail
                # only an error exit with the documented G'MIC error: not a crash or a timeout
                if result.rc is not None and result.rc > 0 and expected in result.log:
                    xfails.append(name)
                    continue
                problem = 'expected to fail with "%s" (%s), but: %s' % (expected, reason, problem)
            if problem:
                fails.append(name)
                print('FAIL %s: %s' % (name, problem))
                for e in result.errors:
                    print('    ' + e)
                continue
            rendered_ids.add(pid)
            if result.updates:
                progressed.add(pid)
            if result.warning:
                warned.append(name)
                print('WARNING: %s: %s' % (name, result.warning))
            if expected_fail:
                xpasses.append(name)
                print('XPASS %s: rendered, remove it from EXPECTED_FAIL (%s)' % (name, expected_fail[1]))
            if result.nan:
                nans.append((pid, name, result.nan))
                nan_ids.add(pid)
            if GEOMETRY_UNPREDICTED in result.log:
                if PREDICTION_TIMED_OUT in result.log:
                    why = TIMED_OUT
                elif PREDICTION_FAILED in result.log:
                    why = 'failed'
                else:
                    why = 'see its log'
                unpredicted.append((pid, name, why))
            elif GEOMETRY_MISMATCH in result.log:
                mismatches.append(name)
    rendered = len(rendered_ids)
    stale_nans = sorted((set(KNOWN_NAN) & rendered_ids) - nan_ids)
    print('%d plug-ins in %.0fs (%d renders): %d rendered, %d failed renders, %d expected failures, %d skipped' % (
        len(todo), time.time() - start, len(renders), rendered, len(fails), len(xfails), skipped))
    print('%d reported progress' % len(progressed))
    print('slowest: ' + ', '.join('%s %.0fs' % (p[len(ID_PREFIX):], t) for t, p in sorted(times)[-5:]))
    new_nans = [name for pid, name, _ in nans if pid not in KNOWN_NAN]
    for pid, name, nan in nans:
        if pid in KNOWN_NAN:
            print('WARNING: %s: %d NaN or infinite values in the result, alpha applied (KNOWN_NAN: %s)'
                  % (name, nan, KNOWN_NAN[pid]))
        else:
            print('FAIL %s: %d NaN or infinite values in the result, alpha applied' % (name, nan))
    if unpredicted:
        print('NOTE: %d renders whose result\'s size was not predicted (#228: the first frame keeps Source\'s '
              'size, cropped or padded; the next renders with the same settings get the result\'s): %s'
              % (len(unpredicted), ' '.join('%s (%s)' % (name, why) for _, name, why in sorted(unpredicted))))
    for pid, name, why in sorted(unpredicted):
        if why != TIMED_OUT:
            print('WARNING: %s: its result\'s size was not predicted (%s)' % (name, why))
    if warned:
        print('WARNING: %d sequence checks only warned (a measurement timed out, #397): %s'
              % (len(warned), ' '.join(sorted(warned))))
    if mismatches:
        print('WARNING: %d renders whose result does not match their region of definition (#175, '
              'cropped or padded): %s' % (len(mismatches), ' '.join(sorted(mismatches))))
    status = 0
    if fails:
        print('FAIL: %d renders failed: %s (logs and images in %s)' % (len(fails), ', '.join(fails), work))
        status = 1
    if xpasses:
        print('FAIL: %d expected failures rendered (XPASS), remove them from EXPECTED_FAIL: %s' % (
            len(xpasses), ', '.join(xpasses)))
        status = 1
    if new_nans:
        print('FAIL: %d plug-ins have NaN or infinite values in their result, fix them or add them to '
              'KNOWN_NAN: %s' % (len(new_nans), ', '.join(new_nans)))
        status = 1
    if stale_nans and args.subset == 'all':
        print('FAIL: %d plug-ins of KNOWN_NAN rendered without NaN or infinite values, remove them from '
              'KNOWN_NAN: %s' % (len(stale_nans), ' '.join(stale_nans)))
        status = 1
    elif stale_nans:
        print('WARNING: %d plug-ins of KNOWN_NAN rendered without NaN or infinite values here (the list is '
              'checked with --subset all): %s' % (len(stale_nans), ' '.join(stale_nans)))
    if rendered < min_rendered:
        print('FAIL: only %d plug-ins rendered, fewer than %d (--min-rendered)' % (rendered, min_rendered))
        status = 1
    return status


if __name__ == '__main__':
    sys.exit(main())
