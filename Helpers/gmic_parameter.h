/* -*- Mode:C++; c-file-style:"gnu"; indent-tabs-mode:t; tab-width:2; c-basic-offset: 2 -*- */
/*
 #
 #  File        : gmic_parameter.h
 #
 #  Description : The parameter model of the plug-in (formerly Helpers/RFX_Parameter.h): the
 #                parameters of a plug-in (pluginSetup, gmic_plugin.cpp), their values and the
 #                images of a render, shared by the G'MIC side and the OpenFX glue (gmic_ofx.cpp)
 #
 #  Copyright   : Tobias Fleischer / reduxFX Productions (http://www.reduxfx.com),
 #                openfx-gmic contributors
 #
 #  Licenses        : This file is 'dual-licensed', you have to choose one
 #                    of the two licenses below to apply.
 #
 #                    CeCILL-C
 #                    The CeCILL-C license is close to the GNU LGPL.
 #                    ( http://www.cecill.info/licences/Licence_CeCILL-C_V1-en.html )
 #
 #                or  CeCILL v2.0
 #                    The CeCILL license is compatible with the GNU GPL.
 #                    ( http://www.cecill.info/licences/Licence_CeCILL_V2-en.html )
 #
 #  This software is governed either by the CeCILL or the CeCILL-C license
 #  under French law and abiding by the rules of distribution of free software.
 #  You can  use, modify and or redistribute the software under the terms of
 #  the CeCILL or CeCILL-C licenses as circulated by CEA, CNRS and INRIA
 #  at the following URL: "http://www.cecill.info".
 #
 #  As a counterpart to the access to the source code and  rights to copy,
 #  modify and redistribute granted by the license, users are provided only
 #  with a limited warranty  and the software's author,  the holder of the
 #  economic rights,  and the successive licensors  have only  limited
 #  liability.
 #
 #  In this respect, the user's attention is drawn to the risks associated
 #  with loading,  using,  modifying and/or developing or reproducing the
 #  software by the user in light of its specific status of free software,
 #  that may mean  that it is complicated to manipulate,  and  that  also
 #  therefore means  that it is reserved for developers  and  experienced
 #  professionals having in-depth computer knowledge. Users are therefore
 #  encouraged to load and test the software's suitability as regards their
 #  requirements in conditions enabling the security of their systems and/or
 #  data to be ensured and,  more generally, to use and operate it in the
 #  same conditions as regards security.
 #
 #  The fact that you are presently reading this means that you have had
 #  knowledge of the CeCILL and CeCILL-C licenses and that you accept its terms.
 #
*/

#ifndef GMIC_PARAMETER_H
#define GMIC_PARAMETER_H

#include <array>
#include <string>
#include <utility>
#include <vector>

#include "gmic_faves.h"

namespace gmic_ofx {

// arbitrary bounds :)
constexpr int kMaxLayers = 32;

// flags of a boolean parameter that enables the point parameter just before it (a G'MIC removable
// point, issue #79): it is not passed to G'MIC, the point is passed as nan,nan when it is off, and
// the OFX glue disables the point (and so its overlay handle) then
constexpr int kParamFlagsPointEnabled = 0x100; // distinct from the ParamType::Text flags (kParamFlagsText*)

// flags of a ParamType::Text parameter: the G'MIC parameter type that it comes from, which gives
// its OFX string type (gmic_ofx.cpp) and how the plug-in passes and sets its value (gmic_plugin.cpp)
constexpr int kParamFlagsTextSingleLine = 0; // text(), and the Command parameter
constexpr int kParamFlagsTextMultiLine = 1;  // text(1,...)
constexpr int kParamFlagsTextFile = 2;       // file()
constexpr int kParamFlagsTextFolder = 3;     // folder()
constexpr int kParamFlagsTextLabel = 4;      // note() or link(), not passed to G'MIC
constexpr int kParamFlagsTextFileIn = 5;     // filein()
constexpr int kParamFlagsTextFileOut = 6;    // fileout(), a file that the filter writes (issue #314)
constexpr int kParamFlagsTextValue = 7;      // value(), hidden (issue #254)

// flags of a color() parameter (ParamType::Color): with an alpha channel (color(R,G,B,A),
// color(#RRGGBBAA)), an RGBA parameter passing 4 values to G'MIC; without, an RGB parameter passing
// 3, as in G'MIC-Qt
constexpr int kParamFlagsColorRGB = 3;
constexpr int kParamFlagsColorRGBA = 4;

// Layer times (issue #63), defined by the G'MIC plug-in for the filters with layer inputs, used by
// the OFX glue: each layer input (all but Source) has an integer parameter "<clip name> Time
// Offset" (it is fetched at the render time plus this offset), and the first "Layers from Source"
// layer inputs are taken from Source instead of their own clip
constexpr const char* kLayersFromSourceParam = "Layers from Source";
constexpr const char* kTimeOffsetParamSuffix = " Time Offset";
// The Inputs choice of the filters with layer inputs (issue #289), G'MIC-Qt's "Input layers":
// option kInputsActive passes Source alone (the layer inputs and the layer times are ignored);
// option kInputsLayers, All (or Active and below, for the filters that declare it), passes Source
// and the layer inputs. At Active, the group of the layer times is hidden, and on Natron the layer
// inputs too
constexpr const char* kInputsParam = "Inputs";
constexpr int kInputsActive = 0;
constexpr int kInputsLayers = 1;
constexpr const char* kLayerTimesGroup = "Layer Times";

enum class ParamType
{
	Int,
	Bool,
	Select,
	Layer,
	Float,
	Color,
	Point,
	TopicStart,
	TopicEnd,
	Text,
	Separator,
	// a G'MIC button() (issue #174): an OFX push button, which has no value; G'MIC gets 0 for it,
	// except in the run of the preview command that a press makes (see pluginRunStatus). A status
	// may give it 1 (G'MIC-Qt's next run would get it): that is ignored, since G'MIC-Qt clears
	// the buttons before Apply (see setStatusValues)
	Button,
};

enum class DisplayStatus
{
	Normal,
	Disabled,
	Hidden,
};

// an image given to or made by G'MIC: float planar RGBA (RRR... GGG... BBB... AAA...), rows
// top-down, of width x height pixels at (origin_x, origin_y) in pixel coordinates (y up)
struct World
{
	int width = 0;
	int height = 0;
	float* data = nullptr; // not owned, width * height * 4 floats
	int origin_x = 0;
	int origin_y = 0;
	std::string name; // an input's: the name of the clip it comes from (see pluginProcess)
	// an input that the host says has no alpha (see clipIsOpaque in gmic_ofx.cpp): G'MIC gets
	// only its RGB channels, as G'MIC-Qt gets a layer without alpha
	bool opaque = false;
};

struct PluginInfo
{
	std::string name;
	std::string identifier;
	std::string category;
	std::string description;
	int major_version = 1;
	int minor_version = 0;
};

// the handle of a point parameter (ParamType::Point) on the host's viewer (issue #176), from the
// _R,_G,_B,_[-]A,_radius arguments of point(X,Y,_removable,_R,_G,_B,_[-]A,_radius[%]), as G'MIC-Qt
// reads its keypoint (PointParameter::initFromText), read by the parser (pointHandleArgs,
// pointColormap in gmic_parser.cpp); drawn by GMICPointsInteract (gmic_ofx.cpp), with the style
// that pointHandleStyle (gmic_point_style.h) gives it
struct PointHandle
{
	int color[3] = { 255, 255, 255 }; // RGB, 0..255
	int alpha = 255; // the opacity, 0..255: |_A|
	bool keepOpacityWhileDragged = false; // _A negative (also "-0"): the dragged handle keeps its opacity
	// G'MIC-Qt's radius (KeypointList::Keypoint::radius), in -1000..10000: in screen pixels, or, if
	// negative, in percent of the image's diagonal ("5%" and -5 are both 5 percent)
	float radius = 9.f;
};

struct Parameter
{
	Parameter() = default;
	Parameter(std::string _paramName, std::string _displayName, ParamType _paramType, float _minValue = 0.f, float _maxValue = 1.f,
		float _defaultValue0 = 0.f, float _defaultValue1 = 0.f, float _defaultValue2 = 0.f, float _defaultValue3 = 0.f,
		std::string _text = std::string())
		: paramType(_paramType)
		, paramName(std::move(_paramName))
		, displayName(std::move(_displayName))
		, text(std::move(_text))
		, defaultValue{ _defaultValue0, _defaultValue1, _defaultValue2, _defaultValue3 }
		, minValue(_minValue)
		, maxValue(_maxValue)
	{
		if (displayName.empty()) displayName = paramName;
	}
	ParamType paramType = ParamType::Float;
	std::string paramName;
	std::string displayName;
	std::string text;
	// ParamType::Select: the options that the host shows, one per option of text (which names
	// them in Natron's projects); empty: text's own (see EffectParameter::optionLabels)
	std::vector<std::string> optionLabels;
	std::string hint; // tooltip (OFX), empty for none
	float defaultValue[4] = {};
	float minValue = 0.f;
	float maxValue = 1.f;
	DisplayStatus displayStatus = DisplayStatus::Normal;
	int flags = 0;
	bool animates = true; // ParamType::Float only (the others' animation is set by their type and flags)
	float displayMaxValue = 0.f; // ParamType::Float only: the slider's maximum if above minValue, else maxValue
	// used by the filter's preview command only (G'MIC's split preview, see pluginSetup): the OFX
	// glue enables it only when Preview/Draft Mode is on
	bool draftModeOnly = false;
	PointHandle pointHandle; // ParamType::Point only
	// a parameter of the filter whose visibility follows its status (issue #173, see
	// GmicStatusRun::visibility): displayStatus is then G'MIC-Qt's initial state, which the OFX
	// glue declares and changes on Natron only (other hosts show the parameter)
	bool followsStatus = false;
	// a parameter of the filter that the Randomize button (kRandomizeParam) gives a random value,
	// as G'MIC-Qt's randomize button ("~type", see pluginRandomize)
	bool random = false;
};

// the values of one render: the parameters at the render time (one per GlobalData::param), and
// the images
struct SequenceData
{
	explicit SequenceData(int nofParams) : floatValue((size_t)nofParams), textValue((size_t)nofParams) {}
	std::vector<std::array<float, 4>> floatValue;
	std::vector<std::string> textValue;
	// the time of the parameters and inputs: the render time, or a sequence generator's Input Frame
	// (see pluginIsSequence)
	double time = 0;
	// Output Layer "Frame": the time whose result is output (the render time), and the time of
	// result [0]: the first frame of the main input's frame range (0 if unknown), or the first frame
	// of a sequence generator's sequence (see pluginIsSequence)
	double frameTime = 0;
	double frameRangeStart = 0;
	World inWorld[kMaxLayers];
	World outWorld;
	bool inputConnected[kMaxLayers] = {};
	// set by pluginProcess: whether the image copied to outWorld had an alpha channel
	bool resultHasAlpha = true;
	// set by the OFX glue: what the host couldn't give this render (issue #292: no temporal clip
	// access), shown on the node with the render's own warnings (see pluginProcess); empty if none
	std::string hostWarning;
	// set by the OFX glue: the output is opaque (see getClipPreferences in gmic_ofx.cpp), so that
	// a result with an alpha channel loses it, with a warning (see pluginProcess)
	bool outputOpaque = false;
	// set during the plug-in's own runs (see ScratchFolders in gmic_plugin.cpp, issues #291 and
	// #314): the temporary folder that every folder() parameter gets instead of its value, and
	// where every fileout() writes; empty in renders
	std::string scratchFolder;
	// set by the OFX glue for the run for the status that follows a press of Randomize: the run
	// gets G'MIC-Qt's _randomized=1, every other run 0 (see fullCommand in gmic_plugin.cpp)
	bool randomized = false;
};

// a plug-in: its G'MIC filter's parameters and the ones the plug-in adds (see pluginSetup)
struct GlobalData
{
	std::vector<Parameter> param; // (nofParams, set by pluginSetup)
	int nofParams = 1;
	int nofInputs = 0; // the ParamType::Layer parameters, i.e. the input clips
	PluginInfo pluginInfo;
	int pluginIndex = 0;
	// the filter's own parameters are param[1] to param[nofFilterParams] (one per EffectData
	// parameter, in order; param[0] is Source)
	int nofFilterParams = 0;
	// run the filter's preview command after each user edit of its parameters, for its status
	// (EffectData::statusOnEdit, issue #173)
	bool statusOnEdit = false;
	// the index of the Inputs parameter (kInputsParam, issue #289) in param, -1 for a plug-in
	// without layer inputs
	int inputsParam = -1;
	// G'MIC-Qt's faves of the filter when the plug-in was loaded (issue #185, see pluginSetup), in
	// the order of the faves file: the options of the Fave parameter (kFaveParam)
	std::vector<Fave> faves;

	GlobalData() : param(1, Parameter("input", "Input", ParamType::Layer)) {}
};

} // namespace gmic_ofx

#endif
