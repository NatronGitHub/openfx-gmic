"""The folder() and fileout() parameters of a filter, and the plug-in's measuring runs (#291, #314).

User File Sequence Files (folders.gmic, a sequence generator) saves its frames into its Output
Folder (https://github.com/NatronGitHub/openfx-gmic/issues/291): rendered on a large Source, the
folder must hold only the render's frames, at the output's size, and its Last Frame file (#314), not
those of the plug-in's length run and size probes, which write into temporary copies of the folders
and remove them (nothing at frame 0, before the sequence); the press of User File Folder Export's
button must export into its Folder. User File Folder Size, rendered on a large Source, sizes its
result from an image in its Folder and saves its input there: the size probes must read the image
(the output has its size, without a warning), and the folder must hold only the image and the
render's file.
"""
import os
import shutil
import tempfile
import render_plugins
import harness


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
# (#291) the start of the name of the plug-in's temporary folders (ScratchFolders)
SCRATCH_PREFIX = 'openfx-gmic-'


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
        plugins: the directory with GMICn.ofx.bundle.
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
        (SEQUENCE_FILES_PLUGIN, harness.LARGE_SOURCE_ARGS, harness.GENERAL_CONTEXT, [], '1', 'render'),
        (SEQUENCE_FILES_PLUGIN, harness.LARGE_SOURCE_ARGS, harness.GENERAL_CONTEXT, [], '0', 'none'),
        (FOLDER_EXPORT_PLUGIN, ['-s', 'Export'], harness.CONTEXT, ['Source'], '1', 'export'),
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
            result = render_plugins.render(host, args, plugins, work, harness.TIMEOUT, (pid, context, clips),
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
        plugins: the directory with GMICn.ofx.bundle.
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
            args = harness.LARGE_SOURCE_ARGS + ['-s', 'Folder=' + folder]
            result = render_plugins.render(host, args, plugins, work, harness.TIMEOUT,
                                           (FOLDER_SIZE_PLUGIN, harness.CONTEXT, []),
                                           extra_env={'TMPDIR': tmp, 'TMP': tmp, 'TEMP': tmp})
            if result.problem:
                problems.append('%s: %s %s' % (name, result.problem, ' '.join(result.errors)))
                continue
            first = harness.first_render(result.report)
            output = first.get('output') or {}
            # Source's size in pixels (hostDemo makes it, with its pixel aspect ratio)
            src = harness.source_rod(first)
            source = harness.LARGE_SOURCE
            if len(src) == 4:
                source = (round((src[2] - src[0]) / harness.source_par(result.report)), round(src[3] - src[1]))
            size = FOLDER_SIZE if predicted else source
            if (output.get('w'), output.get('h')) != size:
                problems.append('%s: the output is %sx%s, expected %dx%d'
                                % ((name, output.get('w'), output.get('h')) + size))
            if (harness.GEOMETRY_WARNING in result.log) == predicted:
                problems.append('%s: %s' % (name, misread if predicted else
                                            'no warning that the result does not match the output'))
            if predicted:
                magenta = (1.0, 0.0, 1.0, 1.0)
                problems += ['%s: %s' % (name, p) for p in harness.check_output(result.report, magenta)]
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
        args = harness.LARGE_SOURCE_ARGS + ['-s', 'Output Folder=' + folder,
                                            '-s', 'Last Frame=' + os.path.join(folder, 'openfx_test_last.cimg')]
        result = render_plugins.render(host, args, plugins, work, harness.TIMEOUT,
                                       (SEQUENCE_FILES_PLUGIN, harness.GENERAL_CONTEXT, []), frame='1')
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


def run(ctx):
    """Runs the checks of this case file.

    Args:
        ctx: the run's harness.Context.

    Returns:
        A list of problems, empty if every check passed.
    """
    problems = check_scratch_folders(ctx.host, ctx.plugins, ctx.work)
    return problems + check_folder_size(ctx.host, ctx.plugins, ctx.work)
