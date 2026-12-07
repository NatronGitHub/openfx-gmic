#!/usr/bin/env python3
"""Connects and disconnects the input clips of a plug-in, as a user does in a host (#304).

hostDemo connects the clips before the instance is created and never tells the plug-in about a
change of a clip, so the user-filter test (regression/clip_changes_304.py) runs this host instead,
on openfx's HostSupport Python bindings (the ofxh module, built with -DOFX_PYTHON_BINDINGS=ON). It
also renders two instances of the plug-in in one process, which hostDemo can't
(functional/persistent.py). It runs in its own process, with the environment of a render (HOME,
where the plug-in reads the user filter file when it loads).

    PYTHONPATH=<ofxh dir> clip_changes_host.py <plug-in dir> <plug-in id> <param> '<steps>' [WxH]

steps is a JSON list of changes, each in its own begin/end instance changed bracket, as Natron makes
them: ["connect", clip, why] and ["disconnect", clip, why] (why: "user", or "plugin" as a host that
loads a project, kOfxChangePluginEdited), ["set", param, value] (a user edit) or ["press", param]
(a user's press of a push button); or renders, ["render", instance]: a render of frame 0 by the
instance 0 (the one that the changes are made on) or 1 (another instance of the plug-in, a second
node, created at its first render); or ["destroy", 1], which destroys instance 1 (a later render
by 1 creates a new one). After each step, and once all the instances are destroyed, a line
"clip_changes_host: step <n>" (then "clip_changes_host: destroyed") goes to stderr, after the
plug-in's messages about it. Source starts connected, the other inputs disconnected. Every
input is a solid image, of WxH pixels (default 64x48). The output, on stdout, is a JSON list
with, for each step, [the value of param after a change, or the red of a render's output's first
pixel times 255, rounded (null if the render failed); the number of runs for the status that it
made].
"""

import contextlib
import json
import sys

import numpy as np

import ofxh

OK = (ofxh.Stat.OK, ofxh.Stat.ReplyDefault)
WIDTH, HEIGHT = 64, 48
STATUS_PROGRESS_ID = 'eu.gmic.status'  # (the plug-in) the progress of a run for the status


class Host(ofxh.Host):
    """The host: the plug-in's messages go to stderr."""

    def message(self, message_type, message_id, text):
        print('%s: %s' % (message_type, text), file=sys.stderr)


class Clip(ofxh.ClipInstance):
    """A clip whose input, if connected, is a solid grey image."""

    def __init__(self, connected):
        super().__init__()
        self.is_connected = connected

    @property
    def connected(self):
        return self.is_output or self.is_connected

    @property
    def unmapped_bit_depth(self):
        return 'float'

    def region_of_definition(self, time, view):
        if self.is_output or not self.is_connected:
            return super().region_of_definition(time, view)
        return (0., 0., float(WIDTH), float(HEIGHT))

    def get_image(self, time, view, bounds, plane='Colour'):
        if self.is_output or not self.is_connected:
            return super().get_image(time, view, bounds, plane)
        return ofxh.ImageData(np.full((HEIGHT, WIDTH, 4), 0.5, dtype=np.float32), (0, 0, WIDTH, HEIGHT))


class Instance(ofxh.ImageEffectInstance):
    """The instance: a project of the inputs' size; counts the runs for the status."""

    def __init__(self):
        super().__init__()
        self.project_size = self.project_extent = (WIDTH, HEIGHT)
        self.project_pixel_aspect_ratio = 1.
        self.status_runs = 0

    def new_clip_instance(self, desc, index):
        return Clip(desc.name == 'Source')

    def persistent_message(self, message_type, message_id, text):
        """A message on the node: to stderr, as the host's messages."""
        print('persistent %s: %s' % (message_type, text), file=sys.stderr, flush=True)

    def progress_start(self, message, progress_id):
        if progress_id == STATUS_PROGRESS_ID:
            self.status_runs += 1


def check(what, stat):
    """Raises RuntimeError if an action failed."""
    if stat not in OK:
        raise RuntimeError('%s failed: %r' % (what, stat))


def render(inst):
    """Renders frame 0 of an instance, over the project.

    Args:
        inst: the instance.

    Returns:
        The red of the output's first pixel, times 255 (G'MIC's value), rounded; None if the render
        failed.

    Raises:
        RuntimeError: an action other than the render failed.
    """
    stat, _ = inst.get_region_of_definition_action(0.)
    check('getRegionOfDefinition', stat)
    window = inst.project_pixel_rect()
    check('beginSequenceRender', inst.begin_sequence_render_action(0., 0.))
    stat, outputs = inst.render_action(0., window)
    check('endSequenceRender', inst.end_sequence_render_action(0., 0.))
    if stat not in OK:
        return None
    return round(float(outputs['Colour'].pixels[0, 0, 0]) * 255)


def run(plugin_dir, plugin_id, param, steps):
    """Creates an instance of the plug-in and makes the changes.

    Args:
        plugin_dir: the directory of the plug-in's bundle.
        plugin_id: the plug-in id.
        param: the parameter whose value is reported.
        steps: the changes (see the module docstring).

    Returns:
        For each step, [the value of param after a change, or the red of a render (see render());
        the number of runs for the status it made].

    Raises:
        LookupError: the plug-in is not in plugin_dir.
        RuntimeError: an action failed.
    """
    ofxh.init(Host(), [plugin_dir], use_env_path=False)
    try:
        plugin = ofxh.get_plugin(plugin_id)
        if plugin is None:
            raise LookupError('no plug-in %s in %s' % (plugin_id, plugin_dir))
        obj = Instance()
        with contextlib.ExitStack() as instances, ofxh.create_instance(plugin, 'filter', obj) as inst:
            check('createInstance', inst.create_instance_action())
            check('getClipPreferences', inst.get_clip_preferences_action())
            other = None  # instance 1, at its first render
            results = []
            for k, step in enumerate(steps):
                obj.status_runs = 0
                if k:
                    print('clip_changes_host: step %d' % (k - 1), file=sys.stderr, flush=True)
                if step[0] == 'destroy':
                    if other is not None:
                        other.close()
                        other = None
                    results.append([None, 0])
                    continue
                if step[0] == 'render':
                    if step[1] == 1 and other is None:
                        other = instances.enter_context(ofxh.create_instance(plugin, 'filter', Instance()))
                        check('createInstance', other.create_instance_action())
                        check('getClipPreferences', other.get_clip_preferences_action())
                    results.append([render(other if step[1] == 1 else inst), obj.status_runs])
                    continue
                if step[0] in ('set', 'press'):
                    name, why = step[1], 'user'
                    if step[0] == 'set':
                        check('set_param', inst.set_param(name, step[2]))
                else:
                    action, name, why = step
                    inst.clip(name).is_connected = action == 'connect'
                    # (a host gets the clip preferences of the new inputs before it tells the plug-in)
                    check('getClipPreferences', inst.get_clip_preferences_action())
                check('beginInstanceChanged', inst.begin_instance_changed_action(why))
                if step[0] in ('set', 'press'):
                    check('instanceChanged', inst.param_changed_action(name, why, 0.))
                else:
                    check('instanceChanged', inst.clip_changed_action(name, why, 0.))
                check('endInstanceChanged', inst.end_instance_changed_action(why))
                results.append([inst.get_param(param, 0.), obj.status_runs])
            if steps:
                print('clip_changes_host: step %d' % (len(steps) - 1), file=sys.stderr, flush=True)
        print('clip_changes_host: destroyed', file=sys.stderr, flush=True)
        return results
    finally:
        ofxh.shutdown()


def main(argv):
    global WIDTH, HEIGHT  # pylint: disable=global-statement
    if len(argv) not in (5, 6):
        print(__doc__, file=sys.stderr)
        return 2
    if len(argv) == 6:
        WIDTH, HEIGHT = (int(n) for n in argv[5].split('x'))
    print(json.dumps(run(argv[1], argv[2], argv[3], json.loads(argv[4]))))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv))
