#!/usr/bin/env python3
"""Render the filters of a user filter file (cases/*.gmic) and check their output (#168).

The filter file is the files of cases/, joined in the order of their names: each holds the filters
of one area, which the checks below render (results, _persistent, status, ...).

The file is installed as ~/.config/gmic/gmic_ofx.gmic in a temporary HOME, or with --update-file
as G'MIC's filter update file (update410.gmic for GMICVER 4.1.0 in gmic_sources.txt, read with
OFX_GMIC_UPDATE_FILE=1, #180), which replaces the built-in filters, or with --user-source as the
user source ~/.gmic, whose filters and commands come after the built-in ones (#206). Its filters
call a command that the file defines ("Unknown command" before #168), a built-in command, and a
built-in command that the file replaces: each output must be the uniform color that the filter
fills it with. User File Persistent and User File Persistent Store need the _persistent variable (a
string, or an image from 'store') and the status that their preview command sets (#206): their
outputs show that the plug-in ran the preview command first, and gave both to the main
command. User File Run Variables fills it with what the plug-in gives G'MIC on every run, as
G'MIC-Qt ($_host, $_input_layers, $_output_mode, the input's layer name), and User File Five
Channels returns 5 channels, which must fail the render (#206). User File Depth's result has a
depth of three red slices: the output must be the first slice, red and opaque, as in G'MIC-Qt.
User File Input Channels fills its output with 50 per channel of Source that it gets: 3 on an input
that hostDemo says is opaque (#opaque, or RGB), as G'MIC-Qt gets a layer without alpha; 4 on the
test's input (unpremultiplied) and on a premultiplied one; 3 with Ignore Alpha on. On an opaque
Source, its output must be declared opaque, but not User File Add Alpha's, whose result has an
alpha, nor User File Opaque Crop's, a smaller RGB result, which leaves the rest transparent. User
File Keep gives its input back: on an image with alpha 0.5 that hostDemo says is opaque, the output
must be opaque; unpremultiplied, it keeps the alpha.
User File Empty File fills its output with 50 per argument: its empty File, the last parameter, is
none for G'MIC, as in G'MIC-Qt (1), and a file name is one (2).
User File Button and User File Status Visibility have push buttons (#174): renders get 0 for
them, and a press (hostDemo's -s <button>, an instance changed action) runs the preview command
once with 1, whose status sets parameter values, which the report's params then show, also as a
key of an animated parameter.
User File Press Place's press must give the pos(x,y) and size of Layer -1, smaller than Source
and elsewhere, on the press's image: as it is, and on a large Source scaled down with Source, as
G'MIC-Qt's preview image (#313).
User File Status Edit sets a status after each edit (hostDemo's -s name=value, #173): the plug-in
runs the preview command at the end of the edit, and sets the values and, with
OFX_GMIC_TEST_STATUS_VISIBILITY=1 (as on Natron), the secret and enabled flags that it gives.
User File Status Keep gives the empty value "{}" for every parameter but one, which must keep its
value whatever its type, also with a visibility ("{}_0", "{}_1", #231), after edits and in a
render, which runs its preview command first. User File Status Text's status gives its texts
escape sequences (\\n, \\t...), which a text() decodes and a file(), folder() or value() keeps,
as G'MIC-Qt (#254).
User File Status Color's status gives its colors values that G'MIC-Qt ignores (a channel that is
not an integer): they must keep theirs; a fourth value is ignored for a color without alpha, and
a color with alpha that gets 3 values is clamped to 0..255 and opaque.
User File Layer Stack gets Source and its 15 layer inputs (#187), each a solid color: its output
shows how many images it got, and whether they came in order; with Layer -9 unconnected, it gets
the first 9 only. User File Layer Pair, the same filter with G'MIC-Qt's input mode "+" (Active and
below), must have Layer -1 only, and get Source and Layer -1, as G'MIC-Qt's active layer and the one
below it (#336; 4 layer inputs before). With --ofxh (openfx's HostSupport Python
bindings), User File Layer Status, whose status counts the images it gets, must run its status
after a user connects or disconnects a layer input that it gets, as after a change of Source
(#304): hostDemo can't change a clip, clip_changes_host.py does.
User File Persistent Count counts its renders in _persistent, which the plug-in keeps per node, as
G'MIC-Qt keeps it for its filter: rendered at frames 0, 1 and 2 in one hostDemo run, its outputs
must count 1, 2, 3... (one per render, each view of a frame too), but start again at each render
of an input that changes with the time (G'MIC-Qt's is for one image). User File Persistent Status's
preview fails if it gets the _persistent of an earlier run without the value that the run's status
gave its parameter, which a render can't set: its renders at frames 0 to 2 must succeed (green).
With --ofxh, two instances in one process (clip_changes_host.py) must count their own renders; a
failed render must leave the count, the press of a button must add to it (but not on a Source larger
than the press's preview image, a smaller copy), and a change of Inputs or a fave picked must start
it again, as G'MIC-Qt empties _persistent when its input mode changes or a fave is selected.
With --ofxh, the press of User File Full Image Press's button, whose preview is of the full image
("*"), must run its preview on a large Source at full size, as G'MIC-Qt does, not on its 512-pixel
preview image, and the next render must start with the _persistent that the press left.
With --ofxh, User File Persistent Size keeps Kilobytes in _persistent, with a 1 MB budget
(OFX_GMIC_FRAME_CACHE_MB): the values that the plug-in counts (its OFX_GMIC_TEST_PERSISTENT_LOG
lines) must be those of the nodes, over the budget the least recently used must go, as a reset, a
value larger than the budget must not be kept, a failed render must leave the value, a change of
Inputs or a node destroyed must free it, and none may be counted once the nodes are destroyed (not
checked: an aborted render, Natron's render clones, the purge of the caches, which ofxh can't make).
User File Layer Place shows where Layer -1, smaller than Source and elsewhere, is relative to
Source: the same with Resize Mode Dynamic, Downsample 1/2 and Downsample 1/4, which divide each
input's size and position by N (#310). User File Layer Fill's Layer -1 output, that layer at its
place, must have the same pixels with Downsample 1/2, which scales each result and its position
back by 2, as with Fixed (Inplace) (#318). User File Larger must render with Downsample 1/16 on
Sources fewer than 16 pixels high or wide, which the filter gets at least 1 pixel high and wide
(#311).
The file also defines a command that the plug-in hot-fixes, which must be kept, with a note. Its
User File Cpus filter fills its output with G'MIC's $_cpus, rendered without OMP_NUM_THREADS so
that the plug-in sets it (#188): the value, printed, must be the number of CPUs (hostDemo runs one
render, whose fair share is all the hardware threads). This shows that the count reaches G'MIC,
not that the plug-in's prefix is applied: the value is also G'MIC's own default.

The result-size checks (#175) run only with the user filter file (not with --update-file or
--user-source: they don't depend on where the file comes from). hostDemo reports multi-resolution
support. With OFX_GMIC_MULTIRES=0 (a test aid of the plug-in: it then acts as on a host without
it), User File Larger (Resize Mode Dynamic) and User File Smaller (Fixed) must be resized to
Source's size, as before #175, with no warning. The other checks render on hostDemo as it is,
where the plug-in predicts the result's size, as on Natron. With Resize Mode Dynamic, the default,
User File Larger, User File Smaller, User File Taller, User File Layer Name, User File Copy and
User File Shifted must output the result's size, and the region of definition its size and
position: Shifted's pos(10,20) from Source's top-left corner, the others (no layout: no pos,
G'MIC's default pos(0,0), or a "+" copy's name) at Source's bottom-left corner (#238; Taller,
twice Source's height, must have its top half red at the top); with Fixed (Inplace), Source's
size and region of definition, with the same placement cropped or padded (Taller: green), and so
with Downsample 1/2 (#318: not stretched to Source). No render may warn that
the result doesn't match the output, except User File Content Size, whose size depends on the
pixels. User File Larger and User File Shifted are also rendered at render scale 0.5: the output
is half the scale-1 output; Larger's canonical region of definition is the scale-1 one, and
Shifted's pos(10,20), in pixels of the image G'MIC gets, moves it twice as far in canonical
coordinates. On a 1800x1080-pixel Source: rotations (User File Rotate) and sizes in percent that
are no exact fractions (User File Percent) must be predicted within the plug-in's 1-pixel
margin; Larger, Smaller and Shifted must be exact, with no margin; and User File Frame Max
(percent of max(w,h)), User File Area Size (sqrt(W*H)) and User File Product (W*H/1024) must be
confirmed at full size, exactly, all without a warning; User File Probe Generator (2 s on every
probe) must be measured at full size after two small probes, within the 10 s budget (#228).
User File Frames and User File Pos Names, layouts, rendered with Output Layer "Frame", must be
placed the same, with no warning, when G'MIC keeps only the frame's result (over the plug-in's
limit, which the plug-in logs: OFX_GMIC_FRAME_CACHE_MB=0, and 1 MB on a 1920x1080 Source, where
only the render at full size is over it) as when it keeps them all (#253, #267). Pos Names'
results have names with odd pos() (blanks, signs, separators, bounds, a missing ')', past 255
characters): G'MIC, which reads them over the limit, must read them as the plug-in does.
User File Sequence, in a Sequences folder, is a sequence generator (#255), rendered over several
frames in one hostDemo run, in the general context: the time domain must be its sequence (Input
Frame + Output Offset, for its Frames results), every render must need Source at the Input Frame
only, and output frame k of the sequence, transparent black before and after it, where it must
need no region of Source (#293); the filter must run on the input once (the other frames come
from the kept results), or, with its results not kept (OFX_GMIC_FRAME_CACHE_MB=0), once per frame
of the sequence (not after its end, whose length the time domain measured, #293).
User File Sequence Files saves its frames into its Output Folder (#291): rendered on a large
Source, the folder must hold only the render's frames, at the output's size, and its Last Frame
file (#314), not those of the plug-in's length run and size probes, which write into temporary
copies of the folders and remove them (nothing at frame 0, before the sequence); the
press of User File Folder Export's button must export into its Folder. User File Folder Size,
rendered on a large Source, sizes its result from an image in its Folder and saves its input
there: the size probes must read the image (the output has its size, without a warning), and
the folder must hold only the image and the render's file.
User File Status Folders' status gives its folder() and fileout() back, and reads its file: after
edits, on hostDemo and (with --ofxh) on clip_changes_host.py, they must keep the user's values and
the runs for the status must have read the user's file (only the probes get temporary copies), and
the render's main command, after its preview command, must get the user's folder and file. With
--stdlib, the press of Premade Palette's Export Palette, whose status also gives its Output
Location back, must export into that folder.
With OFX_GMIC_TEMPORAL_ACCESS=0 (a test aid of the plug-in: it then acts as on a host without
temporal clip access, #292), a render of User File Sequence must fail, with an error on the node,
or in the log on hostDemo --ofx11, which refuses persistent messages, and without the work for
it (#302): the time domain must be Source's (no length run) and the region of interest of Source
empty; User File Layer Stack, with a time offset on Layer -1, must need that layer at the frame
rendered, with a warning on the node; without it, the same Layer Stack render must need Layer -1
at its offset, without the warning. With Frames animated (3 at Input Frame, 2 and 1 at frames 2
and 3), User File Sequence must run with the parameters at Input Frame (frames 2 and 3 of its 3
results).
User File Slow is slower than the plug-in's 10 s prediction budget: rendered at frames 0 and 1,
its prediction must time out once, the second query must not try again, and both outputs have Source's size (about 35 s).
User File Probe Fails fails on the plug-in's probes, User File Probe Slow is slow (11 s) only on
them, and both double the test's input (#228): rendered at frames 0 and 1 (two views each), the
first render must keep Source's size, cropped, with the warning that the size could not be
predicted, and the others must get twice Source's size, which the first render found, without a
warning (about 15 s). With its Size Prediction Limit at 20 s, User File Probe Slow must be
predicted: twice Source's size from the first render, without a timeout or a warning (about 12 s).
On an input that hostDemo says is opaque, User File Probe Slow must time out once: the run that
finds whether the output is opaque is the size prediction's first probe (about 12 s).

User File Larger and User File Smaller are also rendered on hostDemo --ofx11 (#259), a host that
has no multi-resolution itself: it pads Source to its project frame and forces the output's
size and region of definition to it. The plug-in's part is a uniform output (its result resized
to the frame) and no note of a refined or confirmed prediction. That profile refuses persistent
messages: the plug-in logs its render warnings instead (#274). User File Merge Fails's warning
must be logged there, and not on hostDemo, which shows it on the node.

With --stdlib, the same filters are then rendered with a copy of the whole built-in standard
library before them in the file, as in a user's copied gmic_stdlib.gmic: the outputs must be the
same, without another hot-fix note or a warning (a copy of the built-in commands still gets the
hot fixes), and the render times with both files are printed (G'MIC parses the file on every
render).

User File Render Scale, whose preview factor ends with "+", is rendered at render scales 1 and 0.5
(#179), on an input that hostDemo makes in canonical coordinates. At 0.5, the output must be half
the size of the scale-1 output, with the same region of definition, and G'MIC must get the same
percentages for a point (the plug-in converts it with the render scale) and a preview area of the
image's size. This checks the scaled render, not the rule that picks the filters that accept a
render scale: hostDemo is not Natron, and the plug-in accepts every render scale there. It is
also rendered with its default point on hostDemo --no-normalised-defaults, a host without
kOfxParamPropDefaultCoordinateSystem that gives the normalised default as is, as DaVinci Resolve
(#221): the plug-in must convert it with the project size, so that the point and the output are
those of a host that converts it (hostDemo by default); also after the user sets the raw default
again (hostDemo's -s Spot=0.5,0.5, as a Reset on that host).

User File Labels has HTML entities in a parameter's name and in its choice options: hostDemo's
description must show their plain text as the labels and options, as G'MIC-Qt, and keep the name
as written, which saved projects use. User File Many Parameters has 300 parameters, more than the
plug-in had room for before: hostDemo's description must have them all, and the render gets the
last ones.

User File Randomize has "~" parameters of each type: it must have a Randomize push button, which
User File Button, without any, must not have. A press of it (hostDemo's -s RandomizeParameters)
must give each of them a value in its range, as G'MIC-Qt's randomize button (a color's alpha in
164..255, a point within Source, a text of 5 to 30 letters, digits and spaces), keep Kept, which
has no "~", and, pressed at frame 5, give an animated parameter a key there.
User File Randomized's status gives Randomized G'MIC-Qt's $_randomized: it must be 1 after a press
of Randomize, and 0 after an edit, also after a press then an edit, and in renders.

With the user file only (it is in G'MIC's folder), G'MIC-Qt's faves (#185). A faves file
(gmic_qt_faves.json, FAVES) gives User File Faves, User File Faves Twin (the same commands) and User
File Own Command (a fave of an older name) their faves, written with a byte-order mark: hostDemo's
description must list them in the Fave parameter, one per name and commands (the last one), sorted
by name, each on one line, as G'MIC-Qt's rich text (control characters, markup and a leading "!"
removed), and an option of its own (a fave named "-" gets a number, as G'MIC-Qt numbers a fave
whose name is taken), at the top of the panel, hidden for a filter without faves (User File
Override); picking one (-s Fave=<name>) must set the parameters (a point within Source, an empty
text; a color with a channel that is not an integer keeps its value) and the output, and the
choice goes back to "-".
A fave that doesn't have one value per argument, and one whose commands are those of two filters,
neither of its name, must be left out, with a log line.
Then GMIC_PATH moves G'MIC's folder (#206): the filters of $GMIC_PATH/gmic_ofx.gmic and of the user
source $GMIC_PATH/.gmic must render, with a command that ~/.gmic, read after it, replaces, and the
user file in ~/.config/gmic must not be read.
With GMIC_PATH the home folder followed by a separator, or by a separator and ".", ~/.gmic must
be read once (#308): its filter User Gmic Path Home renders, and has no duplicate plug-in.

usage: user_filters_test.py --host <hostDemo, or the CMake build directory> [--config <config>]
                            --plugins <dir with GMIC.ofx.bundle>
                            [--stdlib <gmic_stdlib_community.h>] [--runs N] [--work <dir>]
                            [--update-file | --user-source]
"""
import argparse
import collections
import glob
import json
import math
import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.dont_write_bytecode = True  # no __pycache__ for render_plugins in the checkout
sys.path.insert(0, os.path.join(HERE, '..'))  # tests/functional, the render test's directory
import render_plugins  # pylint: disable=wrong-import-position

TOP = os.path.join(HERE, '..', '..', '..')  # the top-level directory of the repository
CONTEXT = 'OfxImageEffectContextFilter'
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
    # the main command's result, with the preview's _persistent (red) and status (green, blue;
    # #206), and with an image stored in _persistent
    'eu.gmic.UserFilePersistent': (0.75, 0.5, 0.3),
    'eu.gmic.UserFilePersistentStore': (0.25, 0.5, 0.75),
    'eu.gmic.UserFileRunVariables': (1.0, 10 / 255.0, 1.0),
    # without a press: the parameters' defaults, and 0 for the push button (green; #174)
    'eu.gmic.UserFileButton': (0.25, 0.0, 0.1),
    'eu.gmic.UserFileStatusVisibility': (0.2, 0.0, 0.0),
    # without an edit, no status run: the defaults (#173)
    'eu.gmic.UserFileStatusEdit': (0.2, 0.0, 0.3),
    'eu.gmic.UserFileStatusDown': (0.5, 0.0, 0.1),
    'eu.gmic.UserFileStatusVariable': (0.1, 0.0, 0.0),
    'eu.gmic.UserFileStatusExpression': (0.1, 0.0, 0.0),
    'eu.gmic.UserFileStatusMainOnly': (0.1, 0.0, 0.0),
    # (#231) the preview's status, which the render runs first, gives Steps 7 and keeps Flag on
    'eu.gmic.UserFileStatusKeep': (0.25, 1.0, 0.7),
    'eu.gmic.UserFilePressSize': (0.0, 0.0, 1.0),
    # Output Layer Merged, the default (#207): the red layer at 50% over the blue one
    'eu.gmic.UserFileLayers': (0.5, 0.0, 0.5),
    # without a fave picked: the defaults (#185)
    'eu.gmic.UserFileFaves': (0.1, 0.0, 0.1),
    'eu.gmic.UserFileFavesTwin': (0.1, 0.0, 0.1),
    'eu.gmic.UserFileLabels': (0.5, 0.5, 0.0),
    # Kept, also after a press of Randomize
    'eu.gmic.UserFileRandomize': (0.0, 0.5, 0.0),
    # without an edit, no status run: Randomized's default, and the render's _randomized (0)
    'eu.gmic.UserFileRandomized': (0.0, 0.5, 0.0),
    # its last three parameters (of 300)
    'eu.gmic.UserFileManyParameters': (64 / 255.0, 128 / 255.0, 192 / 255.0),
}
TOLERANCE = 1e-4
DEFINED_BY = ' is defined by '  # the note of a kept definition of a hot-fixed command
# (#175) the cases of check_geometry(): plug-in id, hostDemo arguments (a Source input that
# doesn't start at 0,0: OFFSET_SOURCE), the expected output size relative to Source's and its
# position: the pos(x,y) of a result of a layout run (some result with a non-zero pos: pixels
# from Source's top-left corner, y down), or AT_SOURCE_BOTTOM, Source's bottom-left corner, for
# the results of other runs (#238), the RGBA value of every output pixel (Padded(color): the
# result's color in part of the output, transparent black elsewhere, both checked through the
# minimum and maximum; SPLIT: the top half of the output red, the bottom half green, checked in
# the output file), and whether the render must warn that the result doesn't match the output.
# With Resize Mode Fixed, the output is Source's rectangle, with Dynamic's placement (#238).
OFFSET_SOURCE = ['-i', 'Source=file:../input.pfm@20,10']
AT_SOURCE_BOTTOM = 'at Source bottom'
Padded = collections.namedtuple('Padded', ['color'])
SPLIT = 'split'
# (each case: plug-in id, hostDemo arguments, the output's size and pos as above, its color, whether
# the render warns, how the size is found: EXACT, with no note (exact fractions; the test's small
# Source is probed at its own size), CONFIRMED by a probe at full size after a failed fit, or
# NO_PROBE (Fixed, Downsample), the frame, and optionally the render's environment variables and a
# text that its log must have)
GeometryCase = collections.namedtuple('GeometryCase', ['pid', 'args', 'geometry', 'color', 'warns', 'path',
                                                       'frame', 'env', 'note'], defaults=(None, None))
EXACT, CONFIRMED, NO_PROBE = 'exact', 'confirmed', 'no probe'
# a Source made by hostDemo, 1920x1080 canonical, 1800x1080 pixels (hostDemo's pixel aspect ratio is
# 16/15); the tests take the pixels from the report
LARGE_SOURCE = (1920, 1080)
LARGE_SOURCE_ARGS = ['-i', 'Source=rod:0,0,%d,%d' % LARGE_SOURCE]
# Output Layer "Frame", at Log Verbosity Level 1, for FRAME_SELECTED_NOTE
FRAME_ARGS = ['-s', 'Output Layer=11']
FRAME_VERBOSE_ARGS = FRAME_ARGS + ['-s', 'Log Verbosity=1']
# (#253, #267) over the plug-in's limit, G'MIC keeps only the frame's result, which the plug-in logs
# at Log Verbosity Level 1. OVER_LIMIT: no cache, the probes and the render are over it;
# OVER_AT_FULL_SIZE, on the large Source: the probes (at most 256 pixels wide) are under 1 MB, the
# render at full size is over it. The result must land where it does with all the results kept.
OVER_LIMIT = {'OFX_GMIC_FRAME_CACHE_MB': '0'}
OVER_AT_FULL_SIZE = {'OFX_GMIC_FRAME_CACHE_MB': '1'}
FRAME_SELECTED_NOTE = "G'MIC kept only this frame's result"
FRAMES_PLUGIN = 'eu.gmic.UserFileFrames'
MAGENTA = (1.0, 0.0, 1.0, 1.0)
# User File Pos Names: the pos that the plug-in reads (imagePosOf) in each result's name, in the
# filter's order (cases/05-result-geometry.gmic), as in GEOMETRY_CASES; the results are a layout, so a name
# without a valid pos is at Source's top-left corner (0, 0)
POS_NAMES_PLUGIN = 'eu.gmic.UserFilePosNames'
POS_NAMES = [
    (-3, 4),  # 'pos( -3;+4)': strtol skips the blank, takes a sign, any one character between
    (3, 4),  # 'pos(3, 4)'
    (0, 0),  # 'pos(3,4': no ')'
    (0, 0),  # 'pos(1000001,1)': out of bounds
    (1000000, -1000000),  # the bounds
    (0, 0),  # 'pos(+,1)': no digits
    (1, 2),  # 'x pos(1,2) pos(7,8)': the first one
    (0, -7),  # 'pos(-0,-7)'
    (0, 0),  # 'pos(5)'
    (0, 0),  # 'pos(5,)'
    (0, 0),  # 'pos(5,6 )': a blank before ')'
    (2, 3),  # 'pos(<tab>2x3)'
    (9, 9),  # 240 characters, then 'pos(9,9)'
    (0, 0),  # 250 characters, then 'pos(9,9)': past the 255 characters that the plug-in gets
    (6, 7),  # 'x,{pos(6,7)}'
    (0, 0),  # 'pos(6,{7)'
    (0, 0),  # 'pos(0,0)'
]
GEOMETRY_CASES = [
    ('eu.gmic.UserFileLarger', [], (2.0, 1.5, AT_SOURCE_BOTTOM), (1.0, 0.0, 0.0, 1.0), False, EXACT, '0'),
    ('eu.gmic.UserFileSmaller', [], (0.5, 0.25, AT_SOURCE_BOTTOM), (0.0, 1.0, 0.0, 1.0), False, EXACT, '0'),
    ('eu.gmic.UserFileShifted', [], (1.0, 1.0, (10, 20)), (0.0, 0.0, 1.0, 1.0), False, EXACT, '0'),
    ('eu.gmic.UserFileLarger', OFFSET_SOURCE, (2.0, 1.5, AT_SOURCE_BOTTOM), (1.0, 0.0, 0.0, 1.0), False, EXACT, '0'),
    ('eu.gmic.UserFileShifted', OFFSET_SOURCE, (1.0, 1.0, (10, 20)), (0.0, 0.0, 1.0, 1.0), False, EXACT, '0'),
    # taller than Source, its top half red: the output's top half (#238)
    ('eu.gmic.UserFileTaller', [], (1.0, 2.0, AT_SOURCE_BOTTOM), SPLIT, False, EXACT, '0'),
    ('eu.gmic.UserFileTaller', OFFSET_SOURCE, (1.0, 2.0, AT_SOURCE_BOTTOM), SPLIT, False, EXACT, '0'),
    # G'MIC's default pos(0,0) (gui_set_layer_name), and a "+" copy (named Source_c1): no layout
    ('eu.gmic.UserFileLayerName', [], (2.0, 2.0, AT_SOURCE_BOTTOM), (1.0, 1.0, 0.0, 1.0), False, EXACT, '0'),
    ('eu.gmic.UserFileCopy', [], (2.0, 1.5, AT_SOURCE_BOTTOM), (0.0, 1.0, 1.0, 1.0), False, EXACT, '0'),
    # Fixed (Inplace): Source's rectangle, Dynamic's placement cropped or padded: Taller's bottom
    # half (green), Shifted moved by its pos
    ('eu.gmic.UserFileLarger', ['-s', 'Resize Mode=0'], (1.0, 1.0, (0, 0)), (1.0, 0.0, 0.0, 1.0), False, NO_PROBE, '0'),
    ('eu.gmic.UserFileSmaller', ['-s', 'Resize Mode=0'], (1.0, 1.0, (0, 0)), Padded((0.0, 1.0, 0.0, 1.0)), False,
     NO_PROBE, '0'),
    ('eu.gmic.UserFileShifted', ['-s', 'Resize Mode=0'], (1.0, 1.0, (0, 0)), Padded((0.0, 0.0, 1.0, 1.0)), False,
     NO_PROBE, '0'),
    ('eu.gmic.UserFileTaller', ['-s', 'Resize Mode=0'], (1.0, 1.0, (0, 0)), (0.0, 1.0, 0.0, 1.0), False, NO_PROBE, '0'),
    # Downsample 1/2: as Fixed, each result scaled back by 2 and placed, not stretched to Source's
    # rectangle as before #318: Smaller and Shifted cover part of the output, Taller gives its
    # bottom half (where a result lands is checked by User File Layer Fill, see check_downsample)
    ('eu.gmic.UserFileLarger', ['-s', 'Resize Mode=2'], (1.0, 1.0, (0, 0)), (1.0, 0.0, 0.0, 1.0), False, NO_PROBE, '0'),
    ('eu.gmic.UserFileSmaller', ['-s', 'Resize Mode=2'], (1.0, 1.0, (0, 0)), Padded((0.0, 1.0, 0.0, 1.0)), False,
     NO_PROBE, '0'),
    ('eu.gmic.UserFileShifted', ['-s', 'Resize Mode=2'], (1.0, 1.0, (0, 0)), Padded((0.0, 0.0, 1.0, 1.0)), False,
     NO_PROBE, '0'),
    ('eu.gmic.UserFileTaller', ['-s', 'Resize Mode=2'], (1.0, 1.0, (0, 0)), (0.0, 1.0, 0.0, 1.0), False, NO_PROBE, '0'),
    # the probes' size (40x60), and the warning
    ('eu.gmic.UserFileContentSize', [], (0.25, 0.5, AT_SOURCE_BOTTOM), (1.0, 1.0, 0.0, 1.0), True, EXACT, '0'),
    # not affine, sqrt(W*H) = 139 wide: a small Source, probed at its own size
    ('eu.gmic.UserFileAreaSize', [], (139 / 160.0, 1.0, AT_SOURCE_BOTTOM), (0.0, 1.0, 1.0, 1.0), False, EXACT, '0'),
    # Output Layer "Frame", a layout: result [0] at frame 0 (pos(5,6)), [1] (Source's width, half its
    # height, no pos) at frame 1, at Source's top-left corner; the same over the limit (#253, #267)
    (FRAMES_PLUGIN, FRAME_ARGS, (0.5, 0.5, (5, 6)), MAGENTA, False, EXACT, '0'),
    (FRAMES_PLUGIN, FRAME_ARGS, (1.0, 0.5, (0, 0)), MAGENTA, False, EXACT, '1'),
    (FRAMES_PLUGIN, FRAME_VERBOSE_ARGS, (0.5, 0.5, (5, 6)), MAGENTA, False, EXACT, '0', OVER_LIMIT, FRAME_SELECTED_NOTE),
    (FRAMES_PLUGIN, FRAME_VERBOSE_ARGS, (1.0, 0.5, (0, 0)), MAGENTA, False, EXACT, '1', OVER_LIMIT, FRAME_SELECTED_NOTE),
    (FRAMES_PLUGIN, LARGE_SOURCE_ARGS + FRAME_ARGS, (0.5, 0.5, (5, 6)), MAGENTA, False, EXACT, '0'),
    (FRAMES_PLUGIN, LARGE_SOURCE_ARGS + FRAME_ARGS, (1.0, 0.5, (0, 0)), MAGENTA, False, EXACT, '1'),
    (FRAMES_PLUGIN, LARGE_SOURCE_ARGS + FRAME_VERBOSE_ARGS, (0.5, 0.5, (5, 6)), MAGENTA, False, EXACT, '0',
     OVER_AT_FULL_SIZE, FRAME_SELECTED_NOTE),
    (FRAMES_PLUGIN, LARGE_SOURCE_ARGS + FRAME_VERBOSE_ARGS, (1.0, 0.5, (0, 0)), MAGENTA, False, EXACT, '1',
     OVER_AT_FULL_SIZE, FRAME_SELECTED_NOTE),
] + [
    # each name's pos, read by the plug-in with all the results kept, and by G'MIC over the limit
    case for k, pos in enumerate(POS_NAMES)
    for case in ((POS_NAMES_PLUGIN, FRAME_ARGS, (0.5, 0.5, pos), MAGENTA, False, EXACT, str(k)),
                 (POS_NAMES_PLUGIN, FRAME_VERBOSE_ARGS, (0.5, 0.5, pos), MAGENTA, False, EXACT, str(k),
                  OVER_LIMIT, FRAME_SELECTED_NOTE))
]
GEOMETRY_CASES = [GeometryCase(*case) for case in GEOMETRY_CASES]
GEOMETRY_WARNING = "doesn't match the output"
# the plug-in's override of the host's multi-resolution support: as on a host without it (see
# check_no_multires; render_plugins.render()'s extra_env)
MULTIRES_OFF = {'OFX_GMIC_MULTIRES': '0'}
# a host without multi-resolution of check_no_multires: its name, hostDemo's arguments, the
# render's environment, the host's profile in the report, and the output's frame: its size in
# pixels and region of definition (None: Source's)
NoMultiresHost = collections.namedtuple('NoMultiresHost', ['name', 'args', 'env', 'profile', 'frame'])
NO_MULTIRES_HOSTS = [
    # hostDemo, which supports multi-resolution, and the plug-in's test aid: the plug-in's side
    NoMultiresHost('OFX_GMIC_MULTIRES=0', [], MULTIRES_OFF, 'default', None),
    # an OFX 1.1 host (#259): no multi-resolution in hostDemo itself, which pads or crops every
    # input to its project frame (PAL SD: 720x576 pixels, 768x576 canonical) and forces the output's
    # size and region of definition to it (https://github.com/NatronGitHub/openfx/pull/359). It
    # refuses persistent messages: the plug-in logs its render warnings instead (#274, check_layers)
    NoMultiresHost('hostDemo --ofx11', ['--ofx11'], {}, 'ofx11', ((720, 576), [0, 0, 768, 576])),
]
# the plug-in's notes when it refines a prediction with thin probes, or confirms it with a probe at
# full size (see resultGeometry)
REFINED_NOTE = 'refined with thin probes'
CONFIRMED_NOTE = 'confirmed at full size'
ROTATE_PLUGIN = 'eu.gmic.UserFileRotate'
# refined with a 1-pixel margin: exact or 1 pixel off (45 in the plug-in's model), never a warning
ROTATE_ANGLES = (10.0, 20.0, 30.0, 45.0, 60.0, 70.0, 89.5)
AREA_PLUGIN = 'eu.gmic.UserFileAreaSize'
PRODUCT_PLUGIN = 'eu.gmic.UserFileProduct'
# on the large Source: exact fractions, predicted exactly, with neither note and no margin (plug-in
# id, size relative to Source's, position as in GEOMETRY_CASES, color)
LARGE_EXACT_CASES = [
    ('eu.gmic.UserFileLarger', (2.0, 1.5), AT_SOURCE_BOTTOM, (1.0, 0.0, 0.0, 1.0)),
    ('eu.gmic.UserFileSmaller', (0.5, 0.25), AT_SOURCE_BOTTOM, (0.0, 1.0, 0.0, 1.0)),
    ('eu.gmic.UserFileShifted', (1.0, 1.0), (10, 20), (0.0, 0.0, 1.0, 1.0)),
]
SLOW_PLUGIN = 'eu.gmic.UserFileSlow'
TIMEOUT_NOTE = 'took more than'
RECENT_TIMEOUT_NOTE = 'timed out less than'
# (#228) fail or are slow on the probes, double the test's input, rendered at frames 0 and 1 (see
# check_unpredicted): plug-in id, the plug-in's note of the failure or the timeout, and whether
# the warning tells to raise Size Prediction Limit (LIMIT_HINT: after a timeout only)
UNPREDICTED_CASES = [
    ('eu.gmic.UserFileProbeFails', "the run that measures the result's size failed", False),
    ('eu.gmic.UserFileProbeSlow', TIMEOUT_NOTE, True),
]
LIMIT_HINT = 'raise Size Prediction Limit (Advanced Options)'

UNPREDICTED_COLOR = (1.0, 128 / 255.0, 0.0, 1.0)
# User File Probe Slow with a Size Prediction Limit above its 11 s on the probes: predicted
LIMIT_ARGS = ['-s', 'Size Prediction Limit (s)=20']
UNPREDICTED_WARNING = 'Its size could not be predicted'
PERCENT_PLUGIN = 'eu.gmic.UserFilePercent'
# not exact fractions of the input's size: refined with a margin, never a warning
PERCENTS = (10.0, 70.0)
FRAME_MAX_PLUGIN = 'eu.gmic.UserFileFrameMax'
# (#228) 2 s on every probe: on the large Source, measured at full size after two small probes
GENERATOR_PLUGIN = 'eu.gmic.UserFileProbeGenerator'
GENERATOR_NOTE = 'slow probes, cheaper at full size than the other probes'
ROD_TOLERANCE = 1e-3
KEPT_NOTE = "'fx_thin_edges'" + DEFINED_BY
HOTFIX_WARNING = 'Warning: hot fix'
TIMEOUT = 120
# rendered at render scales 1 and RENDER_SCALE (#179): its preview factor ends with "+"
SCALE_PLUGIN = 'eu.gmic.UserFileRenderScale'
RENDER_SCALE = 0.5
# its input, made by hostDemo in canonical coordinates (a file input's pixels are pixels at the
# render scale), and its point, in canonical coordinates: 25% from the left, 75% from the top
SCALE_ARGS = ['-i', 'Source=rod:0,0,160,120', '-s', 'Spot=40,30']
SCALE_EXPECTED = (0.25, 0.75, 1.0)
CPUS_PLUGIN = 'eu.gmic.UserFileCpus'  # its output is G'MIC's $_cpus (divided by 255)
# its result has 5 channels: the render must fail with this message
CHANNELS_PLUGIN = 'eu.gmic.UserFileFiveChannels'
CHANNELS_ERROR = 'has 5 channels (should be at most 4)'
USER_SOURCE = '.gmic'  # (install_user_file): the user source, ~/.gmic
# (#207) the filter with two layers: Output Layer, and the RGB value of its output (Merged, the
# default, is rendered by render_all())
LAYERS_PLUGIN = 'eu.gmic.UserFileLayers'
LAYER_CASES = [
    ('Layer 0', ['-s', 'Output Layer=1'], (1.0, 0.0, 0.0)),
    ('Layer -1', ['-s', 'Output Layer=2'], (0.0, 0.0, 1.0)),
]
# (#187) the filter that counts its layers (its .gmic definition has the same 16), with Source and
# Layer -1 to Layer -15 connected, Layer -k to a solid red k/16: (case, the inputs, the RGB value of
# its output): red, the number of images over 16; green, 1 if they came in order. An unconnected
# input ends the stack; with Layers from Source, every layer is Source. Blue: $_input_layers over
# 16 (#286), 2 (All) for input mode "*".
STACK_PLUGIN = 'eu.gmic.UserFileLayerStack'
STACK_LAYERS = 15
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
    ('no input mode, default Active', DEFAULT_PLUGIN, STACK_LAYERS, [], True, (1 / 16.0, 1.0, 1 / 16.0)),
    ('no input mode, All', DEFAULT_PLUGIN, STACK_LAYERS, ['-s', 'Inputs=1'], False, (1.0, 1.0, 2 / 16.0)),
    ('"*", Active', STACK_PLUGIN, STACK_LAYERS, ['-s', 'Inputs=0'], True, (1 / 16.0, 1.0, 1 / 16.0)),
    ('"*", Active, Layers from Source 15', STACK_PLUGIN, STACK_LAYERS,
     ['-s', 'Inputs=0', '-s', 'Layers from Source=15'], True, (1 / 16.0, 1.0, 1 / 16.0)),
    ('"+", Active', PAIR_PLUGIN, PAIR_LAYERS, ['-s', 'Inputs=0'], True, (1 / 16.0, 1.0, 1 / 16.0)),
]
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

# (#310) the filter that shows where Layer -1 is relative to Source (0.5 + pos x and y over twice
# Source's size, width over Source's width), with Layer -1 a PLACE_LAYER_SIZE image at each position of
# PLACE_CASES (hostDemo's pixels from the bottom-left corner: 60 pixels from the top of the
# 160x120 Source), the other layer inputs unconnected, and Inputs at All (#289): with Resize Mode
# Dynamic and every "Downsample 1/N" whose sizes and offsets are exact (each input and its pos
# divided by N, also a negative pos), the same output
PLACE_PLUGIN = 'eu.gmic.UserFileLayerPlace'
PLACE_LAYER_FILE = 'place-layer.pfm'  # (in the work directory)
PLACE_LAYER_SIZE = (40, 30)
# (each case: its position, and the output; the second one left of Source, 16 pixels)
PLACE_CASES = [((16, 30), (0.5 + 16 / 320.0, 0.5 + 60 / 240.0, 40 / 160.0)),
               ((-16, 30), (0.5 - 16 / 320.0, 0.5 + 60 / 240.0, 40 / 160.0))]
PLACE_RESIZE_MODES = {'Dynamic': 1, 'Downsample 1/2': 2, 'Downsample 1/4': 3}
# (#318) the filter that fills each layer, rendered with Output Layer "Layer -1" with Layer -1 at
# each position of PLACE_CASES: with Downsample 1/2, whose sizes and offsets are exact, the output
# must have the same pixels as with Fixed (Inplace), Layer -1's magenta at its place
FILL_PLUGIN = 'eu.gmic.UserFileLayerFill'
FILL_ARGS = ['-s', 'Output Layer=2']
FILL_COLOR = Padded((1.0, 0.0, 1.0, 1.0))
FIXED, DOWNSAMPLE_2 = 0, 2
# (#311) Sources fewer than 16 pixels high, or wide and high (canonical sizes; hostDemo makes them),
# rendered by User File Larger with Downsample 1/16: the filter gets at least 1x1 pixel, and the
# output is its red result resized to Source's size
SMALL_SOURCES = ['rod:0,0,1920,12', 'rod:0,0,10,10']
DOWNSAMPLE_16 = 5


def layer_inputs(name, at):
    """hostDemo's arguments of PLACE_PLUGIN or PRESS_PLACE_PLUGIN: Layer -1 and Inputs at All.

    Args:
        name: the file of Layer -1, in the work directory.
        at: its position, hostDemo's pixels from Source's bottom-left corner.

    Returns:
        The -i and -s arguments: Layer -1 the file at that position, the other layer inputs
        unconnected, and Inputs at All (#289), so that the filter gets Layer -1.
    """
    # (hostDemo runs in a directory of the work directory, see render_plugins.work_dir)
    args = ['-i', 'Layer -1=file:../%s@%d,%d' % ((name,) + tuple(at)), '-s', 'Inputs=1']
    for k in range(2, STACK_LAYERS + 1):
        args += ['-i', 'Layer -%d=none' % k]
    return args


def stack_inputs(unconnected=(), layers=STACK_LAYERS):
    """hostDemo's inputs of STACK_PLUGIN or PAIR_PLUGIN.

    Args:
        unconnected: the layer inputs k that get none.
        layers: the number of layer inputs of the plug-in.

    Returns:
        The -i arguments: Source black, Layer -1 to Layer -layers red k/16 (or none).
    """
    args = ['-i', 'Source=solid:0,0,0,1']
    for k in range(1, layers + 1):
        spec = 'none' if k in unconnected else 'solid:%g,0,0,1' % (k / 16.0)
        args += ['-i', 'Layer -%d=%s' % (k, spec)]
    return args


STACK_CASES = [
    ('all %d layer inputs' % STACK_LAYERS, stack_inputs(), (1.0, 1.0, 2 / 16.0)),
    ('Layer -9 unconnected', stack_inputs(unconnected=(9,)), (9 / 16.0, 1.0, 2 / 16.0)),
    # Layer Times: no layer input connected, every layer from Source (black): 16 images only if all
    # 15 come from Source (5 if it stopped at 4), not in order (whatever their time offsets: -1 to
    # -15 if hostDemo's -s is a user edit, else 0; Source is the same at every frame)
    ('Layers from Source 15', stack_inputs(unconnected=range(1, STACK_LAYERS + 1)) +
     ['-s', 'Layers from Source=15'], (1.0, 0.0, 2 / 16.0)),
]
# (#260) results that G'MIC can't merge: Merged gives Layer 0 (green), with this warning on the node
MERGE_FAILS_PLUGIN = 'eu.gmic.UserFileMergeFails'
MERGE_FAILS_OUTPUT = (0.0, 1.0, 0.0)
MERGE_FAILED_WARNING = "couldn't merge the results"
# (the plug-in's log, #274) a render warning that the host didn't show: it lacks or refuses
# persistent messages
UNSHOWN_WARNING = 'warning (the host shows no persistent message): '
PUSH_BUTTON = 'OfxParamTypePushButton'
# (the plug-in): follow the status's visibilities on any host, not only on Natron (#173)
STATUS_VISIBILITY_VAR = 'OFX_GMIC_TEST_STATUS_VISIBILITY'
STATUS_PROGRESS_ID = 'eu.gmic.status'  # (the plug-in) the progress of a run for the status
VISIBILITY_MISMATCH = 'visibilities, for'  # (the plug-in's log) a status's visibility count


class ButtonCase(collections.namedtuple(
        'ButtonCase', 'pid button args output values keys secret large exact',
        defaults=(False, {}))):
    """A render after the press of a push button (#174), and what it must give.

    Attributes:
        pid: the plug-in id.
        button: the push button that is pressed, with an optional time (name[@time]).
        args: hostDemo's arguments before the press (-s name=value...).
        output: the RGB value of every output pixel.
        values: the values of parameters after the press (in the report: canonical coordinates for
            a point, 0..1 for a color), SPOT for the point that the status moves.
        keys: the keys of parameters after the press ([[time, value]...]).
        secret: the secret flag of parameters after the press.
        large: on a LARGE_SOURCE Source made by hostDemo, not the 160x120 input.
        exact: values of parameters after the press, compared exactly (no TOLERANCE).
    """


class StatusCase(collections.namedtuple(
        'StatusCase', 'pid args visibility output values secret enabled runs expected_log',
        defaults=((),))):
    """A render after user edits of a filter that sets a status (#173), and what it must give.

    Attributes:
        pid: the plug-in id.
        args: hostDemo's arguments: the edits (-s name=value...), or none.
        visibility: run with STATUS_VISIBILITY_VAR=1, so that the plug-in applies the status's
            visibilities as on Natron.
        output: the RGB value of every output pixel.
        values: the values of parameters after the edits.
        secret: the secret flag of parameters after the edits.
        enabled: the enabled flag of parameters after the edits.
        runs: the number of runs for the status (progresses with STATUS_PROGRESS_ID).
        expected_log: the texts of log lines that the case must give (e.g. a status mismatch),
            which are then no problem; empty for none.
    """


# (#313) User File Press Place's Layer -1: a PRESS_LAYER_SIZE file at PRESS_LAYER_AT (hostDemo's
# pixels from the bottom-left corner of the 1800x1080-pixel LARGE_SOURCE)
PRESS_PLACE_PLUGIN = 'eu.gmic.UserFilePressPlace'
PRESS_LAYER_FILE = 'press-layer.pfm'  # (in the work directory)
PRESS_LAYER_SIZE = (450, 225)
PRESS_LAYER_AT = (450, 180)
SPOT = 'spot'  # User File Button's point: at 60%, 40% of the 160x120 input (y down in G'MIC)
BUTTON_CASES = (
    # a value of each type, past a separator; the render gets 0 for the button (green)
    ButtonCase('eu.gmic.UserFileButton', 'Press', [], (0.75, 0.0, 0.4),
               {'Level': 0.75, 'Steps': 4, 'Mode': 2, 'Flag': True,
                'Tint': [40 / 255.0, 50 / 255.0, 60 / 255.0], 'Spot': SPOT, 'Label': 'after'},
               {}, {}),
    # animated parameters, pressed at 5: Level gets a key there; Steps is 4 at 5 (between its keys
    # 3 and 5), the value that the status gives, so it is unchanged and gets no key. The render, at
    # 0, gets the keys' values there (Level 0.25, Steps 3)
    ButtonCase('eu.gmic.UserFileButton', 'Press@5',
               ['-s', 'Level@0=0.25', '-s', 'Level@10=0.5', '-s', 'Steps@0=3', '-s', 'Steps@10=5'],
               (0.25, 0.0, 0.3), {'Level': 0.25, 'Steps': 3},
               {'Level': [[0.0, 0.25], [5.0, 0.75], [10.0, 0.5]],
                'Steps': [[0.0, 3], [10.0, 5]]},
               {}),
    # "_0" hides the parameter in G'MIC-Qt: its value is set, and it stays shown on hosts other
    # than Natron (see STATUS_CASES for Natron's, #173); the status removes the removable point
    # Target (its checkbox goes off, the render gets nan,nan)
    ButtonCase('eu.gmic.UserFileStatusVisibility', 'Hide', [], (0.6, 0.0, 1.0),
               {'Hidden Level': 0.6, 'Target Enabled': False}, {}, {'Hidden Level': False}),
    # the press's image on a 1800x1080-pixel Source: scaled down so that it fits in 512 pixels
    # (512x307), also with Downsample 1/2 (1024x614, which the filter gets downsampled to 512x307);
    # a float status value is set as it is
    ButtonCase('eu.gmic.UserFilePressSize', 'Size', [], (0.0, 0.0, 1.0),
               {'Width': 512, 'Height': 307}, {}, {}, True, {'Exact': 0.3}),
    ButtonCase('eu.gmic.UserFilePressSize', 'Size', ['-s', 'Resize Mode=2'], (0.0, 0.0, 1.0),
               {'Width': 512, 'Height': 307}, {}, {}, True),
    # (#313) the press's image has Layer -1 at its offset from Source: on the 160x120 input, as it
    # is (PLACE_LAYER_FILE, see check_downsample); on that large image, Layer -1 (450x225 pixels,
    # 450 pixels right of Source's top-left corner and 675 down) is scaled by the same 512/1800 as
    # Source, its offset as well (as G'MIC-Qt: truncated, here exact)
    ButtonCase(PRESS_PLACE_PLUGIN, 'Place', layer_inputs(PLACE_LAYER_FILE, PLACE_CASES[0][0]), (0.0, 0.0, 1.0),
               {'X': 16, 'Y': 60, 'Width': 40, 'Height': 30}, {}, {}),
    ButtonCase(PRESS_PLACE_PLUGIN, 'Place', layer_inputs(PRESS_LAYER_FILE, PRESS_LAYER_AT), (0.0, 0.0, 1.0),
               {'X': 128, 'Y': 192, 'Width': 128, 'Height': 64}, {}, {}, True),
)
USER_FILE = 'gmic_ofx.gmic'  # (install_user_file): the user filter file
# G'MIC-Qt's faves (#185, check_faves): the faves file, in G'MIC's folder, and its faves. Warm and
# Twin Warm go to the filter of their original name, of the two with their commands; Renamed goes
# to User File Own Command, the only filter with its commands, whose name changed; Broken (not one
# value per argument) and Ambiguous (the commands of two filters, neither of its name) are
# ignored, with a log line; Lost (the commands of no filter) is ignored.
FAVES_FILE = 'gmic_qt_faves.json'
FAVES_PLUGIN = 'eu.gmic.UserFileFaves'
FAVES_TWIN = 'eu.gmic.UserFileFavesTwin'
FAVES_RENAMED = 'eu.gmic.UserFileOwnCommand'
FAVES_NONE = 'eu.gmic.UserFileOverride'  # a filter without faves
FAVE_PARAM = 'Fave'
FAVE_NONE = '-'  # its first option


def fave(name, original, command, values, visibilities=(), preview=None):
    """A fave of the faves file, as G'MIC-Qt writes it (FavesModelWriter::faveToJsonObject)."""
    if preview is None:
        preview = command + '_preview' if command == 'fx_userfile_faves' else command
    return {'Name': name, 'originalName': original, 'command': command, 'preview': preview,
            'defaultParameters': list(values), 'defaultVisibilities': list(visibilities)}


FAVES = [
    # an earlier Warm, which the later one replaces (G'MIC-Qt keeps one fave per name and commands)
    fave('Warm', 'User File Faves', 'fx_userfile_faves',
         ['0.25', '1', '0', '0', '0,0,0', '50,50', 'replaced']),
    # (its text keeps its escape sequence: G'MIC-Qt's setValue(), not a status's unescaping, #254)
    fave('Warm', 'User File Faves', 'fx_userfile_faves',
         ['0.75', '7', '2', '1', '40,50,60', '25,75', r'after "quoted" \n'], [-1] * 7),
    # after Warm in the file, before it in the menu (sorted by name, ignoring case)
    fave('cool', 'User File Faves', 'fx_userfile_faves',
         ['0', '0', '0', '0', '0,0,0', '50,50', 'cool']),
    # an empty value empties a text (G'MIC-Qt's setValue)
    fave('Twin Warm', 'User File Faves Twin', 'fx_userfile_faves',
         ['0.5', '5', '1', '0', '1,2,3', '50,50', '']),
    # a color with a channel that is not an integer is ignored (G'MIC-Qt's ColorParameter::setValue())
    fave('Bad Tint', 'User File Faves', 'fx_userfile_faves',
         ['0.3', '2', '1', '0', '255,abc,0', '50,50', 'bad']),
    # (the Fave parameter's options: each on one line, as G'MIC-Qt's rich text shows it, and its own)
    # a fave named as the first option, "-", or as another fave, gets a number, as a fave renamed
    # in G'MIC-Qt (FavesModel::uniqueName): "- (3)", since a fave is named "- (2)"; control
    # characters become blanks, then a fave whose name needed no change keeps it
    fave('-', 'User File Faves', 'fx_userfile_faves',
         ['0.6', '4', '2', '0', '40,50,60', '50,50', 'dash']),
    fave('- (2)', 'User File Faves', 'fx_userfile_faves',
         ['0.9', '6', '1', '0', '40,50,60', '50,50', 'numbered']),
    fave('Tab\tNew\nLine', 'User File Faves', 'fx_userfile_faves',
         ['0.2', '3', '0', '0', '40,50,60', '50,50', 'control']),
    fave('Tab New Line', 'User File Faves', 'fx_userfile_faves',
         ['0.4', '5', '0', '0', '40,50,60', '50,50', 'plain']),
    fave('Warm &amp;  <i>Cold</i>\u2028', 'User File Faves', 'fx_userfile_faves',
         ['0.5', '1', '0', '0', '40,50,60', '50,50', 'rich']),
    # (a leading '!', G'MIC-Qt's warning mark, is not shown)
    fave('!Bang', 'User File Faves', 'fx_userfile_faves',
         ['0.5', '1', '0', '0', '40,50,60', '50,50', 'bang']),
    fave('Broken', 'User File Faves', 'fx_userfile_faves', ['0.5', '5']),
    fave('Ambiguous', 'User File Faves Old', 'fx_userfile_faves', ['0.5'] * 7),
    fave('Renamed', 'User File Own Old Name', 'fx_userfile_own', ['0.5']),
    fave('Lost', 'No Such Filter', 'fx_no_such_filter', ['1']),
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
              'Tint': [40 / 255.0, 50 / 255.0, 60 / 255.0], 'Spot': SPOT,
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
# the filter that counts its renders in _persistent (check_persistent): with hostDemo, the frames
# of one run, with Inputs at Active, on the test's input (the same at every frame: the count goes
# on) and on hostDemo's default input, a grey level of the time (other inputs at each render: it
# starts again); with
# clip_changes_host.py, (step, [its count (None: the render failed), or Step after a change; the
# runs for the status that it made]) on two instances (0 and 1), from Inputs at All (the default of
# "*")
PERSISTENT_PLUGIN = 'eu.gmic.UserFilePersistentCount'
# its preview fails if the render starts with the _persistent of the previous render, but not the
# value that its status set (check_persistent): rendered at these frames, every output is green
PERSISTENT_STATUS_PLUGIN = 'eu.gmic.UserFilePersistentStatus'
PERSISTENT_FRAMES = '0,1,2'
PERSISTENT_FAVE = fave('Twice', 'User File Persistent Count', 'fx_userfile_persistent_count', ['2', '0', '0'],
                       preview='fx_userfile_persistent_count_preview')
PERSISTENT_STEPS = [
    (['render', 0], [1, 0]),
    (['render', 0], [2, 0]),
    (['render', 1], [1, 0]),  # (another node: its own count)
    (['render', 0], [3, 0]),
    (['set', 'Fail', True], [1, 0]),
    (['render', 0], [None, 0]),  # (a failed render leaves _persistent as it was)
    (['set', 'Fail', False], [1, 0]),
    (['render', 0], [4, 0]),
    (['press', 'Add Ten'], [1, 1]),  # (the press's run reads and sets it)
    (['render', 0], [15, 0]),
    (['set', 'Inputs', 0], [1, 0]),  # Active: the count starts again
    (['render', 0], [1, 0]),
    (['render', 1], [2, 0]),
    (['set', 'Fave', 1], [2, 0]),  # Twice (Step 2): the count starts again
    (['render', 0], [2, 0]),
    (['render', 0], [4, 0]),
    (['render', 1], [3, 0]),
]
# the filter whose _persistent is Kilobytes of values (check_persistent_memory), with a 1 MB budget,
# where two nodes' 400 KB fit, not 700 + 400 KB: (step, [Kilobytes after a change, or 255 if the
# render started with its value, 0 if not (None: failed); runs], (nodes with a value, their
# total in KB) after the step, from the plug-in's OFX_GMIC_TEST_PERSISTENT_LOG lines). Over the
# budget, the least recently used value goes (a value in use stays), as a reset; a value larger
# than the budget is not kept, alone (the others stay, also with Output Layer "Frame"), with a log
# line and a warning on the node; a node destroyed, or a change of Inputs, frees its value; and all
# are freed once the nodes are destroyed.
PERSISTENT_SIZE_PLUGIN = 'eu.gmic.UserFilePersistentSize'
PERSISTENT_SIZE_ENV = {'OFX_GMIC_FRAME_CACHE_MB': '1', 'OFX_GMIC_TEST_PERSISTENT_LOG': '1'}
PERSISTENT_LOG = re.compile(r'openfx-gmic: test: _persistent: (\d+) bytes in (\d+) nodes')
PERSISTENT_SIZE_STEPS = [
    (['render', 0], [0, 0], (1, 400)),
    (['render', 0], [255, 0], (1, 400)),
    (['render', 1], [0, 0], (2, 800)),
    (['render', 1], [255, 0], (2, 800)),
    (['set', 'Fail', True], [400, 0], (2, 800)),
    (['render', 0], [None, 0], (2, 800)),  # (a failed run leaves the value, and frees its own)
    (['set', 'Fail', False], [400, 0], (2, 800)),
    (['render', 0], [255, 0], (2, 800)),
    (['set', 'Kilobytes', 700], [700, 0], (2, 800)),
    (['render', 0], [255, 0], (1, 700)),  # (node 1's value, the least recently used, goes)
    (['render', 1], [0, 0], (1, 400)),  # (... as a reset; then node 0's goes)
    (['set', 'Kilobytes', 2000], [2000, 0], (1, 400)),
    (['render', 0], [0, 0], (1, 400)),  # (larger than the budget: not kept, and node 1's stays)
    (['render', 1], [255, 0], (1, 400)),
    # (with Output Layer "Frame", whose result is kept before the run ends: node 1's still stays)
    (['set', 'Output Layer', 11], [2000, 0], (1, 400)),
    (['render', 0], [0, 0], (1, 400)),
    (['set', 'Output Layer', 0], [2000, 0], (1, 400)),
    (['render', 0], [0, 0], (1, 400)),
    (['set', 'Kilobytes', 100], [100, 0], (1, 400)),
    (['render', 0], [0, 0], (2, 500)),
    (['set', 'Inputs', 0], [100, 0], (1, 400)),  # (a reset frees it)
    (['render', 0], [0, 0], (2, 500)),
    (['destroy', 1], [None, 0], (1, 100)),  # (a node destroyed frees its value)
]
# the plug-in's log line when a value larger than the budget is not kept (PERSISTENT_SIZE_STEPS
# makes three)
PERSISTENT_TOO_LARGE = 'is larger than the memory budget (OFX_GMIC_FRAME_CACHE_MB): not kept'
# ... and the warning on the node, by the render
PERSISTENT_TOO_LARGE_WARNING = "persistent warning: The filter's _persistent variable is larger than the memory budget"
# (the same filter) with OFX_GMIC_FRAME_CACHE_MB=0, which keeps no value, without a message
PERSISTENT_NONE_ENV = {'OFX_GMIC_FRAME_CACHE_MB': '0', 'OFX_GMIC_TEST_PERSISTENT_LOG': '1'}
PERSISTENT_NONE_STEPS = [
    (['render', 0], [0, 0]),
    (['render', 0], [0, 0]),
]
# a filter whose preview is of the full image ("*"): its press, on a Source larger than G'MIC-Qt's
# preview image, must run on it at full size (check_full_image_press): (step, [Width, or the red of
# a render, runs])
FULL_PRESS_PLUGIN = 'eu.gmic.UserFileFullImagePress'
FULL_PRESS_STEPS = [
    (['press', 'Measure'], [640, 1]),
    (['render', 0], [7, 0]),  # (the press's _persistent, for the full-size inputs)
]
# (the same) on a Source larger than G'MIC-Qt's preview image: a press runs on a smaller copy,
# and what it leaves is not a full-size render's
PERSISTENT_LARGE_SIZE = '640x480'
PERSISTENT_LARGE_STEPS = [
    (['render', 0], [1, 0]),
    (['press', 'Add Ten'], [1, 1]),
    (['render', 0], [1, 0]),  # (the press's value was for the smaller copy)
    (['render', 0], [2, 0]),
]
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

# (#255) a sequence generator, rendered in the general context (the time domain) at Log Verbosity
# Level 1, so that its runs on the test's input echo SEQUENCE_RUN; frame k of its sequence is
# SEQUENCE_COLOR(k)
SEQUENCE_PLUGIN = 'eu.gmic.UserFileSequence'
# (#291) a sequence generator that saves its frames into its Output Folder (see
# check_scratch_folders)
SEQUENCE_FILES_PLUGIN = 'eu.gmic.UserFileSequenceFiles'
# (#291) exports into its Folder when its Export button is pressed (see check_scratch_folders)
FOLDER_EXPORT_PLUGIN = 'eu.gmic.UserFileFolderExport'
# (#291) sizes its result from an image in its Folder, and saves its input there (see
# check_folder_size)
FOLDER_SIZE_PLUGIN = 'eu.gmic.UserFileFolderSize'
FOLDER_SIZE_IMAGE = 'openfx_test_size.pfm'
FOLDER_SIZE = (200, 50)
# more files than the plug-in copies for a measuring run (kScratchCopyFiles, 256)
FOLDER_TOO_MANY = 300
# User File Sequence Files's time domain: Input Frame 1, its 2 frames
SEQUENCE_FILES_TIME_DOMAIN = [1, 2]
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
# (#291) the start of the name of the plug-in's temporary folders (ScratchFolders)
SCRATCH_PREFIX = 'openfx-gmic-'
# the runs for the status get the user's folder() and fileout() (see check_status_folders)
STATUS_FOLDERS_PLUGIN = 'eu.gmic.UserFileStatusFolders'
# a built-in filter whose status gives its folder() back, and whose press exports into it (see
# check_premade_palette)
PREMADE_PALETTE_PLUGIN = 'eu.gmic.PremadePalette'
SEQUENCE_RUN = 'openfx_test_sequence_run'
SEQUENCE_ARGS = ['-s', 'Log Verbosity=1']
GENERAL_CONTEXT = render_plugins.GENERAL_CONTEXT
TRANSPARENT_BLACK = (0.0, 0.0, 0.0, 0.0)
# (#292) the plug-in's override of the host's temporal clip access: as on a host without it (see
# check_no_temporal_access); the start of the plug-in's error and warning there (a sequence
# generator's render fails; the layer time offsets are ignored), and the end of the error
TEMPORAL_ACCESS_OFF = {'OFX_GMIC_TEMPORAL_ACCESS': '0'}
NO_TEMPORAL_ACCESS_WARNING = "This host can't give the inputs at other frames"
NO_TEMPORAL_ACCESS_ERROR = "a sequence generator, which runs on Source at Input Frame, can't render on this host"
# (#302) hostDemo's frame range of an input clip (MyClipInstance::getFrameRange), Source's time
# domain
HOST_DEMO_FRAME_RANGE = [0, 25]
# (the plug-in's log, #274) a render error that the host didn't show
UNSHOWN_ERROR = 'error (the host shows no persistent message): '
# (#255) SEQUENCE_PLUGIN's Frames animated: 3 results at Input Frame (1), 2 at frame 2, 1 at frame 3
SEQUENCE_ANIMATED_FRAMES = ['-s', 'Frames@1=3', '-s', 'Frames@2=2', '-s', 'Frames@3=1']


def sequence_color(k):
    """The RGBA value of frame k of SEQUENCE_PLUGIN's sequence (cases/11-sequences.gmic)."""
    return (50 * (k + 1) / 255.0, 0.0, 1.0, 1.0)


# (each case: its name, hostDemo arguments, the frames rendered, the render's environment
# variables, the Input Frame, the time domain, the sequence frame of each frame rendered (None:
# outside the sequence, transparent black), and whether the results are kept: then one render
# runs the filter for the whole sequence; else (OVER_LIMIT) every render of the sequence does
# (hostDemo renders two views of each frame), and none outside it (#293))
SequenceCase = collections.namedtuple(
    'SequenceCase', 'name args frames env input_frame time_domain sequence_frames kept')
SEQUENCE_CASES = [
    SequenceCase('defaults (Input Frame 1, Output Offset 0)', [], [0, 1, 2, 3, 4], None, 1, [1, 3],
                 [None, 0, 1, 2, None], True),
    SequenceCase('Input Frame 2, Output Offset 3', ['-s', 'Input Frame=2', '-s', 'Output Offset=3'],
                 [4, 5, 6, 7, 8], None, 2, [5, 7], [None, 0, 1, 2, None], True),
    SequenceCase('2 frames, Input Frame 5, Output Offset -5',
                 ['-s', 'Frames=2', '-s', 'Input Frame=5', '-s', 'Output Offset=-5'], [0, 1, 2],
                 None, 5, [0, 1], [0, 1, None], True),
    SequenceCase('results not kept', ['-s', 'Input Frame=2', '-s', 'Output Offset=3'],
                 [4, 5, 6, 7, 8], OVER_LIMIT, 2, [5, 7], [None, 0, 1, 2, None], False),
]

STATUS_EDIT = 'eu.gmic.UserFileStatusEdit'
STATUS_DOWN = 'eu.gmic.UserFileStatusDown'
STATUS_KEEP = 'eu.gmic.UserFileStatusKeep'
# User File Status Color: its render (Tint) and its colors' values, after a status whose colors
# G'MIC-Qt ignores (their defaults)
STATUS_COLOR = 'eu.gmic.UserFileStatusColor'
STATUS_COLOR_TINT = (10 / 255.0, 20 / 255.0, 30 / 255.0)
STATUS_COLOR_KEPT = {'Tint': list(STATUS_COLOR_TINT), 'Alpha': [10 / 255.0, 20 / 255.0, 30 / 255.0, 40 / 255.0]}
# (#231) User File Status Keep's edits of a parameter of each type but Steps, which its status
# sets to 7 (Flag keeps its default, on), and the values that the parameters must have after them
KEEP_EDITS = ['-s', 'Level=0.6', '-s', 'Pick=2', '-s', 'Tint=0.2,0.4,0.6', '-s', 'Spot=40,30',
              '-s', 'Label=edited', '-s', 'Path=edited.txt', '-s', 'Folder=edited']
KEEP_VALUES = {'Level': 0.6, 'Steps': 7, 'Pick': 2, 'Flag': True, 'Tint': [0.2, 0.4, 0.6],
               'Spot': [40.0, 30.0], 'Label': 'edited', 'Path': 'edited.txt', 'Folder': 'edited'}
# (#254) the text that User File Status Text's status gives each of its texts, as the status has it
# (STATUS_TEXT_RAW), and as a text() decodes it (STATUS_TEXT)
STATUS_TEXT_RAW = r'a\nb\tc\\d\"e'
STATUS_TEXT = 'a\nb\tc\\d"e'
RANDOMIZED_PLUGIN = 'eu.gmic.UserFileRandomized'
RANDOMIZE_PARAM = 'RandomizeParameters'
STATUS_CASES = (
    # the initial states: Amount and the note before it hidden, Echo disabled; other hosts show
    # and enable every parameter of such a filter
    StatusCase(STATUS_EDIT, [], True, (0.2, 0.0, 0.3), {},
               {'Amount': True, 'note': True, 'Echo': False, 'Tail': False}, {'Echo': False}, 0),
    StatusCase(STATUS_EDIT, [], False, (0.2, 0.0, 0.3), {},
               {'Amount': False, 'note': False, 'Echo': False}, {'Echo': True}, 0),
    # Mode On: the status shows Amount (and its note) and enables Echo, gives Echo Amount's value
    # and Tail 7
    StatusCase(STATUS_EDIT, ['-s', 'Mode=1'], True, (0.2, 0.2, 0.7),
               {'Echo': 0.2, 'Tail': 7},
               {'Amount': False, 'note': False, 'Echo': False, 'Tail': False}, {'Echo': True}, 1),
    # the values without the visibilities on other hosts
    StatusCase(STATUS_EDIT, ['-s', 'Mode=1'], False, (0.2, 0.2, 0.7),
               {'Echo': 0.2, 'Tail': 7}, {'Amount': False, 'note': False}, {'Echo': True}, 1),
    # Mode Off again: a status without visibilities gives every parameter its initial state; the
    # values stay
    StatusCase(STATUS_EDIT, ['-s', 'Mode=1', '-s', 'Mode=0'], True, (0.2, 0.2, 0.7),
               {'Echo': 0.2, 'Tail': 7},
               {'Amount': True, 'note': True, 'Echo': False}, {'Echo': False}, 2),
    # "+": Level gives its visibility to the note after it; "_1" disables Other
    StatusCase(STATUS_DOWN, ['-s', 'Mode=1'], True, (0.5, 0.0, 0.1), {},
               {'Level': True, 'note': True, 'Other': False}, {'Other': False}, 1),
    # then 2 values and visibilities for 3 parameters: ignored (both logged), the states stay
    StatusCase(STATUS_DOWN, ['-s', 'Mode=1', '-s', 'Mode=0'], True, (0.5, 0.0, 0.1), {},
               {'Level': True, 'note': True, 'Other': False}, {'Other': False}, 2,
               (render_plugins.STATUS_MISMATCH, VISIBILITY_MISMATCH)),
    # visibility markers in the main command only: every parameter shown, as #170
    StatusCase('eu.gmic.UserFileStatusMainOnly', ['-s', 'A=0.3'], True, (0.3, 0.0, 0.0), {},
               {'A': False, 'B': False}, {'B': True}, 1),
    # a status list held in a variable (status=\{...}, u $status)
    StatusCase('eu.gmic.UserFileStatusVariable', ['-s', 'A=0.3'], False, (0.3, 0.0, 0.7),
               {'B': 7}, {}, {}, 1),
    # "u {expr}" is no status list: an edit runs nothing
    StatusCase('eu.gmic.UserFileStatusExpression', ['-s', 'A=0.3'], True, (0.3, 0.0, 0.0),
               {}, {}, {}, 0),
    # no edit: only the render applies the status of its preview, in its own copy of the values
    # (Steps 7, Flag on); the parameters keep theirs
    StatusCase(STATUS_KEEP, [], True, (0.25, 1.0, 0.7), {'Steps': 3, 'Flag': True}, {}, {}, 0),
    # Mode Keep, after each edit: "{}" keeps each parameter's value (the edits'), "{7}" sets Steps;
    # every parameter keeps its initial state (shown and enabled)
    StatusCase(STATUS_KEEP, KEEP_EDITS, True, (0.6, 1.0, 0.7), dict(KEEP_VALUES, Mode=0),
               {p: False for p in KEEP_VALUES}, {p: True for p in list(KEEP_VALUES) + ['Mode']},
               len(KEEP_EDITS) // 2),
    # Mode Visibility: the values stay, and every other parameter is hidden or disabled, but the
    # point Spot, which stays shown and enabled (Parameter::followsStatus)
    StatusCase(STATUS_KEEP, KEEP_EDITS + ['-s', 'Mode=1'], True, (0.6, 1.0, 0.7),
               dict(KEEP_VALUES, Mode=1),
               {'Level': True, 'Pick': True, 'Tint': True, 'Label': True, 'Folder': True,
                'Steps': False},
               {'Steps': False, 'Flag': False, 'Spot': True, 'Path': False},
               len(KEEP_EDITS) // 2 + 1),
    # (#254) a text() decodes the escape sequences of the status's value (single-line or
    # multi-line); a file(), a folder() and a value() keep them
    StatusCase('eu.gmic.UserFileStatusText', ['-s', 'Mode=1'], False, (0.0, 0.0, 1.0),
               {'Label': STATUS_TEXT, 'Lines': STATUS_TEXT, 'Path': STATUS_TEXT_RAW,
                'Folder': STATUS_TEXT_RAW, 'Constant': STATUS_TEXT_RAW}, {}, {}, 1),
    # a color with a channel that is not an integer keeps its value (G'MIC-Qt's
    # ColorParameter::setValue()); a fourth value of a color without alpha is ignored, and a color
    # with alpha that gets 3 values is clamped and opaque
    StatusCase(STATUS_COLOR, ['-s', 'Mode=1'], False, STATUS_COLOR_TINT, STATUS_COLOR_KEPT, {}, {}, 1),
    StatusCase(STATUS_COLOR, ['-s', 'Mode=2'], False, STATUS_COLOR_TINT, STATUS_COLOR_KEPT, {}, {}, 1),
    StatusCase(STATUS_COLOR, ['-s', 'Mode=3'], False, STATUS_COLOR_TINT, STATUS_COLOR_KEPT, {}, {}, 1),
    StatusCase(STATUS_COLOR, ['-s', 'Mode=4'], False, (1 / 255.0, 2 / 255.0, 3 / 255.0),
               {'Tint': [1 / 255.0, 2 / 255.0, 3 / 255.0], 'Alpha': [1.0, 0.0, 3 / 255.0, 1.0]}, {}, {}, 1),
    # a press's status hides Hidden Level ("_0")
    StatusCase('eu.gmic.UserFileStatusVisibility', ['-s', 'Hide'], True, (0.6, 0.0, 1.0),
               {'Hidden Level': 0.6}, {'Hidden Level': True}, {}, 1),
    # G'MIC-Qt's _randomized: 1 for the run after a press of Randomize, 0 for the run after an
    # edit, also one that follows a press, and for the render (red)
    StatusCase(RANDOMIZED_PLUGIN, ['-s', RANDOMIZE_PARAM], False, (0.0, 0.1, 0.0),
               {'Randomized': 1}, {}, {}, 1),
    StatusCase(RANDOMIZED_PLUGIN, ['-s', 'Level=0.5'], False, (0.0, 0.0, 0.0),
               {'Randomized': 0}, {}, {}, 1),
    StatusCase(RANDOMIZED_PLUGIN, ['-s', RANDOMIZE_PARAM, '-s', 'Level=0.5'], False, (0.0, 0.0, 0.0),
               {'Randomized': 0}, {}, {}, 2),
)


def update_file_name():
    """Returns the name of G'MIC's update file for gmic_sources.txt's GMICVER (gmic_version.sh).

    Returns:
        update<major><minor><patch>.gmic, e.g. update410.gmic for G'MIC 4.1.0.

    Raises:
        subprocess.CalledProcessError: gmic_version.sh found no GMICVER in gmic_sources.txt.
        ValueError: GMICVER is not <major>.<minor>.<patch>.
    """
    sources = os.path.join(TOP, 'gmic_sources.txt')
    version = subprocess.run(['sh', os.path.join(TOP, '.github', 'workflows', 'gmic_version.sh'), sources],
                             stdout=subprocess.PIPE, check=True, universal_newlines=True).stdout.strip()
    match = re.fullmatch(r'(\d+)\.(\d+)\.(\d+)', version)
    if not match:
        raise ValueError('GMICVER is "%s", not <major>.<minor>.<patch>' % version)
    return 'update%s.gmic' % ''.join(match.groups())


def install_user_file(work, text, name):
    """Makes work/home/.config/gmic hold only a filter file with the given name and text.

    Args:
        work: the work directory (render_plugins.render() sets HOME to work/home).
        text: the contents of the filter file.
        name: its name: gmic_ofx.gmic, G'MIC's update file (update_file_name()), or USER_SOURCE
            for the user source, work/home/.gmic, which the plug-in reads after the built-in
            filters (then work/home/.config/gmic is left empty).
    """
    home = os.path.join(work, 'home')
    rc_dir = os.path.join(home, '.config', 'gmic')
    shutil.rmtree(rc_dir, ignore_errors=True)
    os.makedirs(rc_dir)
    path = os.path.join(home, '.gmic') if name == USER_SOURCE else os.path.join(rc_dir, name)
    with open(path, 'w', encoding='latin-1', newline='') as f:
        f.write(text)


def first_render(report):
    """The first render of a parsed report.json (hostDemo --report), an empty dict if none."""
    renders = (report or {}).get('renders') or []
    return renders[0] if renders else {}


def source_rod(render):
    """Source's region of definition ([x1, y1, x2, y2]) in a render of a report, [] if none."""
    return ((render.get('inputs') or {}).get('Source') or {}).get('regionOfDefinition') or []


def output_rod(render):
    """The output's region of definition ([x1, y1, x2, y2]) in a render of a report, [] if none."""
    return (render.get('regionOfDefinition') or {}).get('rod') or []


def source_par(report):
    """Source's pixel aspect ratio in a parsed report.json, 1 if none."""
    return (((report.get('clipPreferences') or {}).get('clips') or {}).get('Source') or {}).get(
        'pixelAspectRatio') or 1.0


def expected_rod(src, par, width, height, pos):
    """The canonical region of definition of a result of width x height pixels.

    Args:
        src: Source's region of definition [x1, y1, x2, y2].
        par: the pixel aspect ratio.
        width: the result's width in pixels.
        height: the result's height in pixels.
        pos: the result's position, as in GEOMETRY_CASES: the pos(x,y) of a layout's result, in
            pixels from Source's top-left corner (y down), or AT_SOURCE_BOTTOM (Source's
            bottom-left corner).

    Returns:
        [x1, y1, x2, y2].
    """
    if pos == AT_SOURCE_BOTTOM:
        x1, y1 = src[0], src[1]
    else:
        x1, y1 = src[0] + pos[0] * par, src[3] - pos[1] - height
    return [x1, y1, x1 + width * par, y1 + height]


def check_split(report, directory):
    """Checks an output whose top half is opaque red and bottom half opaque green (SPLIT).

    Args:
        report: the parsed report.json of the render.
        directory: the render's directory, with its output files.

    Returns:
        A list of problems, empty if every row of the output file (bottom row first) has its color.
    """
    output = first_render(report).get('output') or {}
    files = [f for f in output.get('files') or [] if not f.endswith('.alpha.pfm')]
    image = render_plugins.read_pfm(os.path.join(directory, files[0])) if files else None
    if not image or image[2] != 3:
        return ['no RGB output file (%s)' % output.get('files')]
    width, height, _, values = image
    problems = []
    for row in range(height):
        # (PFM: bottom row first)
        expected = (0.0, 1.0, 0.0) if row < height // 2 else (1.0, 0.0, 0.0)
        pixels = values[row * width * 3:(row + 1) * width * 3]
        if any(abs(v - expected[k % 3]) > TOLERANCE for k, v in enumerate(pixels)):
            problems.append('row %d from the bottom (of %d) is not %s' % (row, height, expected))
            break
    lows, highs = output.get('min') or [], output.get('max') or []
    if len(lows) < 4 or len(highs) < 4 or None in (lows[3], highs[3]) or min(lows[3], highs[3]) < 1.0 - TOLERANCE:
        problems.append('not opaque (alpha in %s, %s)' % (lows[3:4], highs[3:4]))
    return problems


def check_output(report, expected):
    """Checks that the first output of a render has every pixel of the expected color.

    Args:
        report: the parsed report.json of the render (hostDemo --report).
        expected: the RGB value of every output pixel.

    Returns:
        A list of problems, empty if the output is right.
    """
    output = first_render(report).get('output') or {}
    if not output.get('files'):
        return ['no output file in the report']
    width, height = output.get('w') or 0, output.get('h') or 0
    if width * height <= 0:
        return ['empty output (%sx%s)' % (width, height)]
    problems = []
    lows, highs = output.get('min') or [], output.get('max') or []
    for c, value in enumerate(expected):
        if c >= len(lows) or c >= len(highs) or lows[c] is None or highs[c] is None:
            problems.append('no channel %d in the output (%s)' % (c, output.get('comps')))
        elif abs(lows[c] - value) > TOLERANCE or abs(highs[c] - value) > TOLERANCE:
            problems.append('channel %d is in [%g, %g], expected %g'
                            % (c, lows[c], highs[c], value))
    return problems


def check_padded(report, color):
    """Checks an output with a part of an opaque color and the rest transparent black.

    Args:
        report: the parsed report.json of the render.
        color: the RGBA value of the result's pixels.

    Returns:
        A list of problems, empty if every channel goes from 0 to its value in color.
    """
    renders = report.get('renders') or []
    output = (renders[0].get('output') if renders else None) or {}
    lows, highs = output.get('min') or [], output.get('max') or []
    if len(lows) < 4 or len(highs) < 4 or None in lows[:4] or None in highs[:4]:
        return ['no RGBA output (%s, %s)' % (lows, highs)]
    expected = [(0.0, v) for v in color]
    return ['channel %d is in [%g, %g], expected [%g, %g]' % (c, lows[c], highs[c], lo, hi)
            for c, (lo, hi) in enumerate(expected)
            if abs(lows[c] - lo) > TOLERANCE or abs(highs[c] - hi) > TOLERANCE]


def large_source_render(host, plugins, work, pid, args):
    """Renders a plug-in on a LARGE_SOURCE Source made by hostDemo.

    Args:
        host: the path of hostDemo.
        plugins: the directory with GMIC.ofx.bundle.
        work: the work directory, with the user file installed.
        pid: the plug-in id.
        args: more hostDemo arguments (-s name=value).

    Returns:
        (problem, log, first render of the report, Source's RoD, Source's size in pixels, PAR);
        problem is None if it rendered.
    """
    result = render_plugins.render(host, LARGE_SOURCE_ARGS + args, plugins, work, TIMEOUT, (pid, CONTEXT, []))
    problem, errors, log = result.problem, result.errors, result.log
    if problem:
        return '%s %s' % (problem, ' '.join(errors)), log, {}, [], (0, 0), 1.0
    report = result.report
    first = first_render(report)
    src = source_rod(first)
    par = source_par(report)
    if len(src) != 4:
        return 'no region of definition of Source', log, first, [], (0, 0), par
    return None, log, first, src, (round((src[2] - src[0]) / par), round(src[3] - src[1])), par


def check_max_color(first, color):
    """Checks that the output's maximum is color (a result in a transparent margin).

    Args:
        first: the first render of the report.
        color: the RGBA value of the result's pixels.

    Returns:
        A list of problems.
    """
    highs = (first.get('output') or {}).get('max') or []
    if len(highs) < 4 or None in highs[:4]:
        return ['no RGBA output']
    return ['channel %d: maximum %g, expected %g' % (c, highs[c], v)
            for c, v in enumerate(color) if abs(highs[c] - v) > TOLERANCE]


def check_large_sources(host, plugins, work):
    """Renders ROTATE_PLUGIN, PERCENT_PLUGIN and FRAME_MAX_PLUGIN on a LARGE_SOURCE Source.

    The rotations (ROTATE_ANGLES) and percentages (PERCENTS) are refined with thin probes, within
    a pixel, with a 1-pixel margin on the right and top sides: the output is the result's size
    plus 0 to 2 pixels, at Source's bottom-left corner (they have no position of their own), with
    no warning. The frame in percent of
    max(w,h) and the size in sqrt(W*H) (AREA_PLUGIN) are confirmed at full size: exact.
    GENERATOR_PLUGIN, 2 s on every probe, is measured at full size after the first two small
    probes (#228), within the 10 s budget, which six probes would exceed (about 6 s).

    Args:
        host: the path of hostDemo.
        plugins: the directory with GMIC.ofx.bundle.
        work: the work directory, with the user file installed.

    Returns:
        A list of problems, empty if every render is right.
    """
    problems = []
    for angle in ROTATE_ANGLES:
        name = '%s Angle=%g' % (ROTATE_PLUGIN, angle)
        problem, log, first, src, (width, height), par = large_source_render(
            host, plugins, work, ROTATE_PLUGIN, ['-s', 'Angle=%g' % angle])
        if problem:
            problems.append('%s: %s' % (name, problem))
            continue
        if GEOMETRY_WARNING in log:
            problems.append('%s: the result does not match the output' % name)
        if REFINED_NOTE not in log:
            problems.append('%s: no refinement with thin probes' % name)
        problems += ['%s: %s' % (name, p) for p in check_max_color(first, (1.0, 128 / 255.0, 0.0, 1.0))]
        # CImg's get_rotate, on Source's pixels
        c, s = abs(math.cos(math.radians(angle))), abs(math.sin(math.radians(angle)))
        rw = round(1 + c * (width - 1) + s * (height - 1))
        rh = round(1 + s * (width - 1) + c * (height - 1))
        output = first.get('output') or {}
        w, h = output.get('w') or 0, output.get('h') or 0
        # (rw, rh in double precision: CImg's float may round 1 pixel the other way)
        if not (rw - 1 <= w <= rw + 2 and rh - 1 <= h <= rh + 2):
            problems.append('%s: the output is %sx%s, expected %dx%d plus at most 2 pixels'
                            % (name, w, h, rw, rh))
        rod = output_rod(first)
        # (no position of its own: at Source's bottom-left corner, the margin at the top, #238)
        if len(rod) != 4 or abs(rod[0] - src[0]) > ROD_TOLERANCE or abs(rod[1] - src[1]) > ROD_TOLERANCE:
            problems.append("%s: the region of definition %s doesn't start at Source's bottom-left corner %s"
                            % (name, rod, src))
    for percent in PERCENTS:
        name = '%s Percent=%g' % (PERCENT_PLUGIN, percent)
        problem, log, first, src, (width, height), par = large_source_render(
            host, plugins, work, PERCENT_PLUGIN, ['-s', 'Percent=%g' % percent])
        if problem:
            problems.append('%s: %s' % (name, problem))
            continue
        if GEOMETRY_WARNING in log:
            problems.append('%s: the result does not match the output' % name)
        problems += ['%s: %s' % (name, p) for p in check_max_color(first, (128 / 255.0, 0.0, 1.0, 1.0))]
        pw, ph = width * percent / 100, height * percent / 100
        output = first.get('output') or {}
        w, h = output.get('w') or 0, output.get('h') or 0
        if not (math.floor(pw) <= w <= math.ceil(pw) + 2 and math.floor(ph) <= h <= math.ceil(ph) + 2):
            problems.append('%s: the output is %sx%s, expected %gx%g plus at most 2 pixels' % (name, w, h, pw, ph))
        rod = output_rod(first)
        if len(rod) != 4 or abs(rod[0] - src[0]) > ROD_TOLERANCE or abs(rod[1] - src[1]) > ROD_TOLERANCE:
            problems.append("%s: the region of definition %s doesn't start at Source's bottom-left corner %s"
                            % (name, rod, src))
    for pid, (sx, sy), pos, color in LARGE_EXACT_CASES:
        problem, log, first, src, (width, height), par = large_source_render(host, plugins, work, pid, [])
        if problem:
            problems.append('%s on the large Source: %s' % (pid, problem))
            continue
        ew, eh = round(width * sx), round(height * sy)
        output = first.get('output') or {}
        if (output.get('w'), output.get('h')) != (ew, eh):
            problems.append('%s on the large Source: the output is %sx%s, expected %dx%d exactly (no margin)'
                            % (pid, output.get('w'), output.get('h'), ew, eh))
        rod = output_rod(first)
        expected = expected_rod(src, par, ew, eh, pos)
        if len(rod) != 4 or any(abs(r - e) > ROD_TOLERANCE for r, e in zip(rod, expected)):
            problems.append('%s on the large Source: the region of definition is %s, expected %s' % (pid, rod, expected))
        if GEOMETRY_WARNING in log or REFINED_NOTE in log or CONFIRMED_NOTE in log:
            problems.append('%s on the large Source: a warning, refined or confirmed (expected exact)' % pid)
        problems += ['%s on the large Source: %s' % (pid, p) for p in check_output({'renders': [first]}, color)]
    # not affine (sqrt(W*H)), and a weak product (W*H/1024): confirmed at full size, exact
    for pid, size_of in ((AREA_PLUGIN, lambda w, h: round(math.sqrt(w * h))), (PRODUCT_PLUGIN, lambda w, h: round(w * h / 1024))):
        problem, log, first, src, (width, height), par = large_source_render(host, plugins, work, pid, [])
        if problem:
            problems.append('%s: %s' % (pid, problem))
            continue
        aw = size_of(width, height)
        output = first.get('output') or {}
        if (output.get('w'), output.get('h')) != (aw, height):
            problems.append('%s: the output is %sx%s, expected %dx%d' % (pid, output.get('w'), output.get('h'), aw, height))
        if GEOMETRY_WARNING in log or CONFIRMED_NOTE not in log:
            problems.append('%s: a warning, or not confirmed at full size' % pid)
    problem, log, first, src, (width, height), par = large_source_render(host, plugins, work, FRAME_MAX_PLUGIN, [])
    if problem:
        return problems + ['%s: %s' % (FRAME_MAX_PLUGIN, problem)]
    s = round(0.1 * max(width + 2, height + 2))
    fw, fh = width + 2 + 2 * s, height + 2 + 2 * s
    output = first.get('output') or {}
    if (output.get('w'), output.get('h')) != (fw, fh):
        problems.append('%s: the output is %sx%s, expected %dx%d'
                        % (FRAME_MAX_PLUGIN, output.get('w'), output.get('h'), fw, fh))
    if GEOMETRY_WARNING in log:
        problems.append('%s: the result does not match the output' % FRAME_MAX_PLUGIN)
    if CONFIRMED_NOTE not in log:
        problems.append('%s: not confirmed at full size' % FRAME_MAX_PLUGIN)
    report = {'renders': [first]}
    problems += ['%s: %s' % (FRAME_MAX_PLUGIN, p) for p in check_output(report, (0.0, 128 / 255.0, 1.0, 1.0))]
    # a generator: three probes (about 6 s), not six (12 s, past the 10 s budget)
    problem, log, first, src, (width, height), par = large_source_render(host, plugins, work, GENERATOR_PLUGIN, [])
    if problem:
        return problems + ['%s: %s' % (GENERATOR_PLUGIN, problem)]
    if GENERATOR_NOTE not in log:
        problems.append('%s: not measured at full size after two small probes' % GENERATOR_PLUGIN)
    if TIMEOUT_NOTE in log or GEOMETRY_WARNING in log:
        problems.append('%s: the prediction timed out, or the result does not match the output' % GENERATOR_PLUGIN)
    output = first.get('output') or {}
    if (output.get('w'), output.get('h')) != (width, height):
        problems.append('%s: the output is %sx%s, expected %dx%d'
                        % (GENERATOR_PLUGIN, output.get('w'), output.get('h'), width, height))
    return problems


def check_timeout(host, plugins, work):
    """Renders SLOW_PLUGIN at frames 0 and 1: the prediction times out once, then is skipped.

    Args:
        host: the path of hostDemo.
        plugins: the directory with GMIC.ofx.bundle.
        work: the work directory, with the user file installed.

    Returns:
        A list of problems, empty if both frames have Source's size, the first prediction timed
        out, and the second query didn't try again (the timeout is remembered).
    """
    result = render_plugins.render(host, [], plugins, work, TIMEOUT, (SLOW_PLUGIN, CONTEXT, ['Source']), frame='0,1')
    problem, errors, log = result.problem, result.errors, result.log
    if problem:
        return ['%s: %s %s' % (SLOW_PLUGIN, problem, ' '.join(errors))]
    problems = []
    if TIMEOUT_NOTE not in log:
        problems.append('the prediction did not time out')
    if RECENT_TIMEOUT_NOTE not in log:
        problems.append('the timeout was not remembered for the next query')
    for r in result.report.get('renders') or []:
        output = r.get('output') or {}
        if (output.get('w'), output.get('h')) != (render_plugins.INPUT_WIDTH, render_plugins.INPUT_HEIGHT):
            problems.append('at time %s, the output is %sx%s, not Source\'s size' % (r.get('time'), output.get('w'), output.get('h')))
    return ['%s: %s' % (SLOW_PLUGIN, p) for p in problems]


def check_unpredicted(host, plugins, work):
    """Renders the UNPREDICTED_CASES at frames 0 and 1: renders without a prediction (#228).

    Their prediction fails or times out, so the first render's region of definition is Source's:
    its output keeps Source's size, cropped, with the warning that the size could not be
    predicted, which tells to raise Size Prediction Limit after a timeout only. hostDemo renders
    two views per frame: the other renders (frame 0's second view, frame 1's views) get the
    geometry that the first render found, twice Source's size at its bottom-left corner, without
    a warning (one in the log). After a timeout, they come within the 30 s in which the plug-in
    doesn't try again: their size shows that the cache is looked up first.

    Args:
        host: the path of hostDemo.
        plugins: the directory with GMIC.ofx.bundle.
        work: the work directory, with the user file installed.

    Returns:
        A list of problems.
    """
    problems = []
    src_w, src_h = render_plugins.INPUT_WIDTH, render_plugins.INPUT_HEIGHT
    for pid, note, hints in UNPREDICTED_CASES:
        result = render_plugins.render(host, [], plugins, work, TIMEOUT, (pid, CONTEXT, ['Source']), frame='0,1')
        problem, errors, log = result.problem, result.errors, result.log
        if problem:
            problems.append('%s: %s %s' % (pid, problem, ' '.join(errors)))
            continue
        found = []
        if note not in log:
            found.append('the prediction did not fail or time out (no "%s")' % note)
        if UNPREDICTED_WARNING not in log:
            found.append('no warning that the size could not be predicted')
        if (LIMIT_HINT in log) != hints:
            found.append('the warning %s to raise Size Prediction Limit' % ('does not tell' if hints else 'tells'))
        if log.count(GEOMETRY_WARNING) != 1:
            found.append('%d warnings that the result does not match the output, expected 1 (the first render)'
                         % log.count(GEOMETRY_WARNING))
        renders = (result.report or {}).get('renders') or []
        if len(renders) < 2:
            found.append('%d renders, expected at least 2' % len(renders))
        for k, r in enumerate(renders):
            width, height = (src_w, src_h) if k == 0 else (2 * src_w, 2 * src_h)
            name = 'render %d (time %s, view %s)' % (k, r.get('time'), r.get('view'))
            output = r.get('output') or {}
            if (output.get('w'), output.get('h')) != (width, height):
                found.append('%s: the output is %sx%s, expected %dx%d'
                             % (name, output.get('w'), output.get('h'), width, height))
            rod = output_rod(r)
            src = source_rod(r)
            if len(src) != 4:
                found.append('%s: no region of definition of Source' % name)
                continue
            expected = expected_rod(src, (src[2] - src[0]) / src_w, width, height, AT_SOURCE_BOTTOM)
            if len(rod) != 4 or any(abs(a - e) > ROD_TOLERANCE for a, e in zip(rod, expected)):
                found.append('%s: the region of definition is %s, expected %s' % (name, rod, expected))
            found += ['%s: %s' % (name, p) for p in check_output({'renders': [r]}, UNPREDICTED_COLOR)]
        problems += ['%s: %s' % (pid, p) for p in found]
    return problems


def check_prediction_limit(host, plugins, work):
    """Renders User File Probe Slow with LIMIT_ARGS: its prediction ends within the node's limit.

    Every render (frame 0, two views) must output twice Source's size, without a timeout or a
    warning.

    Args:
        host: the path of hostDemo.
        plugins: the directory with GMIC.ofx.bundle.
        work: the work directory, with the user file installed.

    Returns:
        A list of problems.
    """
    pid = 'eu.gmic.UserFileProbeSlow'
    name = '%s %s' % (pid, ' '.join(LIMIT_ARGS))
    result = render_plugins.render(host, LIMIT_ARGS, plugins, work, TIMEOUT, (pid, CONTEXT, ['Source']))
    problem, errors, log = result.problem, result.errors, result.log
    if problem:
        return ['%s: %s %s' % (name, problem, ' '.join(errors))]
    problems = []
    if TIMEOUT_NOTE in log or GEOMETRY_WARNING in log:
        problems.append('the prediction timed out, or the result does not match the output')
    renders = (result.report or {}).get('renders') or []
    if not renders:
        problems.append('no render')
    for k, r in enumerate(renders):
        output = r.get('output') or {}
        expected = (2 * render_plugins.INPUT_WIDTH, 2 * render_plugins.INPUT_HEIGHT)
        if (output.get('w'), output.get('h')) != expected:
            problems.append('render %d: the output is %sx%s, expected %dx%d'
                            % (k, output.get('w'), output.get('h'), expected[0], expected[1]))
    return ['%s: %s' % (name, p) for p in problems]


def check_opaque_timeout(host, plugins, work):
    """Checks that a timeout of the channel probe on an opaque Source is the prediction's too.

    User File Probe Slow, slower than the Size Prediction Limit on the probes, on an input that
    hostDemo says is opaque: the run that finds whether the output is opaque (getClipPreferences)
    is the size prediction's first probe, so it must time out once, not once for each.

    Args:
        host: the path of hostDemo.
        plugins: the directory with GMIC.ofx.bundle.
        work: the work directory, with the user file installed.

    Returns:
        A list of problems.
    """
    pid = 'eu.gmic.UserFileProbeSlow'
    name = '%s on Source#opaque' % pid
    args = ['-i', 'Source=file:../input.pfm#opaque']
    result = render_plugins.render(host, args, plugins, work, TIMEOUT, (pid, CONTEXT, []))
    if result.problem:
        return ['%s: %s %s' % (name, result.problem, ' '.join(result.errors))]
    timeouts = sum(1 for line in result.log.splitlines() if TIMEOUT_NOTE in line)
    if timeouts != 1:
        return ['%s: %d timeouts in the log, expected 1' % (name, timeouts)]
    return []


def check_no_multires(host, plugins, work):
    """Renders results of another size without multi-resolution, on each of NO_MULTIRES_HOSTS.

    User File Larger (Resize Mode Dynamic) and User File Smaller (Fixed) must then be resized to
    the image that the plug-in gets, as before #175: with OFX_GMIC_MULTIRES=0, Source's size and
    region of definition; on hostDemo --ofx11, those of its project frame, to which it pads
    Source. Each output must be uniform, with no warning or note of a refined or confirmed
    prediction. On --ofx11, the size and region of definition are the host's own (they check that
    it is still such a host, not the plug-in): the uniform output and the absence of notes test
    the plug-in.

    Args:
        host: the path of hostDemo.
        plugins: the directory with GMIC.ofx.bundle.
        work: the work directory, with the user file installed.

    Returns:
        A list of problems.
    """
    problems = []
    for nm_host in NO_MULTIRES_HOSTS:
        for pid, args, color in (('eu.gmic.UserFileLarger', [], (1.0, 0.0, 0.0, 1.0)),
                                 ('eu.gmic.UserFileSmaller', ['-s', 'Resize Mode=0'], (0.0, 1.0, 0.0, 1.0))):
            name = '%s %s without multi-resolution (%s)' % (pid, ' '.join(args), nm_host.name)
            result = render_plugins.render(host, nm_host.args + args, plugins, work, TIMEOUT,
                                           (pid, CONTEXT, ['Source']), extra_env=nm_host.env)
            problem, errors, log = result.problem, result.errors, result.log
            if problem:
                problems.append('%s: %s %s' % (name, problem, ' '.join(errors)))
                continue
            report = result.report
            profile = (report.get('host') or {}).get('profile')
            if profile != nm_host.profile:
                problems.append("%s: the host's profile is %s, not %s" % (name, profile, nm_host.profile))
            problems += ['%s: %s' % (name, p) for p in check_output(report, color)]
            first = first_render(report)
            output = first.get('output') or {}
            rod = output_rod(first)
            # the expected size and region of definition: Source's, or the host's frame
            if nm_host.frame is None:
                what = "Source's"
                size = (render_plugins.INPUT_WIDTH, render_plugins.INPUT_HEIGHT)
                expected_rod = source_rod(first)
            else:
                what = "the project frame's"
                size, expected_rod = nm_host.frame
            if (output.get('w'), output.get('h')) != size:
                problems.append('%s: the output is %sx%s, not %s size %dx%d'
                                % (name, output.get('w'), output.get('h'), what, size[0], size[1]))
            if len(expected_rod) != 4:
                problems.append('%s: no region of definition of Source' % name)
            elif rod != expected_rod:
                problems.append('%s: the region of definition is %s, not %s %s'
                                % (name, rod, what, expected_rod))
            if GEOMETRY_WARNING in log or REFINED_NOTE in log or CONFIRMED_NOTE in log:
                problems.append('%s: a warning, or a note of a refined or confirmed prediction' % name)
    return problems


def check_scaled_geometry(host, plugins, work):
    """Renders User File Larger and User File Shifted at render scales 1 and RENDER_SCALE.

    On a Source that hostDemo makes in canonical coordinates: at RENDER_SCALE, the output must be
    the scale-1 output times RENDER_SCALE. Larger (no position of its own) must be at Source's
    bottom-left corner, its canonical region of definition the scale-1 one; Shifted's pos(10,20) is
    in pixels of the image that G'MIC gets, so its offset from Source's top-left corner is twice the
    scale-1 one in canonical coordinates.

    Args:
        host: the path of hostDemo.
        plugins: the directory with GMIC.ofx.bundle.
        work: the work directory, with the user file installed.

    Returns:
        A list of problems.
    """
    problems = []
    for pid, pos_in_pixels in (('eu.gmic.UserFileLarger', False), ('eu.gmic.UserFileShifted', True)):
        renders = {}
        for scale in (1, RENDER_SCALE):
            name = '%s at scale %s' % (pid, scale)
            result = render_plugins.render(host, ['--scale', str(scale), '-i', 'Source=rod:0,0,160,120'], plugins,
                                           work, TIMEOUT, (pid, CONTEXT, []))
            problem, errors, log = result.problem, result.errors, result.log
            if problem:
                problems.append('%s: %s %s' % (name, problem, ' '.join(errors)))
                continue
            if GEOMETRY_WARNING in log:
                problems.append('%s: the result does not match the output' % name)
            renders[scale] = first_render(result.report)
        if len(renders) != 2:
            continue
        full, scaled = renders[1], renders[RENDER_SCALE]
        out1, out2 = full.get('output') or {}, scaled.get('output') or {}
        expected = (round((out1.get('w') or 0) * RENDER_SCALE), round((out1.get('h') or 0) * RENDER_SCALE))
        if (out2.get('w'), out2.get('h')) != expected:
            problems.append('%s at scale %s: the output is %sx%s, expected %dx%d'
                            % (pid, RENDER_SCALE, out2.get('w'), out2.get('h'), expected[0], expected[1]))
        rod1 = output_rod(full)
        rod2 = output_rod(scaled)
        src = source_rod(full)
        if len(rod1) != 4 or len(rod2) != 4 or len(src) != 4:
            problems.append('%s: no region of definition' % pid)
            continue
        if not pos_in_pixels and any(abs(a - b) > ROD_TOLERANCE for a, b in zip(rod1[:2], src[:2])):
            problems.append("%s at scale 1: the region of definition %s doesn't start at Source's bottom-left corner %s"
                            % (pid, rod1, src))
        # the same size in canonical coordinates; Shifted: the offset from Source's top-left corner
        # (the scale-1 pos) divided by RENDER_SCALE, pos being in pixels of the image that G'MIC gets
        want = list(rod1)
        if pos_in_pixels:
            dx1, dy1 = rod1[0] - src[0], src[3] - rod1[3]
            x1, y2 = src[0] + dx1 / RENDER_SCALE, src[3] - dy1 / RENDER_SCALE
            want = [x1, y2 - (rod1[3] - rod1[1]), x1 + (rod1[2] - rod1[0]), y2]
        if any(abs(a - b) > ROD_TOLERANCE for a, b in zip(rod2, want)):
            problems.append('%s at scale %s: the region of definition is %s, expected %s (%s at scale 1)'
                            % (pid, RENDER_SCALE, rod2, want, rod1))
    return problems


def check_geometry(host, plugins, work):
    """Renders each of GEOMETRY_CASES, and checks the output's size and region of definition.

    Args:
        host: the path of hostDemo.
        plugins: the directory with GMIC.ofx.bundle.
        work: the work directory, with the user file installed.

    Returns:
        A list of problems, empty if every output has the expected size, position and color.
    """
    problems = []
    for pid, args, geometry, color, warns, path, frame, env, note in GEOMETRY_CASES:
        name = '%s %s frame %s%s' % (pid, ' '.join(args), frame,
                                     ''.join(' %s=%s' % kv for kv in sorted((env or {}).items())))
        large = LARGE_SOURCE_ARGS[1] in args
        clips = [] if large or args is OFFSET_SOURCE else ['Source']
        result = render_plugins.render(host, args, plugins, work, TIMEOUT, (pid, CONTEXT, clips), frame=frame,
                                       extra_env=env)
        problem, errors, log = result.problem, result.errors, result.log
        if problem:
            problems.append('%s: %s %s' % (name, problem, ' '.join(errors)))
            continue
        if note and note not in log:
            problems.append('%s: no "%s" in the log' % (name, note))
        if REFINED_NOTE in log:
            problems.append('%s: refined with thin probes (expected %s)' % (name, path))
        if (CONFIRMED_NOTE in log) != (path == CONFIRMED):
            problems.append('%s: %s' % (name, 'not confirmed at full size' if path == CONFIRMED
                                        else 'confirmed at full size (expected %s)' % path))
        if (GEOMETRY_WARNING in log) != warns:
            problems.append('%s: %s' % (name, 'no warning that the result does not match the output'
                                        if warns else 'the result does not match the output'))
        report = result.report
        if isinstance(color, Padded):
            problems += ['%s: %s' % (name, p) for p in check_padded(report, color.color)]
        elif color == SPLIT:
            problems += ['%s: %s' % (name, p) for p in check_split(report, render_plugins.work_dir(work, pid))]
        else:
            problems += ['%s: %s' % (name, p) for p in check_output(report, color)]
        first = first_render(report)
        output = first.get('output') or {}
        # ([x1, y1, x2, y2] in canonical coordinates)
        rod = output_rod(first)
        src = source_rod(first)
        if len(src) != 4:
            problems.append('%s: no region of definition of Source' % name)
            continue
        if large:
            # (made by hostDemo: its pixel aspect ratio from the report)
            par = source_par(report)
            src_w, src_h = round((src[2] - src[0]) / par), round(src[3] - src[1])
        else:
            # Source's pixels: the file's (render scale 1), so the pixel aspect ratio is its RoD
            # width over its pixel width
            src_w, src_h = render_plugins.INPUT_WIDTH, render_plugins.INPUT_HEIGHT
            par = (src[2] - src[0]) / src_w
        sx, sy, pos = geometry
        width, height = round(src_w * sx), round(src_h * sy)
        expected = expected_rod(src, par, width, height, pos)
        if (output.get('w'), output.get('h')) != (width, height):
            problems.append('%s: the output is %sx%s, expected %dx%d'
                            % (name, output.get('w'), output.get('h'), width, height))
        if len(rod) != 4 or any(abs(r - e) > ROD_TOLERANCE for r, e in zip(rod, expected)):
            problems.append('%s: the region of definition is %s, expected %s (Source: %s)'
                            % (name, rod, expected, src))
    return problems


def render_all(host, plugins, work, runs):
    """Renders every plug-in of EXPECTED runs times, and checks their outputs.

    Args:
        host: the path of hostDemo.
        plugins: the directory with GMIC.ofx.bundle.
        work: the work directory, with the user file installed.
        runs: the number of renders of each plug-in.

    Returns:
        (problems, logs, seconds): a list of problems, the log of the first render of each
        plug-in, and the shortest render time of each plug-in (in seconds).
    """
    problems, logs, seconds = [], [], {}
    for pid in sorted(EXPECTED):
        for run in range(runs):
            result = render_plugins.render(host, [], plugins, work, TIMEOUT, (pid, CONTEXT, ['Source']))
            if run == 0:
                logs.append(result.log)
            if result.problem:
                problems.append('%s: %s %s' % (pid, result.problem, ' '.join(result.errors)))
                break
            seconds[pid] = min(result.seconds, seconds.get(pid, result.seconds))
            problems += ['%s: %s' % (pid, p) for p in check_output(result.report, EXPECTED[pid])]
    return problems, logs, seconds


def same_value(value, expected):
    """Is a parameter value of the report the expected one (numbers within TOLERANCE)?"""
    if isinstance(expected, bool) or isinstance(value, bool):
        return value is expected
    if isinstance(expected, (int, float)):
        return isinstance(value, (int, float)) and abs(value - expected) <= TOLERANCE
    if isinstance(expected, list):
        return (isinstance(value, list) and len(value) == len(expected) and
                all(same_value(v, e) for v, e in zip(value, expected)))
    return value == expected


def render_report(host, plugins, work, pid, host_args, output, extra_env=None, expected_log=(),
                  clips=('Source',)):
    """Renders a plug-in of the user file, and checks that its output is uniform.

    Args:
        host: the path of hostDemo.
        plugins: the directory with GMIC.ofx.bundle.
        work: the work directory, with the user file installed.
        pid: the plug-in id.
        host_args: hostDemo's arguments before the render (-s name=value...).
        output: the RGB value of every output pixel.
        extra_env: environment variables of the render, if any.
        expected_log: texts of log lines that are no problem (see render_plugins.render()).
        clips: the input clips that get the 160x120 input (none: hostDemo makes them).

    Returns:
        (problems, report, log): a list of problems, empty if the render gave the output, the
        parsed report.json (None if the render failed), and hostDemo's log.
    """
    result = render_plugins.render(host, host_args, plugins, work, TIMEOUT,
                                   (pid, CONTEXT, list(clips)), extra_env=extra_env,
                                   expected_log=expected_log)
    problem, errors, log = result.problem, result.errors, result.log
    if problem:
        return ['%s %s' % (problem, ' '.join(errors))], None, log
    return check_output(result.report, output), result.report, log


def check_buttons(host, plugins, work):
    """Renders each of BUTTON_CASES after the press of its button, and checks the result.

    Args:
        host: the path of hostDemo.
        plugins: the directory with GMIC.ofx.bundle.
        work: the work directory, with the user file installed.

    Returns:
        A list of problems, empty if every press gave the expected parameters and output.
    """
    problems = []
    for case in BUTTON_CASES:
        name = '%s, %s pressed' % (case.pid, case.button)
        button = case.button.split('@')[0]
        if case.large:
            name += ' on the large Source'
            source_args, clips = LARGE_SOURCE_ARGS, []
        else:
            source_args, clips = [], ['Source']
        found, report, _ = render_report(host, plugins, work, case.pid,
                                         source_args + case.args + ['-s', case.button],
                                         case.output, clips=clips)
        problems += ['%s: %s' % (name, p) for p in found]
        if report is None:
            continue
        params = report.get('params') or {}
        if (params.get(button) or {}).get('type') != PUSH_BUTTON:
            problems.append('%s: %s is not a push button (%s)'
                            % (name, button, params.get(button)))
        par = source_par(report)
        for param, expected in case.values.items():
            if expected == SPOT:
                expected = [0.6 * 160 * par, (1 - 0.4) * 120]
            value = (params.get(param) or {}).get('value')
            if not same_value(value, expected):
                problems.append('%s: %s is %r, expected %r' % (name, param, value, expected))
        for param, expected in case.exact.items():
            value = (params.get(param) or {}).get('value')
            if value != expected:
                problems.append('%s: %s is %r, expected exactly %r'
                                % (name, param, value, expected))
        for param, expected in case.keys.items():
            keys = (params.get(param) or {}).get('keys')
            if not same_value(keys, expected):
                problems.append('%s: the keys of %s are %r, expected %r'
                                % (name, param, keys, expected))
        for param, expected in case.secret.items():
            secret = (params.get(param) or {}).get('secret')
            if secret is not expected:
                problems.append('%s: %s has secret %r, expected %r'
                                % (name, param, secret, expected))
    return problems


def check_status(host, plugins, work):
    """Renders each of STATUS_CASES after its edits, and checks the result.

    Args:
        host: the path of hostDemo.
        plugins: the directory with GMIC.ofx.bundle.
        work: the work directory, with the user file installed.

    Returns:
        A list of problems, empty if the edits gave the expected parameters and output.
    """
    problems = []
    for case in STATUS_CASES:
        name = '%s, %s%s' % (case.pid, ' '.join(case.args) or 'no edit',
                             ', %s=1' % STATUS_VISIBILITY_VAR if case.visibility else '')
        extra_env = {STATUS_VISIBILITY_VAR: '1'} if case.visibility else None
        found, report, log = render_report(host, plugins, work, case.pid, case.args,
                                           case.output, extra_env, case.expected_log)
        problems += ['%s: no log line with %r' % (name, e) for e in case.expected_log
                     if e not in log]
        problems += ['%s: %s' % (name, p) for p in found]
        if report is None:
            continue
        runs = sum(1 for p in report.get('progress') or [] if p.get('id') == STATUS_PROGRESS_ID)
        if runs != case.runs:
            problems.append('%s: %d runs for the status, expected %d' % (name, runs, case.runs))
        params = report.get('params') or {}
        for flag, expectations in (('value', case.values), ('secret', case.secret),
                                   ('enabled', case.enabled)):
            for param, expected in expectations.items():
                value = (params.get(param) or {}).get(flag)
                if not same_value(value, expected):
                    problems.append('%s: %s has %s %r, expected %r'
                                    % (name, param, flag, value, expected))
    if not problems:
        print('status after edits (#173): %d cases checked' % len(STATUS_CASES))
    return problems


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
        plugins: the directory with GMIC.ofx.bundle.
        work: the work directory, with the user file installed.

    Returns:
        A list of problems, empty if the parameters are these.
    """
    problem, params, _ = describe(host, plugins, work, PAIR_PLUGIN)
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
        plugins: the directory with GMIC.ofx.bundle.
        work: the work directory, with the user file installed.

    Returns:
        A list of problems, empty if every case gave its output.
    """
    problems = []
    for name, args, output in LAYER_CASES:
        found, _, _ = render_report(host, plugins, work, LAYERS_PLUGIN, args, output)
        problems += ['%s, %s: %s' % (LAYERS_PLUGIN, name, p) for p in found]
    found, report, log = render_report(host, plugins, work, MERGE_FAILS_PLUGIN, [],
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
    # hostDemo --ofx11 pads Source to its project frame, see NO_MULTIRES_HOSTS.)
    name = '%s on hostDemo --ofx11' % MERGE_FAILS_PLUGIN
    result = render_plugins.render(host, ['--ofx11'], plugins, work, TIMEOUT,
                                   (MERGE_FAILS_PLUGIN, CONTEXT, ['Source']))
    if result.problem:
        problems.append('%s: %s %s' % (name, result.problem, ' '.join(result.errors)))
    elif not any(UNSHOWN_WARNING in line and MERGE_FAILED_WARNING in line
                 for line in result.log.splitlines()):
        problems.append('%s: no log line with %r and %r' % (name, UNSHOWN_WARNING, MERGE_FAILED_WARNING))
    if not problems:
        print('Output Layer (#207, #260, #274): %d cases checked' % (len(LAYER_CASES) + 2))
    stack_problems = []
    for name, args, output in STACK_CASES:
        found, report, _ = render_report(host, plugins, work, STACK_PLUGIN, args, output, clips=())
        stack_problems += ['%s, %s: %s' % (STACK_PLUGIN, name, p) for p in found]
        stack_problems += check_inputs(STACK_PLUGIN, report, STACK_LAYERS)
    found, report, _ = render_report(host, plugins, work, PAIR_PLUGIN, stack_inputs(layers=PAIR_LAYERS),
                                     ((PAIR_LAYERS + 1) / 16.0, 1.0, 3 / 16.0), clips=())
    stack_problems += ['%s: %s' % (PAIR_PLUGIN, p) for p in found]
    stack_problems += check_inputs(PAIR_PLUGIN, report, PAIR_LAYERS)
    stack_problems += check_pair_params(host, plugins, work)
    if not stack_problems:
        print('layer inputs (#187, #336): %d cases checked' % (len(STACK_CASES) + 2))
    inputs_problems = []
    for name, pid, layers, args, active, output in INPUTS_CASES:
        found, report, _ = render_report(host, plugins, work, pid, stack_inputs(layers=layers) + args, output,
                                         clips=())
        found += check_inputs(pid, report, layers)
        if active:
            found += check_active_inputs(pid, report)
        inputs_problems += ['%s, Inputs %s: %s' % (pid, name, p) for p in found]
    if not inputs_problems:
        print('Inputs (#289): %d cases checked' % len(INPUTS_CASES))
    return problems + stack_problems + inputs_problems


def ofxh_changes(plugins, work, ofxh_dir, pid, param, steps):
    """Makes changes to an instance of a plug-in with clip_changes_host.py, on the ofxh module.

    Args:
        plugins: the directory with GMIC.ofx.bundle.
        work: the work directory, with the user file installed.
        ofxh_dir: the directory of the ofxh module.
        pid: the plug-in id.
        param: the parameter whose value is reported after each change.
        steps: the changes (see clip_changes_host.py).

    Returns:
        (results, problems): for each change, [the value of param after it, the number of runs for
        the status it made], and a list of problems, empty if the host ran.
    """
    env = render_plugins.render_env(plugins, work)
    env['PYTHONPATH'] = os.pathsep.join(p for p in (ofxh_dir, env.get('PYTHONPATH')) if p)
    env['OMP_NUM_THREADS'] = os.environ.get('OMP_NUM_THREADS', '2')
    cmd = [sys.executable, os.path.join(HERE, 'clip_changes_host.py'), plugins, pid, param,
           json.dumps(steps)]
    try:
        p = subprocess.run(cmd, cwd=work, env=env, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                           timeout=TIMEOUT, check=False)
    except subprocess.TimeoutExpired:
        return [], ['%s: changes: timeout after %ds' % (pid, TIMEOUT)]
    if p.returncode != 0:
        return [], ['%s: changes: exit status %d: %s'
                    % (pid, p.returncode, p.stderr.decode('utf-8', 'replace')[-2000:])]
    results = json.loads(p.stdout.decode('utf-8').splitlines()[-1])
    if len(results) != len(steps):
        return results, ['%s: %d results for %d changes' % (pid, len(results), len(steps))]
    return results, []


def check_clip_changes(plugins, work, ofxh_dir):
    """Changes the inputs of LAYER_STATUS_PLUGIN as a user does, and checks its status runs (#304).

    hostDemo never tells the plug-in about a change of a clip: clip_changes_host.py does, on the
    ofxh module.

    Args:
        plugins: the directory with GMIC.ofx.bundle.
        work: the work directory, with the user file installed.
        ofxh_dir: the directory of the ofxh module.

    Returns:
        A list of problems, empty if each change of LAYER_STATUS_STEPS gave its Count and runs.
    """
    results, problems = ofxh_changes(plugins, work, ofxh_dir, LAYER_STATUS_PLUGIN, 'Count',
                                     [step for step, _ in LAYER_STATUS_STEPS])
    problems += ['%s, after %s: [Count, runs] %r, expected %r' % (LAYER_STATUS_PLUGIN, step, got, expected)
                 for (step, expected), got in zip(LAYER_STATUS_STEPS, results) if got != expected]
    if not problems:
        print('status after clip changes (#304): %d changes checked' % len(LAYER_STATUS_STEPS))
    return problems


def check_persistent(host, plugins, work, ofxh_dir):
    """Renders PERSISTENT_PLUGIN, whose output counts its renders in _persistent, kept per node.

    Args:
        host: the path of hostDemo.
        plugins: the directory with GMIC.ofx.bundle.
        work: the work directory, with the user file installed.
        ofxh_dir: the directory of the ofxh module, for the renders of two instances; None to skip
            them.

    Returns:
        A list of problems, empty if hostDemo's renders of PERSISTENT_FRAMES counted 1, 2, 3... on
        the test's input, and started again at each render on hostDemo's default input, those of
        PERSISTENT_STATUS_PLUGIN are green, and each of PERSISTENT_STEPS gave its count, or Step,
        and runs.
    """
    problems = []
    renders = 0
    # (Inputs at Active: Source alone, not hostDemo's default layer inputs, which change with the time)
    for name, host_args, clips, restarts in (('the test\'s input', ['-s', 'Inputs=0'], ['Source'], False),
                                             ("hostDemo's default input", ['-i', 'Source=default', '-s', 'Inputs=0'], [],
                                              True)):
        result = render_plugins.render(host, host_args, plugins, work, TIMEOUT, (PERSISTENT_PLUGIN, CONTEXT, clips),
                                       frame=PERSISTENT_FRAMES)
        if result.problem:
            problems.append('%s, %s: %s %s' % (PERSISTENT_PLUGIN, name, result.problem, ' '.join(result.errors)))
            continue
        counts = []
        for r in result.report.get('renders') or []:
            output = r.get('output') or {}
            lows, highs = output.get('min') or [0], output.get('max') or [0]
            counts.append(round(lows[0] * 255) if lows[0] == highs[0] else None)
        # (each view of a frame is a render; hostDemo's default input differs at each render: the
        # time, and the view that it draws)
        expected = [1] * len(counts) if restarts else list(range(1, len(counts) + 1))
        renders += len(counts)
        if len(counts) < 3 or counts != expected:
            problems.append('%s, %s: the renders of frames %s count %r, expected %r'
                            % (PERSISTENT_PLUGIN, name, PERSISTENT_FRAMES, counts, expected))
    result = render_plugins.render(host, [], plugins, work, TIMEOUT, (PERSISTENT_STATUS_PLUGIN, CONTEXT, ['Source']),
                                   frame=PERSISTENT_FRAMES)
    if result.problem:
        problems.append('%s: %s %s' % (PERSISTENT_STATUS_PLUGIN, result.problem, ' '.join(result.errors)))
    else:
        for r in result.report.get('renders') or []:
            problems += ['%s, at time %s: %s' % (PERSISTENT_STATUS_PLUGIN, r.get('time'), p)
                         for p in check_render_color(r, (0.0, 1.0, 0.0, 1.0))]
            renders += 1
    if not ofxh_dir:
        print('_persistent per node: %d renders checked (two nodes: not checked, no --ofxh)' % renders)
        return problems
    path = os.path.join(work, 'home', '.config', 'gmic', FAVES_FILE)
    with open(path, 'w', encoding='utf-8') as f:
        json.dump([PERSISTENT_FAVE], f, indent=4)
    try:
        problems += host_steps(plugins, work, ofxh_dir, PERSISTENT_PLUGIN, 'Step', 'two nodes', PERSISTENT_STEPS)[0]
        problems += host_steps(plugins, work, ofxh_dir, PERSISTENT_PLUGIN, 'Step', 'a large input',
                               PERSISTENT_LARGE_STEPS, PERSISTENT_LARGE_SIZE)[0]
    finally:
        os.remove(path)
    if not problems:
        print('_persistent per node: %d renders and %d steps checked'
              % (renders, len(PERSISTENT_STEPS) + len(PERSISTENT_LARGE_STEPS)))
    return problems


def check_full_image_press(plugins, work, ofxh_dir):
    """Presses FULL_PRESS_PLUGIN's button on a large Source: its full-image preview gets it at full size.

    Args:
        plugins: the directory with GMIC.ofx.bundle.
        work: the work directory, with the user file installed.
        ofxh_dir: the directory of the ofxh module.

    Returns:
        A list of problems, empty if each of FULL_PRESS_STEPS gave its Width and runs.
    """
    problems = host_steps(plugins, work, ofxh_dir, FULL_PRESS_PLUGIN, 'Width', 'a large input', FULL_PRESS_STEPS,
                          PERSISTENT_LARGE_SIZE)[0]
    if not problems:
        print('full-image preview: the press on a %s Source runs at full size' % PERSISTENT_LARGE_SIZE)
    return problems


def check_persistent_memory(plugins, work, ofxh_dir):
    """Checks that the nodes' _persistent values count in the memory budget, and are all freed.

    Args:
        plugins: the directory with GMIC.ofx.bundle.
        work: the work directory, with the user file installed.
        ofxh_dir: the directory of the ofxh module.

    Returns:
        A list of problems, empty if each of PERSISTENT_SIZE_STEPS gave its result and left its
        values counted (a stored image is its Kilobytes and a header: at most 4 KB more), and if
        none was counted once the nodes were destroyed.
    """
    cases = [(step, expected) for step, expected, _ in PERSISTENT_SIZE_STEPS]
    problems, log = host_steps(plugins, work, ofxh_dir, PERSISTENT_SIZE_PLUGIN, 'Kilobytes', 'memory', cases,
                               extra_env=PERSISTENT_SIZE_ENV)
    if problems:
        return problems
    counted, after = (0, 0), {}
    for line in log.splitlines():
        m = PERSISTENT_LOG.search(line)
        if m:
            counted = (int(m.group(2)), int(m.group(1)))
        elif line.startswith('clip_changes_host: step '):
            after[int(line.split()[-1])] = counted
        elif line == 'clip_changes_host: destroyed':
            after['destroyed'] = counted
    for k, (step, _, (nodes, kilobytes)) in enumerate(PERSISTENT_SIZE_STEPS):
        got_nodes, got_bytes = after.get(k, (None, None))
        if got_nodes != nodes or got_bytes is None or not kilobytes * 1024 <= got_bytes <= kilobytes * 1024 + 4096 * nodes:
            problems.append('%s, after %s: %r nodes with %r bytes counted, expected %d with %d KB'
                            % (PERSISTENT_SIZE_PLUGIN, step, got_nodes, got_bytes, nodes, kilobytes))
    for text in (PERSISTENT_TOO_LARGE, PERSISTENT_TOO_LARGE_WARNING):
        if log.count(text) != 3:
            problems.append('%s: %d lines "%s", expected 3' % (PERSISTENT_SIZE_PLUGIN, log.count(text), text))
    found, log = host_steps(plugins, work, ofxh_dir, PERSISTENT_SIZE_PLUGIN, 'Kilobytes', 'no budget',
                            PERSISTENT_NONE_STEPS, extra_env=PERSISTENT_NONE_ENV)
    problems += found
    if 'larger than the memory budget' in log or not log.rstrip().endswith('clip_changes_host: destroyed'):
        problems.append('%s, OFX_GMIC_FRAME_CACHE_MB=0: a message that the value is too large, or no end: %s'
                        % (PERSISTENT_SIZE_PLUGIN, log[-500:]))
    if after.get('destroyed') != (0, 0):
        problems.append('%s: %r (nodes, bytes) counted once the nodes were destroyed, expected none'
                        % (PERSISTENT_SIZE_PLUGIN, after.get('destroyed')))
    if not problems:
        print('_persistent in the memory budget: %d steps checked, all freed; none kept with no budget'
              % len(PERSISTENT_SIZE_STEPS))
    return problems


def host_steps(plugins, work, ofxh_dir, pid, param, name, cases, size=None, extra_env=None):
    """Makes the steps of cases on a plug-in with clip_changes_host.py, and checks their results.

    Args:
        plugins: the directory with GMIC.ofx.bundle.
        work: the work directory, with the user file (and the faves file, if any) installed.
        ofxh_dir: the directory of the ofxh module.
        pid: the plug-in id.
        param: the parameter whose value the host reports after a change.
        name: what the cases check, for the problems.
        cases: (step, [param's value or a render's red, runs]) pairs, as PERSISTENT_STEPS.
        size: the inputs' size, 'WxH' (None: the host's default).
        extra_env: environment variables of the host, if any.

    Returns:
        (problems, log): a list of problems, empty if each step gave its result, and the host's
        stderr (with the plug-in's messages).
    """
    env = render_plugins.render_env(plugins, work)
    env.update(extra_env or {})
    env['PYTHONPATH'] = os.pathsep.join(p for p in (ofxh_dir, env.get('PYTHONPATH')) if p)
    env['OMP_NUM_THREADS'] = os.environ.get('OMP_NUM_THREADS', '2')
    cmd = [sys.executable, os.path.join(HERE, 'clip_changes_host.py'), plugins, pid, param,
           json.dumps([step for step, _ in cases])] + ([size] if size else [])
    try:
        p = subprocess.run(cmd, cwd=work, env=env, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                           timeout=TIMEOUT, check=False)
    except subprocess.TimeoutExpired:
        return ['%s: %s: timeout after %ds' % (pid, name, TIMEOUT)], ''
    log = p.stderr.decode('utf-8', 'replace')
    if p.returncode != 0:
        return ['%s: %s: exit status %d: %s' % (pid, name, p.returncode, log[-2000:])], log
    lines = p.stdout.decode('utf-8').splitlines()
    if not lines:
        return ['%s: %s: no output' % (pid, name)], log
    results = json.loads(lines[-1])
    problems = ['%s, %s, after %s: [%s or red, runs] %r, expected %r' % (pid, name, step, param, got, expected)
                for (step, expected), got in zip(cases, results) if got != expected]
    if len(results) != len(cases):
        problems.append('%s: %s: %d results for %d steps' % (pid, name, len(results), len(cases)))
    return problems, log


def output_pixels(report, directory):
    """The pixels of the first output of a render.

    Args:
        report: the parsed report.json of the render.
        directory: the render's directory, with its output files.

    Returns:
        {'rgb': read_pfm() of the colour file, 'alpha': of the alpha file, if any}, or None if a
        file is missing or unreadable, or the render has no output file.
    """
    files = (first_render(report).get('output') or {}).get('files') or []
    images = {}
    for f in files:
        image = render_plugins.read_pfm(os.path.join(directory, f))
        if image is None:
            return None
        images['alpha' if f.endswith('.alpha.pfm') else 'rgb'] = image
    return images or None


def check_downsample(host, plugins, work):
    """Renders layers elsewhere than Source (#310, #318) and small Sources (#311) with Downsample 1/N.

    Args:
        host: the path of hostDemo.
        plugins: the directory with GMIC.ofx.bundle.
        work: the work directory, with the user file installed.

    Returns:
        A list of problems, empty if every render gave its output.
    """
    problems = []
    for at, expected in PLACE_CASES:
        inputs = layer_inputs(PLACE_LAYER_FILE, at)
        for name, mode in sorted(PLACE_RESIZE_MODES.items()):
            found, _, _ = render_report(host, plugins, work, PLACE_PLUGIN,
                                        inputs + ['-s', 'Resize Mode=%d' % mode], expected)
            problems += ['%s, Layer -1 at %s, %s: %s' % (PLACE_PLUGIN, at, name, p) for p in found]
        pixels = {}
        for mode in (FIXED, DOWNSAMPLE_2):
            name = '%s, Layer -1 at %s, Resize Mode %d' % (FILL_PLUGIN, at, mode)
            result = render_plugins.render(host, inputs + FILL_ARGS + ['-s', 'Resize Mode=%d' % mode], plugins,
                                           work, TIMEOUT, (FILL_PLUGIN, CONTEXT, ['Source']))
            if result.problem:
                problems.append('%s: %s %s' % (name, result.problem, ' '.join(result.errors)))
                break
            problems += ['%s: %s' % (name, p) for p in check_padded(result.report, FILL_COLOR.color)]
            pixels[mode] = output_pixels(result.report, render_plugins.work_dir(work, FILL_PLUGIN))
        else:
            if None in pixels.values():
                problems.append('%s, Layer -1 at %s: an output file is missing or unreadable' % (FILL_PLUGIN, at))
            elif pixels[DOWNSAMPLE_2] != pixels[FIXED]:
                problems.append('%s, Layer -1 at %s: the output with Downsample 1/2 is not the one with Fixed'
                                % (FILL_PLUGIN, at))
    pid = 'eu.gmic.UserFileLarger'
    for source in SMALL_SOURCES:
        found, _, _ = render_report(host, plugins, work, pid,
                                    ['-i', 'Source=' + source, '-s', 'Resize Mode=%d' % DOWNSAMPLE_16],
                                    (1.0, 0.0, 0.0), clips=())
        problems += ['%s, Source %s, Downsample 1/16: %s' % (pid, source, p) for p in found]
    if not problems:
        print('Downsample 1/N (#310, #311, #318): %d cases checked'
              % (len(PLACE_CASES) * (len(PLACE_RESIZE_MODES) + 1) + len(SMALL_SOURCES)))
    return problems


def check_render_color(render, expected):
    """Checks that every pixel of a render's output has the expected RGBA value.

    Args:
        render: a render of a parsed report.json (hostDemo --report).
        expected: the RGBA value of every output pixel.

    Returns:
        A list of problems, empty if the output is right.
    """
    output = render.get('output') or {}
    lows, highs = output.get('min') or [], output.get('max') or []
    if len(lows) < len(expected) or len(highs) < len(expected):
        return ['%d channels in the output (%s), expected %d'
                % (min(len(lows), len(highs)), output.get('comps'), len(expected))]
    return ['channel %d is in [%g, %g], expected %g' % (c, lows[c], highs[c], value)
            for c, value in enumerate(expected)
            if abs(lows[c] - value) > TOLERANCE or abs(highs[c] - value) > TOLERANCE]


def check_scratch_folders(host, plugins, work):
    """Checks which runs of a filter write its folder() and fileout() parameters' files (#291, #314).

    SEQUENCE_FILES_PLUGIN, which saves its frames into its Output Folder and its last frame into
    its Last Frame file, rendered on the large Source: the plug-in's own runs, the sequence's length
    run and the size prediction's probes (on smaller images), must write into temporary folders of
    their own, which they remove, so the folder must hold only the render's frames, at the output's
    size, and the last frame, and nothing at frame 0, before the sequence, where only the plug-in's
    own runs run the filter; the temporary directory (TMPDIR, TMP, TEMP) must have no folder of the
    plug-in's (SCRATCH_PREFIX). The press of
    FOLDER_EXPORT_PLUGIN's Export button, whose run exports a file, must write into its Folder,
    as a click does in G'MIC-Qt.

    Args:
        host: the path of hostDemo.
        plugins: the directory with GMIC.ofx.bundle.
        work: the work directory, with the user file installed.

    Returns:
        A list of problems, empty if every case was right.
    """
    problems = []
    # (each case: the plug-in, its hostDemo arguments, context and input clips, the frame
    # rendered, and the files expected in the folder: the render's, and none at frame 0, before
    # the sequence, where only the length run and the size probes run the filter)
    last = 'openfx_test_last.cimg'
    cases = (
        (SEQUENCE_FILES_PLUGIN, LARGE_SOURCE_ARGS, GENERAL_CONTEXT, [], '1', 'render'),
        (SEQUENCE_FILES_PLUGIN, LARGE_SOURCE_ARGS, GENERAL_CONTEXT, [], '0', 'none'),
        (FOLDER_EXPORT_PLUGIN, ['-s', 'Export'], CONTEXT, ['Source'], '1', 'export'),
    )
    for pid, args, context, clips, frame, writes in cases:
        name = '%s at frame %s' % (pid, frame)
        folder = tempfile.mkdtemp(prefix='folder.', dir=work)
        tmp = tempfile.mkdtemp(prefix='tmp.', dir=work)
        try:
            if pid == SEQUENCE_FILES_PLUGIN:
                args = args + ['-s', 'Output Folder=' + folder,
                               '-s', 'Last Frame=' + os.path.join(folder, last)]
            else:
                args = ['-s', 'Folder=' + folder] + args
            result = render_plugins.render(host, args, plugins, work, TIMEOUT, (pid, context, clips),
                                           frame=frame, extra_env={'TMPDIR': tmp, 'TMP': tmp, 'TEMP': tmp})
            if result.problem:
                problems.append('%s: %s %s' % (name, result.problem, ' '.join(result.errors)))
                continue
            if writes == 'render':
                renders = (result.report or {}).get('renders') or []
                output = (renders[0].get('output') or {}) if renders else {}
                size = (output.get('w') or 0, output.get('h') or 0)
                expected = sorted(['openfx_test_%dx%d_%d.cimg' % (size + (k,)) for k in range(2)] + [last])
            elif writes == 'export':
                expected = ['openfx_test_export.cimg']
            else:
                expected = []
            found = sorted(os.listdir(folder))
            if found != expected:
                problems.append('%s: the folder has %s, expected %s' % (name, found, expected))
            left = sorted(f for f in os.listdir(tmp) if f.startswith(SCRATCH_PREFIX))
            if left:
                problems.append('%s: left in the temporary directory: %s' % (name, left))
        finally:
            shutil.rmtree(folder, ignore_errors=True)
            shutil.rmtree(tmp, ignore_errors=True)
    if not problems:
        print('folder parameters (#291): %d cases checked' % len(cases))
    return problems


def check_folder_size(host, plugins, work):
    """Checks that the plug-in's measuring runs read a folder() parameter and don't write into it.

    FOLDER_SIZE_PLUGIN, rendered on the large Source with FOLDER_SIZE_IMAGE in its Folder, gives
    a result of that image's size, and saves its input into the Folder: the size prediction's
    probes, on smaller images, must read the image (the output has its size, without a warning
    that the result doesn't match it), and write into a copy of the folder, so the folder must
    hold only the image and the render's input, at Source's size in pixels; the temporary directory must
    have no folder of the plug-in's (SCRATCH_PREFIX). With FOLDER_TOO_MANY other files in the
    folder, which the plug-in doesn't copy (the probes get an empty copy, where the filter fails),
    the size is not predicted: the output keeps Source's size, with the warning that the result
    doesn't match it. SEQUENCE_FILES_PLUGIN, whose Output Folder holds FOLDER_TOO_MANY files, must
    keep its sequence's time domain: its length run, which only writes into the folder, runs.

    Args:
        host: the path of hostDemo.
        plugins: the directory with GMIC.ofx.bundle.
        work: the work directory, with the user file installed.

    Returns:
        A list of problems, empty if the folder was read and left as the render wrote it.
    """
    problems = []
    misread = 'the result does not match the output: the probes did not read the folder'
    # (each case: the number of other files in the folder, and whether the size is predicted:
    # with more than the plug-in copies, the first render keeps Source's size, cropped, with a
    # warning)
    for others, predicted in ((0, True), (FOLDER_TOO_MANY, False)):
        name = '%s with %d other files' % (FOLDER_SIZE_PLUGIN, others)
        folder = tempfile.mkdtemp(prefix='folder.', dir=work)
        tmp = tempfile.mkdtemp(prefix='tmp.', dir=work)
        try:
            render_plugins.write_input(os.path.join(folder, FOLDER_SIZE_IMAGE), *FOLDER_SIZE)
            others_files = ['openfx_test_other_%03d.txt' % k for k in range(others)]
            for f in others_files:
                with open(os.path.join(folder, f), 'w', encoding='ascii') as stream:
                    stream.write('x')
            args = LARGE_SOURCE_ARGS + ['-s', 'Folder=' + folder]
            result = render_plugins.render(host, args, plugins, work, TIMEOUT,
                                           (FOLDER_SIZE_PLUGIN, CONTEXT, []),
                                           extra_env={'TMPDIR': tmp, 'TMP': tmp, 'TEMP': tmp})
            if result.problem:
                problems.append('%s: %s %s' % (name, result.problem, ' '.join(result.errors)))
                continue
            first = first_render(result.report)
            output = first.get('output') or {}
            # Source's size in pixels (hostDemo makes it, with its pixel aspect ratio)
            src = source_rod(first)
            source = LARGE_SOURCE
            if len(src) == 4:
                source = (round((src[2] - src[0]) / source_par(result.report)), round(src[3] - src[1]))
            size = FOLDER_SIZE if predicted else source
            if (output.get('w'), output.get('h')) != size:
                problems.append('%s: the output is %sx%s, expected %dx%d'
                                % ((name, output.get('w'), output.get('h')) + size))
            if (GEOMETRY_WARNING in result.log) == predicted:
                problems.append('%s: %s' % (name, misread if predicted else
                                            'no warning that the result does not match the output'))
            if predicted:
                magenta = (1.0, 0.0, 1.0, 1.0)
                problems += ['%s: %s' % (name, p) for p in check_output(result.report, magenta)]
            found = sorted(os.listdir(folder))
            written = 'openfx_test_input_%dx%d.cimg' % source
            expected = sorted([FOLDER_SIZE_IMAGE, written] + others_files)
            if found != expected:
                problems.append('%s: the folder has %s, expected %s'
                                % (name, [f for f in found if f not in others_files],
                                   [f for f in expected if f not in others_files]))
            left = sorted(f for f in os.listdir(tmp) if f.startswith(SCRATCH_PREFIX))
            if left:
                problems.append('%s: left in the temporary directory: %s' % (name, left))
        finally:
            shutil.rmtree(folder, ignore_errors=True)
            shutil.rmtree(tmp, ignore_errors=True)
    folder = tempfile.mkdtemp(prefix='folder.', dir=work)
    try:
        for k in range(FOLDER_TOO_MANY):
            other = os.path.join(folder, 'openfx_test_other_%03d.txt' % k)
            with open(other, 'w', encoding='ascii') as stream:
                stream.write('x')
        name = '%s with %d files in its Output Folder' % (SEQUENCE_FILES_PLUGIN, FOLDER_TOO_MANY)
        args = LARGE_SOURCE_ARGS + ['-s', 'Output Folder=' + folder,
                                    '-s', 'Last Frame=' + os.path.join(folder, 'openfx_test_last.cimg')]
        result = render_plugins.render(host, args, plugins, work, TIMEOUT,
                                       (SEQUENCE_FILES_PLUGIN, GENERAL_CONTEXT, []), frame='1')
        time_domain = ((result.report or {}).get('timeDomain') or {}).get('range')
        if result.problem:
            problems.append('%s: %s %s' % (name, result.problem, ' '.join(result.errors)))
        elif time_domain != SEQUENCE_FILES_TIME_DOMAIN:
            problems.append('%s: time domain %s, expected %s'
                            % (name, time_domain, SEQUENCE_FILES_TIME_DOMAIN))
    finally:
        shutil.rmtree(folder, ignore_errors=True)
    if not problems:
        print('folder parameter read by the size prediction (#291): checked')
    return problems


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
        plugins: the directory with GMIC.ofx.bundle.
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
        found, report, _ = render_report(host, plugins, work, pid, args, color or (), clips=())
        problems += ['%s: %s' % (name, p) for p in found]
        found_premult = ((report or {}).get('clipPreferences') or {}).get('outputPremultiplication')
        if report and found_premult != premult:
            problems.append('%s: the output is declared %s, expected %s'
                            % (name, found_premult, premult))
        output = (first_render(report).get('output') or {}) if report else {}
        lows, highs = output.get('min') or [], output.get('max') or []
        if report and premult == OPAQUE and (len(lows) < 4 or lows[3] != 1.0 or highs[3] != 1.0):
            problems.append('%s: declared opaque, but its alpha is in [%s, %s]'
                            % (name, lows[3:4], highs[3:4]))

    # OPAQUE_CROP_PLUGIN with Resize Mode Fixed: its smaller result, padded with transparent black
    name = '%s on Source#opaque, Fixed' % OPAQUE_CROP_PLUGIN
    args = ['-i', 'Source=file:../input.pfm#opaque', '-s', 'Resize Mode=0']
    found, report, _ = render_report(host, plugins, work, OPAQUE_CROP_PLUGIN, args, (), clips=())
    problems += ['%s: %s' % (name, p) for p in found]
    output = (first_render(report).get('output') or {}) if report else {}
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
        result = render_plugins.render(host, args, plugins, work, TIMEOUT,
                                       (KEEP_PLUGIN, CONTEXT, []))
        if result.problem:
            problems.append('%s: %s %s' % (name, result.problem, ' '.join(result.errors)))
            continue
        output = first_render(result.report).get('output') or {}
        lows, highs = output.get('min') or [], output.get('max') or []
        if (len(lows) < 4 or len(highs) < 4 or abs(lows[3] - alpha) > TOLERANCE
                or abs(highs[3] - alpha) > TOLERANCE):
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
        plugins: the directory with GMIC.ofx.bundle.
        work: the work directory, with the user file installed.

    Returns:
        A list of problems, empty if the filter got 2 arguments.
    """
    found, _, _ = render_report(host, plugins, work, EMPTY_FILE_PLUGIN, ['-s', 'File=out.cimg'],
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


def check_status_folders(host, plugins, work, ofxh_dir):
    """Checks that the runs of the preview command for the status get the user's folders and files.

    Only the size and length probes give the folder() and fileout() parameters a temporary folder
    (#291, #314); the status run after an edit and the preview command before a render's main
    command get the user's, as G'MIC-Qt's preview. STATUS_FOLDERS_PLUGIN's status gives its Folder
    and File back, and sets Value to 0.75 if File is a file in that run (an input the preview
    reads), else 0.25: after edits on hostDemo, Folder and File must keep the user's values (a
    folder and a file of the work directory, or empty) and Value must show that the run read the
    user's file; the render's main command, after the preview command, must get them (the
    output's red and green). With ofxh_dir, the same edits on clip_changes_host.py, in their own
    instance changed brackets, as Natron makes them, must give the same values after each edit.

    Args:
        host: the path of hostDemo.
        plugins: the directory with GMIC.ofx.bundle.
        work: the work directory, with the user file installed.
        ofxh_dir: the directory of the ofxh module, or None to skip the edits on it.

    Returns:
        A list of problems, empty if every case was right.
    """
    problems = []
    folder = tempfile.mkdtemp(prefix='folders.', dir=work)
    try:
        path = os.path.join(folder, 'openfx_test_file.txt')
        with open(path, 'w', encoding='utf-8'):
            pass
        # (each case: the values that the edits set, Value after them, and the render's output:
        # whether Folder is a folder and File a file, and Value; an empty Folder is the home
        # folder)
        cases = (({'Folder': folder, 'File': path}, 0.75, (1.0, 1.0, 0.75)),
                 ({'Folder': '', 'File': ''}, 0.25, (1.0, 0.0, 0.25)))
        for values, status_value, output in cases:
            args = []
            for param, value in values.items():
                if value:
                    args += ['-s', '%s=%s' % (param, value)]
            args += ['-s', 'Value=0.25']
            name = '%s, %s' % (STATUS_FOLDERS_PLUGIN, ' '.join(args))
            found, report, _ = render_report(host, plugins, work, STATUS_FOLDERS_PLUGIN, args, output)
            problems += ['%s: %s' % (name, p) for p in found]
            params = (report or {}).get('params') or {}
            for param, expected in dict(values, Value=status_value).items():
                value = (params.get(param) or {}).get('value')
                if report is not None and not same_value(value, expected):
                    problems.append('%s: %s is %r, expected %r' % (name, param, value, expected))
        if ofxh_dir:
            steps = [['set', 'Folder', folder], ['set', 'File', path], ['set', 'Value', 0.25]]
            for param, expected in (('Folder', [folder] * 3), ('File', ['', path, path]),
                                    ('Value', [0.25, 0.75, 0.75])):
                results, found = ofxh_changes(plugins, work, ofxh_dir, STATUS_FOLDERS_PLUGIN, param, steps)
                problems += found
                problems += ['%s, ofxh, after %s: [%s, runs] %r, expected %r'
                             % (STATUS_FOLDERS_PLUGIN, step, param, got, [value, 1])
                             for step, value, got in zip(steps, expected, results)
                             if len(got) != 2 or not same_value(got[0], value) or got[1] != 1]
    finally:
        shutil.rmtree(folder, ignore_errors=True)
    if not problems:
        print('the user\'s folders in the runs for the status: checked%s'
              % ('' if ofxh_dir else ' (not on ofxh: no --ofxh)'))
    return problems


def check_premade_palette(host, plugins, work):
    """Checks that PREMADE_PALETTE_PLUGIN exports into the user's Output Location.

    Its status gives its Output Location back: after the edit, which runs the status (see
    check_status_folders), the parameter must keep the user's folder, so that the press of Export
    Palette writes a .gpl palette there.

    Args:
        host: the path of hostDemo.
        plugins: the directory with GMIC.ofx.bundle.
        work: the work directory, with a copy of the standard library in the user file.

    Returns:
        A list of problems, empty if the palette was exported into the folder.
    """
    problems = []
    folder = tempfile.mkdtemp(prefix='palette.', dir=work)
    try:
        args = ['-s', 'Output Location=' + folder, '-s', 'Palette=0', '-s', 'Export Palette']
        result = render_plugins.render(host, args, plugins, work, TIMEOUT,
                                       (PREMADE_PALETTE_PLUGIN, CONTEXT, ['Source']))
        if result.problem:
            return ['%s: %s %s' % (PREMADE_PALETTE_PLUGIN, result.problem, ' '.join(result.errors))]
        found = sorted(os.listdir(folder))
        if len(found) != 1 or not found[0].endswith('.gpl'):
            problems.append('%s: the Output Location has %s, expected a .gpl palette'
                            % (PREMADE_PALETTE_PLUGIN, found))
        location = ((result.report.get('params') or {}).get('Output Location') or {}).get('value')
        if location != folder:
            problems.append('%s: Output Location is %r, expected %r'
                            % (PREMADE_PALETTE_PLUGIN, location, folder))
    finally:
        shutil.rmtree(folder, ignore_errors=True)
    if not problems:
        print('%s: exported into its Output Location' % PREMADE_PALETTE_PLUGIN)
    return problems


def check_sequence(host, plugins, work):
    """Renders SEQUENCE_PLUGIN, a sequence generator, with each case of SEQUENCE_CASES (#255).

    Each case must give the time domain of its sequence, from Input Frame + Output Offset for as
    many frames as the filter has results, fetch Source at the Input Frame only, output the
    sequence's frames and transparent black outside them, with an empty region of interest there
    (#293), and run the filter on the input in one render (the others take their frames from the
    kept results), or if the results are not kept, in every render of the sequence.

    Args:
        host: the path of hostDemo.
        plugins: the directory with GMIC.ofx.bundle.
        work: the work directory, with the user file installed.

    Returns:
        A list of problems, empty if every case gave its frames.
    """
    problems = []
    for case in SEQUENCE_CASES:
        result = render_plugins.render(host, SEQUENCE_ARGS + case.args, plugins, work, TIMEOUT,
                                       (SEQUENCE_PLUGIN, GENERAL_CONTEXT, ['Source']),
                                       frame=','.join(str(f) for f in case.frames),
                                       extra_env=case.env, expected_log=(FRAME_SELECTED_NOTE,))
        found = []
        if result.problem:
            found.append('%s %s' % (result.problem, ' '.join(result.errors)))
        else:
            report = result.report
            time_domain = (report.get('timeDomain') or {}).get('range')
            if time_domain != case.time_domain:
                found.append('time domain %s, expected %s' % (time_domain, case.time_domain))
            renders = report.get('renders') or []
            for frame, k in zip(case.frames, case.sequence_frames):
                at_frame = [r for r in renders if r.get('time') == frame]
                if not at_frame:
                    found.append('frame %d: no render' % frame)
                for render in at_frame:
                    found += ['frame %d, view %s: %s' % (frame, render.get('view'), p)
                              for p in check_sequence_render(render, case.input_frame, k)]
            if has_message(report, NO_TEMPORAL_ACCESS_WARNING):
                found.append('a warning that the host has no temporal clip access')
            runs = result.log.count(SEQUENCE_RUN)
            expected_runs = 1 if case.kept else sum(
                1 for r in renders if case.time_domain[0] <= (r.get('time') or 0) <= case.time_domain[1])
            if runs != expected_runs:
                found.append('the filter ran on the input in %d renders, expected %d'
                             % (runs, expected_runs))
        problems += ['%s, %s: %s' % (SEQUENCE_PLUGIN, case.name, p) for p in found]
    if not problems:
        print('Sequence generators (#255): %d cases checked' % len(SEQUENCE_CASES))
    return problems


def check_sequence_render(render, input_frame, k):
    """Checks a render of SEQUENCE_PLUGIN (see check_sequence).

    Args:
        render: a render of a parsed report.json (hostDemo --report).
        input_frame: the Input Frame.
        k: the frame of the sequence that it must output, None for transparent black.

    Returns:
        A list of problems, empty if the render is right.
    """
    problems = []
    needed = frames_needed(render, 'Source')
    if needed != [[input_frame, input_frame]]:
        problems.append('Source needed at %s, expected at frame %d' % (needed, input_frame))
    # (#293) outside the sequence, no region of Source
    roi, empty = region_of_interest(render, 'Source')
    if empty != (k is None):
        problems.append('region of interest of Source %s, expected %s'
                        % (roi, 'empty' if k is None else 'not empty'))
    expected = TRANSPARENT_BLACK if k is None else sequence_color(k)
    return problems + check_render_color(render, expected)


def frames_needed(render, clip):
    """The frame ranges that a render of a parsed report.json needs from a clip, as lists."""
    return ((render.get('framesNeeded') or {}).get('clips') or {}).get(clip)


def region_of_interest(render, clip):
    """The region of interest of a clip in a render of a parsed report.json, and if it is empty.

    hostDemo's rectangle is [x1, y1, x2, y2]; a missing one is [], not empty.
    """
    roi = ((render.get('regionsOfInterest') or {}).get('clips') or {}).get(clip) or []
    return roi, len(roi) == 4 and (roi[2] <= roi[0] or roi[3] <= roi[1])


def has_message(report, text):
    """Does a parsed report.json have a message (on the node) with this text?"""
    return any(text in (m.get('text') or '') for m in (report or {}).get('messages') or [])


def check_no_temporal_access(host, plugins, work):
    """Renders the plug-ins that read inputs at other frames as on a host without it (#292).

    With TEMPORAL_ACCESS_OFF, a render of SEQUENCE_PLUGIN must fail (an error exit, not a crash)
    with NO_TEMPORAL_ACCESS_ERROR on the node, or on hostDemo --ofx11, which refuses persistent
    messages, in the log (UNSHOWN_ERROR), without the length run or a region of Source (#302:
    Source's time domain, HOST_DEMO_FRAME_RANGE, and an empty region of interest); STACK_PLUGIN
    with Layer -1 at a time offset of 1 must need that layer at the frame rendered, with
    NO_TEMPORAL_ACCESS_WARNING on the node; raising Layers from Source must keep the offset that
    the user gave a layer, which the host ignores (#307). Without TEMPORAL_ACCESS_OFF, STACK_PLUGIN
    must need Layer -1 at frame 1, without the warning, and SEQUENCE_PLUGIN with
    SEQUENCE_ANIMATED_FRAMES must run with the parameters at Input Frame: frames 2 and 3 are frames
    1 and 2 of its 3 results (at the frame rendered, frame 3 would be past its 1 result,
    transparent black).

    Args:
        host: the path of hostDemo.
        plugins: the directory with GMIC.ofx.bundle.
        work: the work directory, with the user file installed.

    Returns:
        A list of problems, empty if every case was right.
    """
    problems = []
    for args in ([], ['--ofx11']):
        name = '%s%s, OFX_GMIC_TEMPORAL_ACCESS=0' % (SEQUENCE_PLUGIN, ' on hostDemo --ofx11' if args else '')
        result = render_plugins.render(host, args + SEQUENCE_ARGS, plugins, work, TIMEOUT,
                                       (SEQUENCE_PLUGIN, GENERAL_CONTEXT, ['Source']), frame='2',
                                       extra_env=TEMPORAL_ACCESS_OFF, expected_log=(NO_TEMPORAL_ACCESS_ERROR,))
        if result.rc is None or result.rc <= 0:
            problems.append('%s: %s, expected the render to fail' % (name, result.problem or 'rendered'))
            continue
        if args:
            if not any(UNSHOWN_ERROR in line and NO_TEMPORAL_ACCESS_ERROR in line
                       for line in result.log.splitlines()):
                problems.append('%s: no log line with %r and %r' % (name, UNSHOWN_ERROR, NO_TEMPORAL_ACCESS_ERROR))
            continue
        try:
            with open(os.path.join(render_plugins.work_dir(work, SEQUENCE_PLUGIN), 'report.json'),
                      encoding='utf-8') as f:
                report = json.load(f)
        except (OSError, ValueError) as e:
            problems.append('%s: no report: %s' % (name, e))
            continue
        if not has_message(report, NO_TEMPORAL_ACCESS_ERROR):
            problems.append('%s: no error with %r on the node' % (name, NO_TEMPORAL_ACCESS_ERROR))
        # (#302) no work for a render that fails: no length run (Source's time domain, not the
        # sequence's), and no region of Source (the size prediction is skipped with it, see
        # GMICEffect::runsNoFilter)
        time_domain = (report.get('timeDomain') or {}).get('range')
        if time_domain != HOST_DEMO_FRAME_RANGE:
            problems.append("%s: time domain %s, expected Source's, %s"
                            % (name, time_domain, HOST_DEMO_FRAME_RANGE))
        if not report.get('renders'):
            problems.append('%s: no render in the report' % name)
        for render in report.get('renders') or []:
            roi, empty = region_of_interest(render, 'Source')
            if not empty:
                problems.append('%s: region of interest of Source %s, expected empty' % (name, roi))
    # (Layer -1 one frame later; hostDemo's inputs are the same at every frame)
    args = stack_inputs() + ['-s', 'Layer -1 Time Offset=1']
    for env, needed, warned in ((TEMPORAL_ACCESS_OFF, [[0.0, 0.0]], True), (None, [[1.0, 1.0]], False)):
        name = '%s, Layer -1 Time Offset 1%s' % (STACK_PLUGIN, ', OFX_GMIC_TEMPORAL_ACCESS=0' if env else '')
        found, report, _ = render_report(host, plugins, work, STACK_PLUGIN, args, (1.0, 1.0, 2 / 16.0),
                                         extra_env=env, clips=())
        problems += ['%s: %s' % (name, p) for p in found]
        if report is None:
            continue
        for render in report.get('renders') or []:
            if frames_needed(render, 'Layer -1') != needed:
                problems.append('%s: Layer -1 needed at %s, expected at %s'
                                % (name, frames_needed(render, 'Layer -1'), needed))
        if has_message(report, NO_TEMPORAL_ACCESS_WARNING) != warned:
            problems.append('%s: %s warning with %r on the node'
                            % (name, 'no' if warned else 'a', NO_TEMPORAL_ACCESS_WARNING))
    # (#307) Layers from Source raised to 2 keeps the offset that the user gave Layer -1, which
    # the host ignores, and gives Layer -2, still at 0, the previous frames (-2), as with access
    args = stack_inputs() + ['-s', 'Layer -1 Time Offset=-3', '-s', 'Layers from Source=2']
    name = '%s, Layer -1 Time Offset -3, Layers from Source 2, OFX_GMIC_TEMPORAL_ACCESS=0' % STACK_PLUGIN
    found, report, _ = render_report(host, plugins, work, STACK_PLUGIN, args, (1.0, 0.0, 2 / 16.0),
                                     extra_env=TEMPORAL_ACCESS_OFF, clips=())
    problems += ['%s: %s' % (name, p) for p in found]
    params = (report or {}).get('params') or {}
    for param, expected in (('Layer -1 Time Offset', -3), ('Layer -2 Time Offset', -2)):
        value = (params.get(param) or {}).get('value')
        if report is not None and value != expected:
            problems.append('%s: %s is %r, expected %r' % (name, param, value, expected))
    name = '%s, Frames animated' % SEQUENCE_PLUGIN
    result = render_plugins.render(host, SEQUENCE_ARGS + SEQUENCE_ANIMATED_FRAMES, plugins, work, TIMEOUT,
                                   (SEQUENCE_PLUGIN, GENERAL_CONTEXT, ['Source']), frame='2,3')
    if result.problem:
        problems.append('%s: %s %s' % (name, result.problem, ' '.join(result.errors)))
    else:
        renders = result.report.get('renders') or []
        for t, color in ((2, sequence_color(1)), (3, sequence_color(2))):
            at_t = [r for r in renders if r.get('time') == t]
            if not at_t:
                problems.append('%s: no render at frame %d' % (name, t))
            for render in at_t:
                problems += ['%s, frame %d: %s' % (name, t, p) for p in check_render_color(render, color)]
    if not problems:
        print('no temporal clip access (#292, #307): 6 cases checked')
    return problems


def check_cpus(host, plugins, work):
    """Renders CPUS_PLUGIN without OMP_NUM_THREADS, and prints and checks G'MIC's $_cpus.

    The value must be the number of CPUs: this catches a count that falls back to hostDemo's 1,
    but the plug-in's count for a single render is also G'MIC's own default.

    Args:
        host: the path of hostDemo.
        plugins: the directory with GMIC.ofx.bundle.
        work: the work directory, with the user file installed.

    Returns:
        A list of problems, empty if $_cpus is the number of CPUs.
    """
    result = render_plugins.render(
        host, [], plugins, work, TIMEOUT, (CPUS_PLUGIN, CONTEXT, ['Source']), host_threads=True)
    if result.problem:
        return ['%s: %s %s' % (CPUS_PLUGIN, result.problem, ' '.join(result.errors))]
    output = first_render(result.report).get('output') or {}
    lows, highs = output.get('min') or [None], output.get('max') or [None]
    if lows[0] is None or highs[0] is None or abs(highs[0] - lows[0]) > TOLERANCE:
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
        plugins: the directory with GMIC.ofx.bundle.
        work: the work directory, with the user file installed.

    Returns:
        A list of problems, empty if the render failed with that message.
    """
    result = render_plugins.render(
        host, [], plugins, work, TIMEOUT, (CHANNELS_PLUGIN, CONTEXT, ['Source']))
    if not result.problem:
        return ['%s: rendered, expected a failure (%s)' % (CHANNELS_PLUGIN, CHANNELS_ERROR)]
    if CHANNELS_ERROR not in result.log:
        return ['%s: %s, without the message %r' % (CHANNELS_PLUGIN, result.problem, CHANNELS_ERROR)]
    return []


def render_scaled(host, plugins, work, scale):
    """Renders SCALE_PLUGIN at a render scale, on its SCALE_ARGS input and point.

    Args:
        host: the path of hostDemo.
        plugins: the directory with GMIC.ofx.bundle.
        work: the work directory, with the user file installed.
        scale: the render scale.

    Returns:
        (problem, report): a problem (None if it rendered), and the first render of the parsed
        report (an empty dict if there is none).
    """
    result = render_plugins.render(host, ['--scale', str(scale)] + SCALE_ARGS, plugins, work,
                                   TIMEOUT, (SCALE_PLUGIN, CONTEXT, []))
    if result.problem:
        return '%s %s' % (result.problem, ' '.join(result.errors)), {}
    return None, first_render(result.report)


def check_render_scale(host, plugins, work):
    """Renders SCALE_PLUGIN at scales 1 and RENDER_SCALE, and compares them (#179).

    Both outputs must be SCALE_EXPECTED, i.e. the same point percentages and a preview area of
    the image's size; at RENDER_SCALE, the output is the scale-1 size times RENDER_SCALE, with the
    same region of definition (canonical coordinates).

    Args:
        host: the path of hostDemo.
        plugins: the directory with GMIC.ofx.bundle.
        work: the work directory, with the user file installed.

    Returns:
        A list of problems, empty if both renders are right.
    """
    problems, renders = [], {}
    for scale in (1, RENDER_SCALE):
        problem, render = render_scaled(host, plugins, work, scale)
        if problem:
            problems.append('at scale %s: %s' % (scale, problem))
            continue
        renders[scale] = render
        problems += ['at scale %s: %s' % (scale, p)
                     for p in check_output({'renders': [render]}, SCALE_EXPECTED)]
    if len(renders) == 2:
        full, scaled = renders[1], renders[RENDER_SCALE]
        out1, out2 = full.get('output') or {}, scaled.get('output') or {}
        width = round((out1.get('w') or 0) * RENDER_SCALE)
        height = round((out1.get('h') or 0) * RENDER_SCALE)
        if (out2.get('w'), out2.get('h')) != (width, height):
            problems.append('at scale %s: the output is %sx%s, expected %dx%d (%sx%s at scale 1)'
                            % (RENDER_SCALE, out2.get('w'), out2.get('h'), width, height,
                               out1.get('w'), out1.get('h')))
        rod1 = output_rod(full)
        rod2 = output_rod(scaled)
        if not rod1 or rod2 != rod1:
            problems.append('at scale %s: the region of definition is %s, %s at scale 1'
                            % (RENDER_SCALE, rod2, rod1))
    return ['%s: %s' % (SCALE_PLUGIN, p) for p in problems]


def check_normalised_defaults(host, plugins, work):
    """Renders SCALE_PLUGIN with its default point, with and without normalised defaults (#221).

    On hostDemo --no-normalised-defaults, the plug-in gets the point's normalised default as is,
    and must convert it as hostDemo does by default: the point's value and the output must be the
    same on both hosts, also after a user edit that sets the raw default again (a Reset there).
    Not covered: a project offset (hostDemo's is 0).

    Args:
        host: the path of hostDemo.
        plugins: the directory with GMIC.ofx.bundle.
        work: the work directory, with the user file installed.

    Returns:
        A list of problems, empty if both renders give the same point and output.
    """
    problems, results = [], []
    for args in ([], ['--no-normalised-defaults'],
                 ['--no-normalised-defaults', '-s', 'Spot=0.5,0.5']):
        name = '%s, default point%s' % (SCALE_PLUGIN, ', ' + ' '.join(args) if args else '')
        result = render_plugins.render(host, args, plugins, work, TIMEOUT,
                                       (SCALE_PLUGIN, CONTEXT, []))
        if result.problem:
            problems.append('%s: %s %s' % (name, result.problem, ' '.join(result.errors)))
            continue
        spot = (((result.report or {}).get('params') or {}).get('Spot') or {}).get('value')
        output = first_render(result.report).get('output') or {}
        results.append((name, spot, output.get('min'), output.get('max')))
    if len(results) == 3:
        (name0, *expected) = results[0]
        for name1, *found in results[1:]:
            for what, e, f in zip(('Spot', 'the output minimum', 'the output maximum'),
                                  expected, found):
                if e is None or not same_value(f, e):
                    problems.append('%s: %s is %r, %r with %s' % (name1, what, f, e, name0))
    if not problems:
        print('point defaults on a host without normalised defaults (#221): %r' % (results[0][1],))
    return problems


def describe(host, plugins, work, pid, extra_env=None):
    """Describes a plug-in with hostDemo --describe, in the environment of render_plugins.render().

    Args:
        host: the path of hostDemo.
        plugins: the directory with GMIC.ofx.bundle.
        work: the work directory, with the user file installed.
        pid: the plug-in id.
        extra_env: environment variables to set, if any.

    Returns:
        (problem, params, log): None and the parameters of the filter context (name: parsed
        descriptor), or a problem and None; and hostDemo's output.
    """
    d = render_plugins.work_dir(work, pid + '.describe')
    shutil.rmtree(d, ignore_errors=True)
    os.makedirs(d)
    env = render_plugins.render_env(plugins, work)
    env.update(extra_env or {})
    cmd = [host, '--no-std-paths', '--no-cache', '--quiet', '-p', pid, '--describe', 'describe.json']
    try:
        p = subprocess.run(cmd, cwd=d, env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                           timeout=TIMEOUT)
    except subprocess.TimeoutExpired:
        return 'describe: timeout', None, ''
    log = p.stdout.decode('utf-8', 'replace')
    if p.returncode != 0:
        return 'describe: exit status %d' % p.returncode, None, log
    try:
        with open(os.path.join(d, 'describe.json'), encoding='utf-8') as f:
            desc = json.load(f)
    except (OSError, ValueError) as e:
        return 'describe: no description: %s' % e, None, log
    params = ((desc.get('contexts') or {}).get(CONTEXT) or {}).get('params') or []
    return None, collections.OrderedDict((q.get('name'), q) for q in params), log


LABELS_PLUGIN = 'eu.gmic.UserFileLabels'
# parameter name: its expected label, and its expected choice options (None: not a choice)
LABELS = {
    'Density &#40;&#37;&#41;': ('Density (%)', None),
    'Mode': ('Mode', ['Off', 'On (Extrapolate)', 'All 90\u00b0 Rotations']),
}


def check_labels(host, plugins, work):
    """Checks the labels and choice options of LABELS_PLUGIN (see LABELS).

    Args:
        host: the path of hostDemo.
        plugins: the directory with GMIC.ofx.bundle.
        work: the work directory, with the user file installed.

    Returns:
        A list of problems, empty if every parameter has its name, label and options.
    """
    problem, params, _ = describe(host, plugins, work, LABELS_PLUGIN)
    if problem:
        return ['%s: %s' % (LABELS_PLUGIN, problem)]
    problems = []
    for name, (label, options) in LABELS.items():
        param = params.get(name)
        if param is None:
            problems.append('%s: no parameter named %r' % (LABELS_PLUGIN, name))
            continue
        if param.get('label') != label:
            problems.append('%s: %r has the label %r, expected %r'
                            % (LABELS_PLUGIN, name, param.get('label'), label))
        if options is not None and param.get('choiceOptions') != options:
            problems.append('%s: %r has the options %r, expected %r'
                            % (LABELS_PLUGIN, name, param.get('choiceOptions'), options))
    if not problems:
        print('labels: %d parameters checked' % len(LABELS))
    return problems


RANDOMIZE_PLUGIN = 'eu.gmic.UserFileRandomize'
RANDOMIZE_PRESSES = 3
RANDOMIZE_CHARSET = set('ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789 ')


def randomized_problems(params, par):
    """Checks the values of RANDOMIZE_PLUGIN's parameters after a press of Randomize.

    Args:
        params: the report's parameters (name: {'value': ...}).
        par: Source's pixel aspect ratio.

    Returns:
        A list of problems, empty if each value is one that G'MIC-Qt's randomize can give.
    """
    def value(name):
        return (params.get(name) or {}).get('value')

    def channels(name, count):
        v = value(name)
        return v if isinstance(v, list) and len(v) == count else None

    problems = []
    if value('Kept') != 0.5:
        problems.append('Kept is %r, expected 0.5' % value('Kept'))
    level = value('Level')
    if not (isinstance(level, (int, float)) and 0 <= level <= 1):
        problems.append('Level %r is not in 0..1' % level)
    if value('Steps') not in range(0, 11):
        problems.append('Steps %r is not an integer in 0..10' % value('Steps'))
    if value('Mode') not in range(0, 3):
        problems.append('Mode %r is not an option' % value('Mode'))
    if not isinstance(value('Flag'), bool):
        problems.append('Flag %r is not a boolean' % value('Flag'))
    for name, count in (('Tint', 3), ('Glass', 4)):
        v = channels(name, count)
        if v is None or not all(0 <= c <= 1 and abs(c * 255 - round(c * 255)) < 1e-3 for c in v):
            problems.append('%s %r is not %d channels of 0..255' % (name, value(name), count))
        elif count == 4 and v[3] < 164 / 255.0 - TOLERANCE:
            problems.append('Glass %r has an alpha under 164' % v)
    spot = channels('Spot', 2)
    if spot is None or not (0 <= spot[0] <= 160 * par + TOLERANCE and 0 <= spot[1] <= 120 + TOLERANCE):
        problems.append('Spot %r is not within Source' % value('Spot'))
    label = value('Label')
    if not isinstance(label, str) or not 5 <= len(label) <= 30 or not set(label) <= RANDOMIZE_CHARSET:
        problems.append('Label %r is not 5 to 30 letters, digits and spaces' % label)
    return problems


def check_randomize(host, plugins, work):
    """Checks RANDOMIZE_PLUGIN's Randomize button (see the module docstring).

    Args:
        host: the path of hostDemo.
        plugins: the directory with GMIC.ofx.bundle.
        work: the work directory, with the user file installed.

    Returns:
        A list of problems, empty if the button is where it must be and its presses gave values
        that G'MIC-Qt's randomize can give.
    """
    problems = []
    for pid, expected in ((RANDOMIZE_PLUGIN, True), ('eu.gmic.UserFileButton', False)):
        problem, params, _ = describe(host, plugins, work, pid)
        if problem:
            problems.append('%s: %s' % (pid, problem))
            continue
        button = params.get(RANDOMIZE_PARAM)
        is_button = bool(button) and button.get('type') == PUSH_BUTTON
        if expected and not (is_button and button.get('label') == 'Randomize'):
            problems.append('%s: no Randomize push button (%r)' % (pid, button))
        elif not expected and button:
            problems.append('%s: a Randomize button, but no "~" parameter' % pid)
    levels = set()
    for k in range(RANDOMIZE_PRESSES):
        found, report, _ = render_report(host, plugins, work, RANDOMIZE_PLUGIN, ['-s', RANDOMIZE_PARAM],
                                         EXPECTED[RANDOMIZE_PLUGIN])
        name = '%s, press %d' % (RANDOMIZE_PLUGIN, k + 1)
        problems += ['%s: %s' % (name, p) for p in found]
        if report is None:
            continue
        params = report.get('params') or {}
        problems += ['%s: %s' % (name, p) for p in randomized_problems(params, source_par(report))]
        levels.add((params.get('Level') or {}).get('value'))
    if levels == {0.25}:
        problems.append('%s: %d presses kept Level at its default' % (RANDOMIZE_PLUGIN, RANDOMIZE_PRESSES))
    # pressed at 5, an animated parameter gets a key there, as a user's edit at 5 does
    found, report, _ = render_report(host, plugins, work, RANDOMIZE_PLUGIN,
                                     ['-s', 'Level@0=0.25', '-s', 'Level@10=0.5',
                                      '-s', RANDOMIZE_PARAM + '@5'],
                                     EXPECTED[RANDOMIZE_PLUGIN])
    name = '%s, pressed at 5' % RANDOMIZE_PLUGIN
    problems += ['%s: %s' % (name, p) for p in found]
    if report is not None:
        keys = ((report.get('params') or {}).get('Level') or {}).get('keys') or []
        if [k[0] for k in keys] != [0.0, 5.0, 10.0]:
            problems.append('%s: the keys of Level are %r, expected keys at 0, 5 and 10' % (name, keys))
    if not problems:
        print('randomize: %d presses checked' % (RANDOMIZE_PRESSES + 1))
    return problems


MANY_PARAMS_PLUGIN = 'eu.gmic.UserFileManyParameters'
MANY_PARAMS = 300


def check_many_params(host, plugins, work):
    """Checks that MANY_PARAMS_PLUGIN has its MANY_PARAMS parameters, P1 to P300.

    Args:
        host: the path of hostDemo.
        plugins: the directory with GMIC.ofx.bundle.
        work: the work directory, with the user file installed.

    Returns:
        A list of problems, empty if the description has every parameter.
    """
    problem, params, _ = describe(host, plugins, work, MANY_PARAMS_PLUGIN)
    if problem:
        return ['%s: %s' % (MANY_PARAMS_PLUGIN, problem)]
    missing = ['P%d' % k for k in range(1, MANY_PARAMS + 1) if 'P%d' % k not in params]
    if missing:
        return ['%s: no parameters %s' % (MANY_PARAMS_PLUGIN, ', '.join(missing))]
    print('many parameters: %d described' % MANY_PARAMS)
    return []


def check_faves(host, plugins, work):
    """Checks the Fave parameter (#185) with the faves file FAVES, for each of FAVE_CASES.

    Its options must be the faves of the filter, hidden if it has none, at the top of the panel
    (before the filter's own parameters), not animated, with no render on a change; picking a fave
    must set the parameters to its values (the point within Source), then the choice goes back to
    its first option; the faves that can't be the filter's are ignored, with FAVE_LOGS.

    Args:
        host: the path of hostDemo.
        plugins: the directory with GMIC.ofx.bundle.
        work: the work directory, with the user file installed.

    Returns:
        A list of problems, empty if the faves gave the expected parameters and outputs.
    """
    path = os.path.join(work, 'home', '.config', 'gmic', FAVES_FILE)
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
        plugins: the directory with GMIC.ofx.bundle.
        work: the work directory, with the user file and the faves file installed.
        case: the FaveCase.

    Returns:
        (problems, log): a list of problems, empty if the case passed, and hostDemo's describe log.
    """
    problems = []
    problem, params, log = describe(host, plugins, work, case.pid)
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
    found, report, _ = render_report(host, plugins, work, case.pid, args, case.output)
    name = '%s, fave %s' % (case.pid, case.pick)
    problems += ['%s: %s' % (name, f) for f in found]
    if report is None:
        return problems, log
    values = report.get('params') or {}
    par = source_par(report)
    for param, expected in case.values.items():
        if expected == SPOT:
            expected = [0.25 * 160 * par, (1 - 0.75) * 120]
        value = (values.get(param) or {}).get('value')
        if not same_value(value, expected):
            problems.append('%s: %s is %r, expected %r' % (name, param, value, expected))
    return problems, log


def check_gmic_path(host, plugins, work):
    """Renders the filters of GMIC_PATH_EXPECTED with GMIC_PATH set (#206), and a user file filter.

    G'MIC's folder is then $GMIC_PATH: its gmic_ofx.gmic gives the filters, and its user source
    ($GMIC_PATH/.gmic) is read before the home folder's; the home folder's .config/gmic, which
    holds the user file, is not read: its filters are no plug-ins.

    Args:
        host: the path of hostDemo.
        plugins: the directory with GMIC.ofx.bundle.
        work: the work directory, with the user file installed.

    Returns:
        A list of problems, empty if the renders gave the expected outputs.
    """
    gmic_path = os.path.join(work, 'gmic-path')
    shutil.rmtree(gmic_path, ignore_errors=True)
    os.makedirs(gmic_path)
    source = 'user.gmic' if os.name == 'nt' else '.gmic'
    home_source = os.path.join(work, 'home', source)
    for path, text in ((os.path.join(gmic_path, USER_FILE), GMIC_PATH_FILTERS),
                       (os.path.join(gmic_path, source), GMIC_PATH_SOURCE), (home_source, HOME_SOURCE)):
        with open(path, 'w', encoding='utf-8', newline='') as f:
            f.write(text)
    env = {'GMIC_PATH': gmic_path}
    problems = []
    try:
        for pid, expected in sorted(GMIC_PATH_EXPECTED.items()):
            found, _, _ = render_report(host, plugins, work, pid, [], expected, extra_env=env)
            problems += ['%s with GMIC_PATH: %s' % (pid, p) for p in found]
        pid = sorted(EXPECTED)[0]
        result = render_plugins.render(host, [], plugins, work, TIMEOUT, (pid, CONTEXT, ['Source']),
                                       extra_env=env)
        if not result.problem:
            problems.append('%s with GMIC_PATH: rendered, but the user file in the home folder '
                            'should not be read' % pid)
    finally:
        os.remove(home_source)
    if not problems:
        print('GMIC_PATH (#206): G\'MIC\'s folder and its user source, %d filters rendered'
              % len(GMIC_PATH_EXPECTED))
    return problems + check_gmic_path_home(host, plugins, work)


def check_gmic_path_home(host, plugins, work):
    """Renders the filter of HOME_FILTER_SOURCE with GMIC_PATH the home folder (#308).

    Args:
        host: the path of hostDemo.
        plugins: the directory with GMIC.ofx.bundle.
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
            found, _, _ = render_report(host, plugins, work, HOME_FILTER_PLUGIN, [], HOME_FILTER_EXPECTED,
                                        extra_env=env)
            problems += ['%s: %s' % (name, p) for p in found]
            duplicate = HOME_FILTER_PLUGIN + '2'
            result = render_plugins.render(host, [], plugins, work, TIMEOUT, (duplicate, CONTEXT, ['Source']),
                                           extra_env=env)
            if not result.problem:
                problems.append('%s: %s rendered: the user source was read twice' % (name, duplicate))
    finally:
        os.remove(home_source)
    if not problems:
        print('GMIC_PATH (#308): the home folder\'s user source read once, %d forms' % len(HOME_FORMS))
    return problems


def run_test(host, plugins, stdlib, runs, work, name, ofxh_dir):
    """Runs both renders of the test (see the module docstring).

    Args:
        host: the path of hostDemo.
        plugins: the directory with GMIC.ofx.bundle.
        stdlib: gmic_stdlib_community.h, or None to skip the copy of the standard library.
        runs: the number of renders of each plug-in with each file.
        work: the work directory.
        name: the name of the filter file (see install_user_file()).
        ofxh_dir: the directory of the ofxh module, for check_clip_changes() and the two nodes of
            check_persistent(); None to skip them.

    Returns:
        True if the test passed.
    """
    render_plugins.write_input(os.path.join(work, 'input.pfm'))
    render_plugins.write_input(os.path.join(work, PLACE_LAYER_FILE), *PLACE_LAYER_SIZE)
    render_plugins.write_input(os.path.join(work, PRESS_LAYER_FILE), *PRESS_LAYER_SIZE)
    user_file = ''
    for case_file in sorted(glob.glob(os.path.join(HERE, 'cases', '*.gmic'))):
        with open(case_file, encoding='latin-1') as f:
            user_file += f.read()

    install_user_file(work, user_file, name)
    problems, logs, small = render_all(host, plugins, work, runs)
    problems += check_render_scale(host, plugins, work)
    problems += check_normalised_defaults(host, plugins, work)
    problems += check_cpus(host, plugins, work)
    problems += check_channels(host, plugins, work)
    problems += check_buttons(host, plugins, work)
    problems += check_labels(host, plugins, work)
    problems += check_randomize(host, plugins, work)
    problems += check_many_params(host, plugins, work)
    problems += check_status(host, plugins, work)
    problems += check_layers(host, plugins, work)
    if ofxh_dir:
        problems += check_clip_changes(plugins, work, ofxh_dir)
    else:
        print('status after clip changes (#304): not checked (no --ofxh)')
    problems += check_persistent(host, plugins, work, ofxh_dir)
    if ofxh_dir:
        problems += check_full_image_press(plugins, work, ofxh_dir)
        problems += check_persistent_memory(plugins, work, ofxh_dir)
    else:
        print('_persistent in the memory budget: not checked (no --ofxh)')
    problems += check_downsample(host, plugins, work)
    problems += check_sequence(host, plugins, work)
    problems += check_scratch_folders(host, plugins, work)
    problems += check_folder_size(host, plugins, work)
    problems += check_input_channels(host, plugins, work)
    problems += check_empty_file(host, plugins, work)
    if not any(KEPT_NOTE in log for log in logs):
        problems.append("no note that the file's own definition of 'fx_thin_edges' is kept")
    if name == USER_FILE:
        # (the result-size checks: only with the user file, see the module docstring)
        problems += check_no_multires(host, plugins, work)
        problems += check_no_temporal_access(host, plugins, work)
        problems += check_geometry(host, plugins, work)
        problems += check_scaled_geometry(host, plugins, work)
        problems += check_large_sources(host, plugins, work)
        problems += check_timeout(host, plugins, work)
        problems += check_unpredicted(host, plugins, work)
        problems += check_prediction_limit(host, plugins, work)
        problems += check_opaque_timeout(host, plugins, work)
        problems += check_status_folders(host, plugins, work, ofxh_dir)
        # (G'MIC's folder: only with the user file, which is in it)
        problems += check_faves(host, plugins, work)
        problems += check_gmic_path(host, plugins, work)
    for p in problems:
        print('FAIL (user file): ' + p)
    passed = not problems
    if not stdlib:
        return passed

    install_user_file(work, render_plugins.stdlib_text(stdlib) + '\n' + user_file, name)
    problems, logs, full = render_all(host, plugins, work, runs)
    problems += check_premade_palette(host, plugins, work)
    for log in logs:
        problems += ['unexpected: ' + line.strip() for line in log.splitlines()
                     if (DEFINED_BY in line and KEPT_NOTE not in line) or HOTFIX_WARNING in line]
    for p in problems:
        print('FAIL (user file with a copy of the standard library): ' + p)
    passed = passed and not problems
    for pid in sorted(set(small) & set(full)):
        print('%s, shortest of %d renders: %.3f s with the user file, %.3f s with a copy of the '
              'standard library in it (%+.3f s)'
              % (pid, runs, small[pid], full[pid], full[pid] - small[pid]))
    return passed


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
    # XDG_CONFIG_HOME, so that G'MIC's folder, where the plug-in looks for the update file, is
    # the HOME's .config/gmic): the update file only with --update-file, and hostDemo's own
    # multi-resolution support and temporal clip access but where a check sets MULTIRES_OFF or
    # TEMPORAL_ACCESS_OFF
    for var in ('OFX_GMIC_UPDATE_FILE', STATUS_VISIBILITY_VAR, 'OFX_GMIC_MULTIRES',
                'OFX_GMIC_TEMPORAL_ACCESS'):
        os.environ.pop(var, None)
    name = USER_FILE
    if args.update_file:
        name = update_file_name()
        os.environ['OFX_GMIC_UPDATE_FILE'] = '1'
    elif args.user_source:
        if os.name == 'nt':
            parser.error('--user-source: not on Windows (%USERPROFILE%\\user.gmic)')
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
    try:
        passed = run_test(host, os.path.abspath(args.plugins), args.stdlib, args.runs, work, name,
                          args.ofxh and os.path.abspath(args.ofxh))
    finally:
        if not args.work:
            shutil.rmtree(work, ignore_errors=True)
    if not passed:
        print('FAIL: see above' + (' (renders in %s)' % work if args.work else ''))
        return 1
    print('%s filters: %d rendered with the expected output' % (name, len(EXPECTED)))
    return 0


if __name__ == '__main__':
    sys.exit(main())
