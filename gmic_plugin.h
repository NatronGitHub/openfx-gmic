/*
 #
 #  File        : gmic_plugin.h
 #
 #  Description : The G'MIC side of the OpenFX plug-in (gmic_plugin.cpp), used by the
 #                OpenFX Support library glue (gmic_ofx.cpp): the filters, their parameters,
 #                and the G'MIC runs
 #
 #  Licenses    : CeCILL-C or CeCILL v2.0, as gmic_plugin.cpp
 #
*/

#ifndef GMIC_PLUGIN_H
#define GMIC_PLUGIN_H

#include <array>
#include <cassert>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "gmic_parameter.h"
#include "gmic_libc.h"

namespace OFX {
class ImageEffect;
}

// G'MIC gets values in [0, 255]: the images and the colour parameters (0 to 1 in OFX) are converted
// to and from that range
constexpr float kGmicValueScale = 255.f;

// the parameters that the clip preferences depend on (see pluginSetup and getClipPreferences)
constexpr const char* kAnimateSeedParam = "Animate Random Seed";
constexpr const char* kOutputLayerParam = "Output Layer";
// patch matching (G'MIC's matchpatch) in a fixed grid of tiles, whose result doesn't depend on
// the threads (issue #396, see pluginSetup)
constexpr const char* kReproducibleParam = "Reproducible Results";
constexpr bool kReproducibleDefault = true; // on: compositing must be reproducible (issue #396)
// the tiles per side of the grid with Reproducible Results on (also the default of gmic_cli, in
// patches/gmic-matchpatch-grid.sh): the results depend on it, so changing it changes the images
constexpr int kReproducibleGrid = 4;
// renders with the filter's preview command (see pluginProcess); the OFX glue enables the
// parameters that only the preview command uses (Parameter::draftModeOnly) when it is on
constexpr const char* kDraftModeParam = "Preview/Draft Mode";
// the first option of the Output Layer parameter, "Merged", its default (issue #207): the results
// composited into one image by G'MIC's gui_merge_layers, which approximates what GIMP shows of the
// separate layers that G'MIC-Qt's Apply gives it
constexpr int kOutputLayerMerged = 0;
// the last option of the Output Layer parameter, "Frame" (issue #65): see pluginProcess
constexpr int kOutputLayerFrame = 11;
// Resize Mode (issue #175): Fixed (Inplace) gives Source's rectangle (a result of another size is
// placed as with Dynamic, then cropped or padded, #238), Dynamic (the default) the result's own
// size and position, which the region of definition declares (see pluginResultGeometry); Downsample
// 1/N (2 to 5) processes a downsampled input and resizes the result to Source's size
constexpr const char* kResizeModeParam = "Resize Mode";
// the time limit of the prediction of the result's size (Resize Mode Dynamic, issue #228), in
// seconds: 0 is automatic (see pluginResultGeometry)
constexpr const char* kPredictionLimitParam = "Size Prediction Limit (s)";
// the choice of the filter's G'MIC-Qt faves (issue #185), at the top of the panel: picking one
// sets the parameters to its values (see pluginApplyFave), then the choice goes back to its first
// option, kFaveNone. Not saved, not animated, no render; hidden for a filter without faves.
constexpr const char* kFaveParam = "Fave";
constexpr const char* kFaveNone = "-";
// the push button that gives the filter's "~" parameters (Parameter::random) random values, as
// G'MIC-Qt's randomize button (see pluginRandomize), at the top of the panel, for the filters
// that have such parameters only. Its name is no G'MIC parameter's: its label is "Randomize".
constexpr const char* kRandomizeParam = "RandomizeParameters";
constexpr int kResizeModeFixed = 0;
constexpr int kResizeModeDynamic = 1;
// Sequence generators (issue #255, EffectData::sequence): the frame that the filter runs at, and
// where its results start as frames, from that frame (not animated, see pluginSetup)
constexpr const char* kInputFrameParam = "Input Frame";
constexpr const char* kOutputOffsetParam = "Output Offset";

// The number of plug-ins, one per G'MIC filter (the filters are loaded on first use).
int getNofPlugins();

// The identifier, label, grouping and version of plug-in pluginIndex (the description: see
// pluginSetup).
gmic_ofx::PluginInfo getPluginInfo(int pluginIndex);

// The parameters of plug-in pluginIndex, whose info is pluginInfo (getPluginInfo): the filter's
// own, then the layers, layer times and advanced options that the plug-in adds; also makes the
// description of the plug-in. The ParamType::Layer parameters are the input clips, the
// first one Source.
std::unique_ptr<gmic_ofx::GlobalData> pluginSetup(int pluginIndex, const gmic_ofx::PluginInfo& pluginInfo);

// G'MIC's global variable _persistent of a node, kept between its G'MIC runs, as G'MIC-Qt keeps it
// for the filter it shows (PersistentMemory.cpp in GreycLab/gmic-qt): a run starts with the value
// that the last successful run left (its raw bytes, as GmicRunState::persistent; null or empty:
// undefined). G'MIC-Qt's memory belongs to one image, the one it was opened on; here the inputs
// change (another frame, an upstream edit, a render scale): the value is kept with a key of the
// inputs of the run that left it, and with the parameter values that the run's status set, which
// G'MIC-Qt's parameters then have (PersistentRun in gmic_plugin.cpp): a run on other inputs, or
// whose parameters don't have them, starts empty. In memory only, never saved. Behind a mutex (C++
// Core Guidelines CP.20): the renders of the node's render clones, on several threads, and the runs
// for the status read and replace it. A run reads it once, when it starts (shared, not copied: a
// value is never modified, only replaced), and replaces it when it ends: of two runs at the same
// time, the one that ends last wins. A run that started before clear() can't replace it (the
// generation changed). Its memory counts in the budget of the results kept for Output Layer
// "Frame" (OFX_GMIC_FRAME_CACHE_MB), which may empty it, as clear() (see gmic_plugin.cpp).
class GmicPersistent
{
public:
	struct Value
	{
		std::shared_ptr<const std::string> bytes; // null: none
		std::string inputs; // the key of the inputs of the run that left it
		// the G'MIC arguments that the statuses of the runs that left it set: (index in
		// GlobalData::param, argument)
		std::vector<std::pair<int, std::string>> statusArguments;
		unsigned long long generation = 0; // the clears before it
	};
	GmicPersistent() = default;
	// (its memory is counted with the results kept for Output Layer "Frame": see gmic_plugin.cpp)
	~GmicPersistent();
	GmicPersistent(const GmicPersistent&) = delete;
	GmicPersistent& operator=(const GmicPersistent&) = delete;
	Value get() const;
	// replaces the value with "value" (its generation is ignored), left by a run that started with
	// "start" (get()): nothing if clear() was called since. A value larger than the memory budget
	// is not kept (none instead): then true, with a log line, unless the budget is 0.
	bool set(const Value& start, Value value);
	void clear();
	// clear(), without counting the memory again (for gmic_plugin.cpp's budget, which is locked):
	// the old value, for the caller to free after unlocking
	Value take();
	// the size of the value, in bytes
	size_t size() const;

private:
	mutable std::mutex _mutex;
	Value _value;
};

// The G'MIC state of an instance: the options of its G'MIC runs, its node's _persistent, and its
// entry in the results kept for Output Layer "Frame" (released on destruction).
class GmicInstanceData
{
public:
	// the state of runs that have no node, with no _persistent: the probes of the result's size,
	// and the options of the runs for the status (which get the node's _persistent from the effect)
	GmicInstanceData();
	// the state of an instance of the node "node", the handle of its output clip: the instances
	// with the same handle (Natron's render clones and their instance) have the same _persistent
	// (see pluginNodePersistent)
	explicit GmicInstanceData(const void* node);
	~GmicInstanceData();
	// options points into errorMessage: neither copied nor moved
	GmicInstanceData(const GmicInstanceData&) = delete;
	GmicInstanceData& operator=(const GmicInstanceData&) = delete;

	// the options of the G'MIC runs (gmic_plugin_call)
	gmic_interface_options& options() { return _options; }
	// the node's _persistent, null for an instance data without node
	GmicPersistent* persistent() const { return _persistent.get(); }
	// the node (see the constructor), null for an instance data without node
	const void* node() const { return _node; }

private:
	gmic_interface_options _options;
	std::array<char, 256> _errorMessage; // _options.error_message_buffer
	std::shared_ptr<GmicPersistent> _persistent;
	const void* _node = nullptr;
};

// An error on the node: a persistent message (cleared by the next successful render, with
// effect.clearPersistentMessage()) if the host has them, else a modal message titled modalId.
// (Defined in gmic_ofx.cpp.)
void showRenderError(OFX::ImageEffect& effect, const std::string& msg, const std::string& modalId = std::string());
// A warning on the node after a successful render: a persistent warning message (cleared, or
// replaced, by the next render), if the host has them; on hosts that lack or refuse persistent
// messages, the log (gmicLog), one line per line of msg with filterName and the frame (time),
// since a modal message would interrupt every render. (Defined in gmic_ofx.cpp.)
void showRenderWarning(OFX::ImageEffect& effect, const std::string& filterName, double time, const std::string& msg);

// A test aid that makes the plug-in act as on a host without a property: the environment variable
// var, read once (at construction), set to 0; another value is ignored, with a note. Called with
// the host's property, it gives it, or false if var is 0, with a note, once, if the host has it.
// property names it in the note (e.g. "multi-resolution support"). (A function-local static of
// the function that reads the property.)
class HostPropertyTestAid
{
public:
	HostPropertyTestAid(const char* var, const char* property);
	bool operator()(bool hostProperty) const;

private:
	const char* _var;
	const char* _property;
	bool _forcedOff = false;
	mutable std::once_flag _noted;
};

// Does the plug-in pass Source through, without running G'MIC? (A filter with no command, e.g. most
// About pages: EffectData::command is empty.) Its effect is then the identity (isIdentity), and
// render copies Source without calling pluginProcess.
bool pluginPassesSourceThrough(const gmic_ofx::GlobalData& globalData);

// Is the plug-in a sequence generator (issue #255)? A filter of G'MIC's Sequences folders, which
// makes an animation from one image: the plug-in has the Input Frame and Output Offset parameters,
// and the OFX glue runs the filter at the Input Frame whatever the render time (Source, the
// layers and the parameters at that frame: SequenceData::time), and gives SequenceData::frameTime
// the render time and SequenceData::frameRangeStart the first frame of the sequence. With Output
// Layer "Frame", their default, frame t is then result [t - frameRangeStart], transparent black
// outside the results (see pluginProcess).
bool pluginIsSequence(const gmic_ofx::GlobalData& globalData);

// Does the filter accept render scales? Yes if its preview factor ends with "+"
// (EffectData::PreviewFactor::Accurate): its author says that its preview is right at any zoom.
// Natron then renders it at its render scale (proxy mode, zoomed-out viewer); the other filters
// refuse render scales other than 1 there, and Natron renders them at full size (see
// refuseRenderScale in gmic_ofx.cpp, issue #179).
bool pluginSupportsRenderScale(const gmic_ofx::GlobalData& globalData);

// Run G'MIC on sequenceData's input images (float planar RGBA, values up to 255), into its
// outWorld buffer, with the parameter values of sequenceData. Polls effect.abort() while G'MIC
// runs, and reports G'MIC's errors on effect. False if the output is not valid (G'MIC failed,
// or the render was aborted). The G'MIC runs start with the _persistent of the instance's node
// (instanceData.persistent()), which each successful run replaces with what it leaves.
bool pluginProcess(gmic_ofx::SequenceData& sequenceData, const gmic_ofx::GlobalData& globalData, GmicInstanceData& instanceData,
	OFX::ImageEffect& effect);

// What pluginRunStatus did (C++ Core Guidelines F.21: the outputs in one struct)
struct GmicStatusRun
{
	// the filter parameters (indices in GlobalData::param) whose G'MIC argument the status changed
	// (for a removable point: the point if its coordinates changed, its checkbox if it was
	// removed or put back), in order; never a push button
	std::vector<int> changed;
	// the new display status of each parameter whose visibility follows the status
	// (Parameter::followsStatus), as (index in GlobalData::param, status), in order, after a
	// successful run (issue #173): G'MIC-Qt's FilterParametersWidget::setVisibilityStates(). Its
	// initial state for a value that the status gives without a visibility, or for every value if
	// the status gives none; empty (no change) if the filter's visibility never changes, or if the
	// status has visibilities for another number of values than the parameters (logged).
	std::vector<std::pair<int, gmic_ofx::DisplayStatus>> visibility;
	std::string error; // G'MIC's message, if the run failed
	bool cancelled = false; // the user cancelled the run (the host's Cancel)
	// after an edit: the run took more than G'MIC-Qt's preview timeout (plus a margin) and was
	// stopped, or didn't start because an earlier run of the filter was still going in the
	// background (both logged)
	bool timedOut = false;
	// why the run changed nothing, for the user: no preview command, or a status with another
	// number of values than the parameters
	std::string warning;
	// the value that the status gives each float parameter that it sets, as a double (sequenceData
	// has a float: the status's "0.3" stays 0.3)
	std::map<int, double> exact;
};

// G'MIC-Qt's run of the filter's preview command after a change of its parameters, for the status
// that the run leaves (MainWindow.cpp in GreycLab/gmic-qt: onPreviewImageAvailable(),
// onGUIDynamismRunDone()): runs the preview command with sequenceData's values, as the run made
// before the main command of a preview-first filter (see pluginProcess), on its input images
// scaled down to G'MIC-Qt's preview size (at most 512 pixels; not for a filter whose preview is of
// the full image, "*"), with G'MIC-Qt's _preview_timeout,
// and sets in sequenceData the values that its status gives (FilterParametersWidget::setValues()
// in G'MIC-Qt), and gives the visibilities (GmicStatusRun::visibility). Its own results are
// discarded. Called from the instance changed action, for the press of a push button (issue
// #174, with the button at 1) and after a user edit of a statusOnEdit filter's parameters (issue
// #173): the host's progress starts at once, and the user's Cancel stops the run. Uses its own G'MIC options, so that a render of the
// same instance may run at the same time. press: the run of a push button, which has no time limit,
// else after an edit, which stops a little after the preview timeout (GmicStatusRun::timedOut). Both
// return at most a few seconds after that stop or the user's Cancel, even if G'MIC is slow to stop
// (the run then finishes in the background). Nothing changes if the filter has no preview
// ("_none_"), if there is no Source image, if the run is cancelled or timed out, if the status is
// empty or has another number of values than the parameters (logged), or if G'MIC fails.
// The run starts with persistent's value, and replaces it with the one it leaves if it succeeds,
// as a preview run in G'MIC-Qt (null: neither).
GmicStatusRun pluginRunStatus(gmic_ofx::SequenceData& sequenceData, const gmic_ofx::GlobalData& globalData, GmicPersistent* persistent,
	OFX::ImageEffect& effect, bool press);

// The faves of the plug-in's filter in G'MIC-Qt's faves file now (gmic_qt_faves.json in G'MIC's
// folder, read again; see GlobalData::faves), for a host that can change the options of a choice
// (Natron's dynamic choices). The file is read and matched as when the plug-in was loaded (see
// pluginSetup), without the messages on what is left out, which the load logged once.
std::vector<gmic_ofx::Fave> pluginReadFaves(const gmic_ofx::GlobalData& globalData);

// Sets in sequenceData the values that a fave of the filter gives, as a status gives them (see
// pluginRunStatus), but for an empty value, which empties a text parameter (G'MIC-Qt's setValue()).
// G'MIC-Qt's FilterParametersWidget::build() sets them over the defaults, this over sequenceData's
// values: they differ only for a value that a parameter can't read, which keeps sequenceData's.
// The result has the parameters whose G'MIC argument changed (changed), the floats' exact values
// (exact), and the fave's visibilities (visibility; its initial state for an unspecified one, or
// for every parameter if the fave has none, or not one per value, logged); nothing changes if the
// fave doesn't have one value per G'MIC argument (pluginSetup leaves such faves out).
GmicStatusRun pluginApplyFave(const gmic_ofx::Fave& fave, const gmic_ofx::GlobalData& globalData, gmic_ofx::SequenceData& sequenceData);

// Gives the filter's "~" parameters (Parameter::random) in sequenceData random values, as
// G'MIC-Qt's randomize(): a float or an integer in its range, a choice's option, a boolean, a
// colour's RGB channels in 0..255 and its alpha (if it has one) in 164..255, a point in 0..100% of
// Source, and a text of 5 to 30 random letters, digits and spaces. The other parameters keep their
// values. Returns the parameters whose value changed.
std::vector<int> pluginRandomize(const gmic_ofx::GlobalData& globalData, gmic_ofx::SequenceData& sequenceData);

// kOfxActionPurgeCaches: drop the results kept for Output Layer "Frame", of every instance, and
// the _persistent of the instance's node (instanceData), which a filter rebuilds: the host asks
// for the memory, or, on Natron, resets the node's parameters (Restore Default Values), where
// G'MIC-Qt's Reset empties it too (MainWindow::onReset())
void pluginPurgeCaches(GmicInstanceData& instanceData);

// kOfxActionUnload of the binary's last loaded plug-in: waits for the runs that measure a result's
// size whose callers stopped waiting for them (past their time limit, G'MIC not stopped yet), which
// run the binary's code
void pluginJoinAbandonedRuns() noexcept;

// the Output Layer parameter of an instance changed (any reason), to the option outputLayer
void pluginOutputLayerChanged(GmicInstanceData& instanceData, int outputLayer);

// The size and position of the result that a render outputs, in pixels: its offset from the
// top-left corner of the first input (Source), x to the right and y down as in G'MIC (the pos(x,y)
// in the result's name, as G'MIC-Qt's hosts read it), and its size; only if the run's results
// are a layout, some of them with a non-zero pos (tiles, speech bubbles). Otherwise the results
// have no position of their own (no pos, G'MIC's default pos(0,0), an input's name: e.g. an
// upscale, a frame, a rotation, a crop) and keep Source's bottom-left corner, the origin of OFX
// images, so that a larger one grows up and to the right (issue #238): atSourceBottom, x and y 0.
struct ResultGeometry
{
	int x = 0;
	int y = 0;
	int width = 0;
	int height = 0;
	bool atSourceBottom = false; // no position of its own: at Source's bottom-left corner
	// its bottom row in pixels (y up), for Source's rows [sourceY1, sourceY2); without the margin
	int bottom(int sourceY1, int sourceY2) const
	{
		assert(!atSourceBottom || (x == 0 && y == 0));
		return atSourceBottom ? sourceY1 : sourceY2 - y - height;
	}
	// a transparent margin around it in the region of definition, in pixels (0 or 1 per side:
	// left, top, right, bottom, G'MIC's orientation): a refined prediction that is not an exact
	// fraction may be 1 pixel off (see pluginResultGeometry), its size on the side away from its
	// corner (right, and bottom, or top if atSourceBottom); a result within it fits the output
	int marginLeft = 0;
	int marginTop = 0;
	int marginRight = 0;
	int marginBottom = 0;
	bool hasMargin() const { return marginLeft || marginTop || marginRight || marginBottom; }
};

// Does the output keep the result's size with Resize Mode Fixed and Dynamic (issue #175)? Only on
// a host with multi-resolution (and without the test aid OFX_GMIC_MULTIRES=0): on the others, the
// output keeps Source's size, the result is resized to it as before, and there is no probe
// (pluginResultGeometry).
bool pluginKeepsResultSize();

// Resize Mode Dynamic (issue #175): the geometry of the result that a render with sequenceData's
// values and input sizes gives, for the region of definition, which OFX needs before the render.
// Runs the filter as the render does (pluginProcess), on a worker thread, on small, thin and check
// probes, opaque gradient images (their data is ignored: the region of definition action has no
// images), and predicts the size and position at the real size from affine fits (fitAxis, fitPlane
// in gmic_plugin.cpp); a fit that fails, a size that isn't affine, a probe that fails or a slow
// first probe gets one probe at the real size, exact. A Source no larger than the probes would be
// (by area, see kSmallProbesPixels) is probed at its own size. The probes and predictions are kept
// for their command lines and input sizes (for Output Layer "Frame", per frame), so that they run
// again only when these change; a lookup of a probe that is running waits for it. All within the
// node's Size Prediction Limit (automatic: 10 s, 30 min in a host that renders in the background,
// kOfxImageEffectHostPropIsBackground; in a background host, a set value only raises it). Empty if
// the host has no multi-resolution (pluginKeepsResultSize, which the test aid OFX_GMIC_MULTIRES can
// override), if even the probe at the real size failed, ran out of memory or past the time limit
// (logged; a timeout is remembered for a while, see timedOutRecently), or if it gave no or an empty
// result: the output then keeps Source's region of definition. After a prediction that failed or
// timed out (not one that left the cache), the render that finds a result of another size keeps its
// geometry as the prediction, for the next queries (issue #228).
std::optional<ResultGeometry> pluginResultGeometry(const gmic_ofx::SequenceData& sequenceData, const gmic_ofx::GlobalData& globalData);

// Does a render with sequenceData's values and inputs give an opaque output: results with no alpha
// channel (gray or RGB), all of Source's size and at its place (no transparent padding)? For the
// output's premultiplication when Source is opaque (getClipPreferences): a G'MIC node after it then
// gets RGB too, as G'MIC-Qt's next filter on a layer without alpha. Empty for a filter without
// command, a sequence generator (transparent outside its sequence), without Source, or if the run
// failed or ran out of time.
std::optional<bool> pluginResultIsOpaque(const gmic_ofx::SequenceData& sequenceData, const gmic_ofx::GlobalData& globalData);

// A sequence generator with Output Layer "Frame" (issue #255): the number of results, i.e. frames,
// that a render with sequenceData's values and input sizes gives, for the time domain, which OFX
// needs before the render. It depends on the parameters (e.g. Frames, Inter-Frames) and maybe on
// the number of inputs, not on their pixels: one run of the filter, as the render runs it, on
// gradient probes of the inputs at the size of the first small probe of pluginResultGeometry,
// kept for its command line and input sizes (with the probes), so that it runs again only when
// they change; within the node's Size Prediction Limit. Empty for the other plug-ins or Output
// Layers, if there is no Source, or if the run failed, ran out of memory or time (logged) or
// gave no result. With LengthRun::LookUp, the filter doesn't run: the length kept by a run with
// these values, empty if there was none (issue #293).
enum class LengthRun { Measure, LookUp };
std::optional<unsigned int> pluginSequenceLength(const gmic_ofx::SequenceData& sequenceData, const gmic_ofx::GlobalData& globalData,
	LengthRun lengthRun);

#endif
