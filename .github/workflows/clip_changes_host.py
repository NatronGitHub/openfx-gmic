#!/usr/bin/env python3
"""Connects and disconnects the input clips of a plug-in, as a user does in a host (#304).

hostDemo connects the clips before the instance is created and never tells the plug-in about a
change of a clip, so user_filters_test.py (check_clip_changes) runs this host instead, on openfx's
HostSupport Python bindings (the ofxh module, built with -DOFX_PYTHON_BINDINGS=ON). It runs in its
own process, with the environment of a render (HOME, where the plug-in reads the user filter file
when it loads).

    PYTHONPATH=<ofxh dir> clip_changes_host.py <plug-in dir> <plug-in id> <param> '<steps>'

steps is a JSON list of changes, each in its own begin/end instance changed bracket, as Natron makes
them: ["connect", clip, why] and ["disconnect", clip, why] (why: "user", or "plugin" as a host that
loads a project, kOfxChangePluginEdited), or ["set", param, value] (a user edit). Source starts
connected, the other inputs disconnected. Every input is a solid image. The output, on stdout, is a
JSON list with, for each step, [the value of param after it, the number of runs for the status it
made].
"""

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

    def progress_start(self, message, progress_id):
        if progress_id == STATUS_PROGRESS_ID:
            self.status_runs += 1


def check(what, stat):
    """Raises RuntimeError if an action failed."""
    if stat not in OK:
        raise RuntimeError('%s failed: %r' % (what, stat))


def run(plugin_dir, plugin_id, param, steps):
    """Creates an instance of the plug-in and makes the changes.

    Args:
        plugin_dir: the directory of the plug-in's bundle.
        plugin_id: the plug-in id.
        param: the parameter whose value is reported.
        steps: the changes (see the module docstring).

    Returns:
        For each change, [the value of param after it, the number of runs for the status it made].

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
        with ofxh.create_instance(plugin, 'filter', obj) as inst:
            check('createInstance', inst.create_instance_action())
            check('getClipPreferences', inst.get_clip_preferences_action())
            results = []
            for step in steps:
                obj.status_runs = 0
                if step[0] == 'set':
                    _, name, value = step
                    check('set_param', inst.set_param(name, value))
                    why = 'user'
                else:
                    action, name, why = step
                    inst.clip(name).is_connected = action == 'connect'
                    # (a host gets the clip preferences of the new inputs before it tells the plug-in)
                    check('getClipPreferences', inst.get_clip_preferences_action())
                check('beginInstanceChanged', inst.begin_instance_changed_action(why))
                if step[0] == 'set':
                    check('instanceChanged', inst.param_changed_action(name, why, 0.))
                else:
                    check('instanceChanged', inst.clip_changed_action(name, why, 0.))
                check('endInstanceChanged', inst.end_instance_changed_action(why))
                results.append([inst.get_param(param, 0.), obj.status_runs])
            return results
    finally:
        ofxh.shutdown()


def main(argv):
    if len(argv) != 5:
        print(__doc__, file=sys.stderr)
        return 2
    print(json.dumps(run(argv[1], argv[2], argv[3], json.loads(argv[4]))))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv))
