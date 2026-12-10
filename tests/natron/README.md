# Natron tests

Tests of the plug-in in Natron, for what openfx's hostDemo can't test (#233). The tests of a
contract are in `functional/`, those of one past bug in `regression/`; a test's user filter file
(`.gmic`) and faves file (`.json`) are next to it.

- `functional/test_gmic_point_*.py`: the point handles of the viewer (#176, #223), run with
  `Natron --test` (synthetic pen and key events, pixels read in the viewer): their colours, a drag
  (rendered during it), undo, a drop on the default value, a press off the handle's centre and a
  click without a drag (the centre goes under the pen, as G'MIC-Qt's keypoints), removable points,
  and a sequence generator's points at its Input Frame (on a user filter file:
  `test_gmic_point_input_frame.gmic`).
- `functional/headless_gmic_status_visibility.py`: the parameter visibilities and values that a
  preview command's status sets after an edit (#173, #224), run with `NatronRenderer -t`, on the
  filter of `headless_gmic_status_visibility.gmic` (given to the test as its user filter file).
- `functional/headless_gmic_faves.py`: G'MIC-Qt's faves in the Fave choice (#185): the options that
  each new node reads again (Natron's dynamic choices), a pick's values and its reset, the
  visibilities of the status run after it; with `headless_gmic_faves.gmic` as its user filter file
  and `headless_gmic_faves.json` as its faves file (`gmic_qt_faves.json`).
- `regression/headless_gmic_frame_cache.py`: Output Layer "Frame" keeps the results of the layer
  inputs at their place (#319): a layer moved between two frames, its pixels the same, makes the
  filter run again; on the filter of `headless_gmic_frame_cache.gmic`, rendered through a DiskCache
  node.

`gmictest.py` has the helpers of the GUI tests. They also use Natron's `Tests/gui/natrontest.py` and
`natronheadless.py` (see Natron's `Documentation/source/devel/guitesting.rst`), which `run_tests.sh`
fetches at the Natron commit under test, `NATRON_COMMIT`.

## Running

```sh
NATRON_BIN_DIR=/path/to/natron GMIC_PLUGIN_DIR=/path/to/OFX/Plugins NATRON_TEST_PLUGINS=/path/to/openfx-misc \
  NATRON_COMMIT=<Natron commit> tests/natron/run_tests.sh [test.py ...]
```

- `NATRON_BIN_DIR`: the directory of the `Natron` and `NatronRenderer` launchers, e.g. the extracted
  `Natron-RB-2.6-Linux-x86_64.tar.xz` of Natron's `natron_testing` pre-release, or a Natron build
  with symbolic links to them.
- `GMIC_PLUGIN_DIR`: the directory holding the `GMICn.ofx.bundle` under test.
- `NATRON_TEST_PLUGINS`: plug-in directories (colon-separated) with a generator for the tests' source,
  openfx-misc's Constant (preferred, as in CI) or Natron's test generator (`Tests/OfxTestPlugin`);
  without one, the tests are skipped. Natron gets only these and `GMIC_PLUGIN_DIR` on its
  `OFX_PLUGIN_PATH` (yours is ignored). It runs with its default settings (not yours),
  `--setting useStdOFXPluginsLocation=False` (its "Enable default OpenFX plugins location"
  preference off), so that it skips the plug-ins of the default OpenFX locations
  (`/usr/OFX/Plugins`, `/Library/OFX/Plugins`, `Common Files\OFX\Plugins`, and `/usr/OFX/Natron`,
  `/usr/OFX/Nuke` and their equivalents), and `--setting useBundledPlugins=False` (its "Use bundled
  plug-ins" preference off), so that it skips the plug-ins bundled with it (its
  `Plugins/OFX/Natron`, with the G'MIC plug-in of a Natron release): an openfx-misc installed or
  bundled there is not used, give its directory here. The script fails if another
  `GMICn.ofx.bundle` could be loaded instead of the one under test, in these directories.
- `NATRON_TEST_WRAPPER`: a command to run Natron and NatronRenderer with (e.g. a debugger script).
- `NATRON_TESTS_NO_SKIP=1`: a skipped test is a failure (CI sets it).
- `OUT` (default `./natron-tests`): one directory per test, with its log (`log.txt`), screenshots and
  user filter file; Natron's caches go there too.

Each test prints PASS, FAIL or SKIP. The GUI tests need a display with OpenGL: on Linux, run
`run_tests.sh` under `xvfb-run -a -s "-screen 0 1920x1200x24"` (Mesa llvmpipe works). Without
`NatronRenderer`, the script exits with status 77 (skipped); without a display, the GUI tests are
skipped. A missing G'MIC plug-in fails the tests.

CI runs them weekly and on demand (`gh workflow run ci.yml -f only=natron`), in the `natron` job of
`.github/workflows/ci.yml`, with a Natron built from the head of RB-2.6 and `NATRON_TESTS_NO_SKIP=1`.

## Writing tests

- `gmictest.make_source()` sets a 960x540 project format (`gmictest.FORMAT`): G'MIC's renders, and the
  plug-in's measure of a result's size (which gives up after 10 s and keeps Source's size), stay quick
  on a CI runner. Offsets in the tests are in its canvas units.
- The pen events have integer widget coordinates: for an exact pen motion, press and release on
  widget pixels (`gmictest.nearest_widget_pixel`), as `test_gmic_point_click.py` does; for a
  drop exactly on a given value, also set the viewer's zoom to 1 and centre it on the target
  (`setCenter`), as `test_gmic_point_drop_on_default.py` does.
- `Double2DParam.getDefaultValue()` returns normalised values for the point parameters: compare with
  canvas coordinates computed from the project's format.
- To write an image, select WritePFM (`fr.inria.openfx.WritePFM`) rather than a Write node: for
  `.pfm`, Write picks WriteOIIO, which rotates the rows of PFM images over about 64 MiB
  (https://github.com/NatronGitHub/openfx-io/issues/476). Or keep the outputs small.
