/* -*- Mode:C++; c-file-style:"gnu"; indent-tabs-mode:t; tab-width:2; c-basic-offset: 2 -*- */
/*
 #
 #  File        : gmic_ofx.cpp
 #
 #  Description : The OpenFX side of the G'MIC plug-in, on the OpenFX C++ Support library:
 #                one plug-in per G'MIC filter (gmic_plugin.cpp), their descriptors, instances
 #                and actions
 #
 #  Copyright   : Tobias Fleischer / reduxFX Productions (http://www.reduxfx.com), and the
 #                openfx-gmic contributors (this file replaces Helpers/RFX_OFX_Utils.h)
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
 #  The fact that you are presently reading this means that you have had
 #  knowledge of the CeCILL and CeCILL-C licenses and that you accept its terms.
 #
*/

#include <algorithm>
#include <array>
#include <atomic>
#include <cfloat>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <locale>
#include <map>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include "ofxsImageEffect.h"
#ifndef OFX_GMIC_COMMERCIAL
#include "ofxsParamHelpers.h" // point defaults on hosts that ignore normalised defaults (SupportExt, GPL)
#include "ofxsPositionInteract.h" // OFX::PointsInteract (SupportExt, GPL)
#endif

#include "gmic_plugin.h"
#include "gmic_log.h"
#include "gmic_parameter.h"
#include "gmic_point_style.h"
#include "gmic_string.h"

#include <gmic_renamed_ids.h> // gmic_renamed_ids (generated from gmic_renamed_ids.txt by CMake)

using gmic_ofx::DisplayStatus;
using gmic_ofx::Fave;
using gmic_ofx::GlobalData;
using gmic_ofx::kInputsActive;
using gmic_ofx::kInputsParam;
using gmic_ofx::kLayerTimesGroup;
using gmic_ofx::kLayersFromSourceParam;
using gmic_ofx::kMaxLayers;
using gmic_ofx::kParamFlagsColorRGBA;
using gmic_ofx::kParamFlagsPointEnabled;
using gmic_ofx::kParamFlagsTextFile;
using gmic_ofx::kParamFlagsTextFileIn;
using gmic_ofx::kParamFlagsTextFileOut;
using gmic_ofx::kParamFlagsTextFolder;
using gmic_ofx::kParamFlagsTextLabel;
using gmic_ofx::kParamFlagsTextMultiLine;
using gmic_ofx::kParamFlagsTextSingleLine;
using gmic_ofx::kParamFlagsTextValue;
using gmic_ofx::kTimeOffsetParamSuffix;
using gmic_ofx::Parameter;
using gmic_ofx::ParamType;
using gmic_ofx::PluginInfo;
using gmic_ofx::PointHandle;
using gmic_ofx::SequenceData;
using gmic_ofx::World;

namespace {

constexpr float kMaxChan8 = 255.f;
constexpr float kInvMaxChan8 = 1.f / 255.f;

// hidden string parameter: the point parameters that the plug-in moved within Source, and where to
// (see pointsMoveToSource), so that this survives saving and loading the project
constexpr const char* kPointsFromSourceParam = "PointsFromSource";

// G'MIC 4 has more than 1000 filters: entry points for up to that many plug-ins, the hidden ones of
// the renamed filters included (see pluginMainEntry)
constexpr std::size_t kMaxNofPlugins = 2000;

// The value of f(), or nothing if the host call it makes fails, as the raw C API's callers
// handled a failed status (e.g. the host's default region of definition).
template <class F>
auto hostQuery(F f) -> std::optional<decltype(f())>
{
	try {
		return f();
	} catch (const OFX::Exception::Suite&) {
	} catch (const OFX::Exception::PropertyUnknownToHost&) {
	} catch (const OFX::Exception::PropertyValueIllegalToHost&) {
	}
	return std::nullopt;
}

// f(), best-effort: a failed host call is ignored, as the raw C API's callers ignored the status.
// True if it succeeded.
template <class F>
bool hostTry(F f)
{
	return hostQuery([&f] { f(); return true; }).has_value();
}

// Does the host support random temporal access to images (kOfxImageEffectPropTemporalClipAccess,
// in every OFX version)? Without it, "it is an error for a plugin to attempt random temporal image
// access" (the OFX programming reference, Image Effect Clips): the plug-in then fetches no input
// at another frame (issue #292): a sequence generator's render fails, with an error, and the layer
// time offsets are ignored, with a warning (see GMICEffect::render, runTime, layerTimesAt and the
// messages below). OFX_GMIC_TEMPORAL_ACCESS=0, read once, makes the plug-in act as on a host
// without it: a test aid (the CI tests use it on openfx's hostDemo, which has it), with a note,
// once, if the host has it. Another value is ignored, with a note.
bool hostHasTemporalClipAccess()
{
	static const HostPropertyTestAid testAid("OFX_GMIC_TEMPORAL_ACCESS", "temporal clip access");
	const OFX::ImageEffectHostDescription* const host = OFX::getImageEffectHostDescription();
	return testAid(host && host->temporalClipAccess);
}

// On a host without temporal clip access (see hostHasTemporalClipAccess): the error of a sequence
// generator's render, which needs Source at its Input Frame, and the warning of a render whose
// layer time offsets were ignored
constexpr const char* kNoTemporalAccessSequenceError =
	"This host can't give the inputs at other frames (no OpenFX temporal clip access): a sequence generator, "
	"which runs on Source at Input Frame, can't render on this host.";
constexpr const char* kNoTemporalAccessLayersWarning =
	"This host can't give the inputs at other frames (no OpenFX temporal clip access): the layer time "
	"offsets are ignored, every layer is at the frame rendered.";

bool hostIsNatron()
{
#ifdef OFX_EXTENSIONS_NATRON
	return OFX::getImageEffectHostDescription()->isNatron;
#else
	return false;
#endif
}

// Does the plug-in show, hide, enable and disable the parameters as the filter's status says
// (issue #173)? On Natron only, which keeps these changes and saves them in projects: other
// hosts may not follow them (OFX doesn't require a host to update its interface), and a parameter
// that the status hid would then stay hidden. The environment variable
// OFX_GMIC_TEST_STATUS_VISIBILITY=1 makes other hosts do it too, for the tests (hostDemo).
static bool statusVisibilityOnHost()
{
	static const bool test = [] {
		const char* const v = std::getenv("OFX_GMIC_TEST_STATUS_VISIBILITY");
		return v && std::strcmp(v, "1") == 0;
	}();
	return test || hostIsNatron();
}

// The display status that a parameter is declared with: G'MIC-Qt's initial state, except for the
// parameters whose visibility follows the status (Parameter::followsStatus) on the hosts where the
// plug-in doesn't follow it (statusVisibilityOnHost), which are shown and enabled
static DisplayStatus describedDisplayStatus(const Parameter& param)
{
	return (param.followsStatus && !statusVisibilityOnHost()) ? DisplayStatus::Normal : param.displayStatus;
}

// Check the effect descriptor for potentially bad XML in the OFX Plugin cache.
//
// The HostSupport library's function that wrote string properties to the OFX plug-in cache used
// to escape only the double quote ("): a host built with it may be unable to read its plug-in
// cache when a string property of an effect descriptor has other special characters ("xml error
// 4", XML_ERROR_INVALID_TOKEN). The label and grouping are read from the cache to build the menus
// before the plug-in is loaded; the description, written by kOfxActionDescribe, may hold
// characters that don't corrupt the XML.
//
// Version with the bug:
// https://github.com/ofxa/openfx/blob/34ff595a2918e9e4065603d7fc4d500ae9efc421/HostSupport/include/ofxhXml.h
// Version without the bug:
// https://github.com/ofxa/openfx/blob/64ba52fff61894759fbf3942b92659b02b2b17cd/HostSupport/include/ofxhXml.h
//
// With the old version, '<' and '&' always make bad XML, and the control characters U+0001..U+001F
// and U+007F..U+009F make labels and groupings unreadable; '>' and '\'' are tolerated by the expat
// parser, although the XML is not valid. The Support library only checks these strings in debug
// builds: this removes all of them, and also tab, LF, CR and '"' (the XML special characters,
// https://www.w3.org/TR/xml/#syntax, and the controls).
std::string validateXMLString(const std::string& s)
{
	std::string r;
	for (size_t i = 0; i < s.size(); i++) {
		switch (s[i]) {
		case '\t':
		case '\n':
		case '\r':
		case '"':
		case '\'':
		case '>':
		case '<':
		case '&':
			break;
		default: {
			// UTF-8 (OFX strings are): the C1 controls U+0080..U+009F are the two bytes C2 80..C2 9F;
			// the bytes 0x80..0x9F of other characters (e.g. "’", E2 80 99) must stay
			const unsigned char c = (unsigned char)(s[i]);
			const unsigned char next = (i + 1 < s.size()) ? (unsigned char)(s[i + 1]) : 0;
			if (c == 0xC2 && 0x80 <= next && next <= 0x9F) {
				++i;
			} else if (!((0x01 <= c && c <= 0x1f) || c == 0x7F)) {
				r += c;
			}
		} break;
		}
	}
	return r;
}

// does the plug-in have layer times? (see the LayerTimes)
bool hasLayerTimes(const GlobalData& gd)
{
	return std::any_of(gd.param.begin(), gd.param.end(), [](const Parameter& p) {
		return p.paramType == ParamType::Int && p.paramName == kLayersFromSourceParam;
	});
}

// does the plug-in have point parameters? (see pointsMoveToSource)
bool hasPoints(const GlobalData& gd)
{
	return std::any_of(gd.param.begin(), gd.param.end(), [](const Parameter& p) { return p.paramType == ParamType::Point; });
}

bool isEmpty(const OfxRectD& r)
{
	return !(r.x2 > r.x1 && r.y2 > r.y1);
}

// the frame range of a clip, if the host gives it
std::optional<OfxRangeD> frameRangeOf(const OFX::Clip& clip)
{
	return hostQuery([&clip] { return clip.getFrameRange(); });
}

// Does the host say that the clip has no alpha? Its premultiplication is kOfxImageOpaque ("the
// alpha component in all pixels is set to the white point", the OFX programming reference), or
// its unmapped components are RGB (an RGB clip, which the host maps to RGBA for the plug-in).
// G'MIC then gets its RGB channels only, as G'MIC-Qt gets a layer without alpha (host_gimp.cpp:
// 3 channels for RGB, plus 1 if the layer has an alpha channel). Both properties are in OFX 1.0.
// The render and the prediction of its size ask the same (World::opaque).
bool clipIsOpaque(const OFX::Clip& clip)
{
	return hostQuery([&clip] { return clip.getPreMultiplication(); }) == OFX::eImageOpaque ||
		hostQuery([&clip] { return clip.getUnmappedPixelComponentsProperty(); }) == std::string(kOfxImageComponentRGB);
}

// the default of a point parameter in normalised coordinates, as declared to the host (G'MIC gives
// it in percent of the image, its y going down; OFX normalised y goes up)
OfxPointD pointNormalisedDefault(const Parameter& param)
{
	return { param.defaultValue[0] / 100., 1. - param.defaultValue[1] / 100. };
}

// whether a color() parameter has an alpha channel (see kParamFlagsColorRGBA): declared as an RGBA
// parameter; the others are RGB, as in G'MIC-Qt
bool colorHasAlpha(const Parameter& param)
{
	return param.flags == kParamFlagsColorRGBA;
}

// The increment and number of digits of a float() slider, as G'MIC-Qt derives them from its range
// (FloatParameter::addTo(), CustomDoubleSpinBox): a hundredth of the range, and 5 decimals minus the
// number of integer digits of the bound that has the most, with at least 2 decimals.
struct FloatSliderSteps
{
	double increment;
	int digits;
};

// the number of digits of |value| rounded to an integer, as G'MIC-Qt's
// CustomDoubleSpinBox::integerPartDigitCount() (QString::number(value, 'f', 0) without its '-')
int integerPartDigitCount(float value)
{
	std::array<char, 64> text {}; // FLT_MAX has 39 digits
	const int n = std::snprintf(text.data(), text.size(), "%.0f", std::fabs(static_cast<double>(value)));
	// the guard can't trigger (at most 39 digits, or "inf"/"nan"); it only bounds a truncated count
	return (n > 0) ? std::min(n, static_cast<int>(text.size()) - 1) : 1;
}

// value with 6 significant digits: a float difference divided by 100 carries the float's noise
// (0.1f / 100 is 0.0010000000149...), which Natron's spin box would show at full precision
double roundToSignificantDigits(double value)
{
	std::ostringstream text;
	text.imbue(std::locale::classic());
	text.precision(6);
	text << value;
	return gmic_ofx::stringToDouble(text.str());
}

FloatSliderSteps floatSliderSteps(float minValue, float maxValue)
{
	constexpr int kMaxDigits = 5; // CustomDoubleSpinBox::MAX_DIGITS
	const double increment = roundToSignificantDigits(static_cast<double>(maxValue - minValue) / 100.);
	// an empty, reversed or non-finite (overflowing) range: 0.01, as before
	return { (std::isfinite(increment) && increment > 0.) ? increment : 0.01,
		std::max(2, kMaxDigits - std::max(integerPartDigitCount(minValue), integerPartDigitCount(maxValue))) };
}

// ---------------------------------------------------------------------------------------------
// Pixel conversions. The G'MIC buffers are float planar RGBA (RRR... GGG... BBB... AAA...), rows
// top-down; the OFX images are interleaved RGBA, rows bottom-up (rowBytes may be negative).

// a planar value (in [0, 1] for 8-bit pixels) as a Pixel: 8-bit values are rounded, clamped, and
// NaN gives 0 (a float-to-integer conversion of NaN or of a value out of range is undefined)
template <class Pixel>
Pixel toPixel(float v);

template <>
float toPixel<float>(float v)
{
	return v;
}

template <>
unsigned char toPixel<unsigned char>(float v)
{
	return !(v > 0.f) ? 0 : v >= 1.f ? 255 : static_cast<unsigned char>(v * kMaxChan8 + 0.5f);
}

// the interleaved RGBA image src, of Pixels, to the planar buffer dst (its bounds' size), multiplied
// by factor. Row y of the planar buffer (top-down) is row bounds.y2 - 1 - y of the image.
template <class Pixel>
void convertToPlanar(const OFX::Image& src, float* dst, float factor)
{
	const OfxRectI& b = src.getBounds();
	const int width = b.x2 - b.x1, height = b.y2 - b.y1;
	const size_t plane = static_cast<size_t>(width) * static_cast<size_t>(height);
	for (int y = 0; y < height; y++) {
		const Pixel* in = static_cast<const Pixel*>(src.getPixelAddress(b.x1, b.y2 - 1 - y));
		float* out = dst + static_cast<size_t>(width) * y;
		for (int x = 0; x < width; x++) {
			for (size_t c = 0; c < 4; ++c) {
				out[plane * c + x] = static_cast<float>(*in++) * factor;
			}
		}
	}
}

// The interleaved RGBA image src, of SrcPixels, copied into dst, of DstPixels, where their bounds
// overlap (8-bit values are in [0, 1] as floats); transparent black elsewhere.
template <class SrcPixel, class DstPixel>
void copyImage(const OFX::Image& src, OFX::Image& dst)
{
	const float factor = std::is_same<SrcPixel, unsigned char>::value ? kInvMaxChan8 : 1.f;
	const OfxRectI& s = src.getBounds();
	const OfxRectI& d = dst.getBounds();
	const int x1 = std::max(s.x1, d.x1), x2 = std::min(s.x2, d.x2);
	for (int y = d.y1; y < d.y2; ++y) {
		DstPixel* out = static_cast<DstPixel*>(dst.getPixelAddress(d.x1, y));
		for (int x = d.x1; x < d.x2; ++x) {
			const SrcPixel* in = (y >= s.y1 && y < s.y2 && x >= x1 && x < x2)
				? static_cast<const SrcPixel*>(src.getPixelAddress(x, y)) : nullptr;
			for (size_t c = 0; c < 4; ++c) {
				*out++ = in ? toPixel<DstPixel>(static_cast<float>(in[c]) * factor) : DstPixel();
			}
		}
	}
}

// copyImage for the bit depths of src and dst (8-bit or float)
void copyImage(const OFX::Image& src, OFX::Image& dst)
{
	const bool src8 = src.getPixelDepth() == OFX::eBitDepthUByte, dst8 = dst.getPixelDepth() == OFX::eBitDepthUByte;
	if (src8 && dst8) copyImage<unsigned char, unsigned char>(src, dst);
	else if (src8) copyImage<unsigned char, float>(src, dst);
	else if (dst8) copyImage<float, unsigned char>(src, dst);
	else copyImage<float, float>(src, dst);
}

// dst, an 8-bit or float RGBA image (checkImageFormat), all transparent black
void clearImage(OFX::Image& dst)
{
	const OfxRectI& b = dst.getBounds();
	const size_t bytes = (size_t)std::max(0, b.x2 - b.x1) * 4 * (dst.getPixelDepth() == OFX::eBitDepthUByte ? 1 : sizeof(float));
	for (int y = b.y1; y < b.y2; ++y) {
		memset(dst.getPixelAddress(b.x1, y), 0, bytes);
	}
}

// a value of G'MIC's result as a Pixel: as toPixel, but a float value that is not finite is
// written as 8-bit writes it, NaN and -inf as 0 and +inf as 1 (255), since the host would spread
// it (a blur or a resize downstream makes the pixels around it NaN)
template <class Pixel>
Pixel resultToPixel(float v)
{
	return toPixel<Pixel>(v);
}

template <>
float resultToPixel<float>(float v)
{
	return std::isfinite(v) ? v : v > 0.f ? 1.f : 0.f; // (NaN > 0 is false)
}

// the planar buffer src (the bounds' size of dst), multiplied by factor, to the interleaved RGBA
// image dst, of Pixels
template <class Pixel>
void convertFromPlanar(const float* src, OFX::Image& dst, float factor)
{
	const OfxRectI& b = dst.getBounds();
	const int width = b.x2 - b.x1, height = b.y2 - b.y1;
	const size_t plane = static_cast<size_t>(width) * static_cast<size_t>(height);
	for (int y = 0; y < height; y++) {
		const float* in = src + static_cast<size_t>(width) * y;
		Pixel* out = static_cast<Pixel*>(dst.getPixelAddress(b.x1, b.y2 - 1 - y));
		for (int x = 0; x < width; x++) {
			for (size_t c = 0; c < 4; ++c) {
				*out++ = resultToPixel<Pixel>(in[plane * c + x] * factor);
			}
		}
	}
}

// the factor alpha / maxValue, clamped to [0,1] (NaN gives 0), so that a G'MIC alpha below 0 or
// above maxValue can't produce colours outside [0, alpha]
float alphaFactor(float a, float maxValue)
{
	const float f = a / maxValue;
	return !(f > 0.f) ? 0.f : f > 1.f ? 1.f : f; // also NaN
}

// alpha at or below this fraction of maxValue is treated as transparent when unpremultiplying
constexpr float kUnpremultiplyMinAlpha = 1e-5f;

// Unpremultiply, in place. Pixels with an alpha at or below kUnpremultiplyMinAlpha * maxValue (or NaN)
// keep their colour: dividing by a tiny alpha would give huge values that a filter (e.g. a blur) would
// spread over their neighbours. Premultiplying back multiplies them by that alpha, so a premultiplied
// pixel with alpha 0 and colour > 0 (additive, e.g. a glow) loses its colour in the round trip.
void unpremultiplyPlanar(float* data, int width, int height, float maxValue)
{
	if (!data || width <= 0 || height <= 0) return;
	const size_t n = (size_t)width * (size_t)height;
	float* r = data;
	float* g = data + n;
	float* b = data + 2 * n;
	const float* a = data + 3 * n;
	const float minAlpha = kUnpremultiplyMinAlpha * maxValue;
	for (size_t k = 0; k < n; ++k) {
		if (!(a[k] > minAlpha)) continue;
		const float f = maxValue / a[k];
		r[k] *= f;
		g[k] *= f;
		b[k] *= f;
	}
}

// Premultiply, in place, by alphaFactor.
void premultiplyPlanar(float* data, int width, int height, float maxValue)
{
	if (!data || width <= 0 || height <= 0) return;
	const size_t n = (size_t)width * (size_t)height;
	float* r = data;
	float* g = data + n;
	float* b = data + 2 * n;
	const float* a = data + 3 * n;
	for (size_t k = 0; k < n; ++k) {
		const float f = alphaFactor(a[k], maxValue);
		r[k] *= f;
		g[k] *= f;
		b[k] *= f;
	}
}

// A result without alpha (1 or 3 channels) from a premultiplied main input: with straight colours it
// would be opaque everywhere, with hard bright edges where the input was transparent. Before the
// premultiplication handling, G'MIC got the premultiplied colours, i.e. the input composited over
// black, and the result looked composited over black too. To keep that look, the colours are
// multiplied by the main input's alpha and the output alpha stays opaque. Only gray or RGB results
// that have the processed input's size come here without alpha: the others get an opaque alpha at
// the end of the G'MIC command, since the input alpha wouldn't line up with them (see
// kOpaqueResizedCommand in gmic_plugin.cpp). out is the
// output buffer, in the main input's buffer, both in pixel coordinates with rows top-down.
void multiplyByInputAlphaPlanar(const World& out, const World& in, float maxValue)
{
	if (!out.data || !in.data) return;
	const int x1 = std::max(out.origin_x, in.origin_x), x2 = std::min(out.origin_x + out.width, in.origin_x + in.width);
	const int y1 = std::max(out.origin_y, in.origin_y), y2 = std::min(out.origin_y + out.height, in.origin_y + in.height);
	const size_t dplane = (size_t)out.width * (size_t)out.height, splane = (size_t)in.width * (size_t)in.height;
	float* const dst = out.data;
	const float* const srcA = in.data + 3 * splane;
	for (int y = y1; y < y2; ++y) {
		const size_t drow = (size_t)(out.height - 1 - (y - out.origin_y)) * out.width;
		const size_t srow = (size_t)(in.height - 1 - (y - in.origin_y)) * in.width;
		for (int x = x1; x < x2; ++x) {
			const float f = alphaFactor(srcA[srow + (x - in.origin_x)], maxValue);
			const size_t k = drow + (x - out.origin_x);
			dst[k] *= f;
			dst[dplane + k] *= f;
			dst[2 * dplane + k] *= f;
		}
	}
}

// ---------------------------------------------------------------------------------------------
// Points (issues #73 and #79)

// relative tolerance when comparing point values (canonical coordinates, absolute near 0)
constexpr double kPointValueTolerance = 1e-6;
// the display range of a point's coordinates, in canonical coordinates (as SupportExt's points)
constexpr double kPointDisplayRange = 10000.;

bool pointValueIs(double a, double b)
{
	return std::fabs(a - b) <= kPointValueTolerance * std::max(1., std::fabs(b));
}

bool pointValueIs(const OfxPointD& a, double x, double y)
{
	return pointValueIs(x, a.x) && pointValueIs(y, a.y);
}

std::string pointValueToString(double v)
{
	std::ostringstream ss;
	ss.imbue(std::locale::classic());
	ss.precision(17);
	ss << v;
	return ss.str();
}

// a number written by pointValueToString; nothing for other text (e.g. in a hand-edited project)
// or an overflow (see parseDecimal)
std::optional<double> pointValueParse(const std::string& s)
{
	return gmic_ofx::parseDecimal(s, gmic_ofx::DecimalSyntax::SignedDecimal);
}

// Layer times (issue #63): the plug-in may define, for its layer inputs (all but the first one,
// Source), the integer parameters kLayersFromSourceParam and "<clip name>"
// kTimeOffsetParamSuffix (gmic_parameter.h). Layer input i is fetched at the render time plus its
// offset; the first "Layers from Source" layer inputs are then taken from Source instead of their
// own clip, so that a single clip gives a window of frames. Without these parameters, every input
// is fetched at the render time.
struct LayerTimes
{
	int nofInputs = 0;
	std::array<bool, kMaxLayers> fromSource{}; // per input: taken from Source (input 0)
	std::array<int, kMaxLayers> offset{}; // per input, 0 for Source
	// per input: its offset, not 0, is ignored (0 in offset) on a host without temporal clip
	// access (issue #292, see hostHasTemporalClipAccess)
	std::array<bool, kMaxLayers> offsetIgnored{};
	// the input whose clip input i is fetched from (the time: see inputTime)
	int clipIndex(int i) const { return fromSource[i] ? 0 : i; }
};

// a parameter of the plug-in, of the type of its GlobalData entry (none for the layers, groups and
// separators)
using ParamPtr = std::variant<std::monostate, OFX::DoubleParam*, OFX::IntParam*, OFX::BooleanParam*, OFX::ChoiceParam*,
	OFX::RGBParam*, OFX::RGBAParam*, OFX::Double2DParam*, OFX::StringParam*, OFX::PushButtonParam*>;

// The base class of a parameter of the plug-in (null for none)
static OFX::Param* paramBase(const ParamPtr& param)
{
	return std::visit([](auto p) -> OFX::Param* {
		if constexpr (std::is_same_v<decltype(p), std::monostate>) {
			return nullptr;
		} else {
			return p;
		}
	}, param);
}

// The input images of a G'MIC run (see GMICEffect::fetchInputs): the host's, and their float
// planar copies, which G'MIC gets (SequenceData::inWorld points to them)
struct GmicInputs
{
	std::vector<std::unique_ptr<OFX::Image>> images;
	std::vector<std::vector<float>> buffers;
	// the rectangle and pixel aspect ratio of the first input (Source), the image G'MIC processes:
	// point parameters are relative to it (fetchParamValues). The caller's values are kept if
	// Source's rectangle is empty.
	OfxRectI firstRect = { 0, 0, 0, 0 };
	double firstPAR = 1.;
	bool firstPremultiplied = false; // Source is premultiplied (unpremultiplied for G'MIC)
};

// why fetchInputs gave no inputs to G'MIC
enum class InputsStatus
{
	kOk,
	kNoSource, // no Source image (not connected, or the host gave none)
	kNoLayer, // no image for a layer at another frame (layer times)
};

// what fetchInputs did (C++ Core Guidelines F.21)
struct InputsResult
{
	InputsStatus status = InputsStatus::kOk;
	std::string message; // why there are no inputs (not kOk)
};

// ---------------------------------------------------------------------------------------------
// The effect instance

class GMICPointsInteract; // its point handles (below)

class GMICEffect final : public OFX::ImageEffect
{
public:
	GMICEffect(OfxImageEffectHandle handle, const GlobalData& globalData);

private:
	// the point handles: they use the point functions below (globalData, pointIsOn,
	// pointIsOnParams, pointChangedByUser)
	friend class GMICPointsInteract;

	void render(const OFX::RenderArguments& args) override;
	bool isIdentity(const OFX::IsIdentityArguments& args, OFX::Clip*& identityClip, double& identityTime
#ifdef OFX_EXTENSIONS_NUKE
		, int& view, std::string& plane
#endif
		) override;
	bool getRegionOfDefinition(const OFX::RegionOfDefinitionArguments& args, OfxRectD& rod) override;
	void getRegionsOfInterest(const OFX::RegionsOfInterestArguments& args, OFX::RegionOfInterestSetter& rois) override;
	void getFramesNeeded(const OFX::FramesNeededArguments& args, OFX::FramesNeededSetter& frames) override;
	bool getTimeDomain(OfxRangeD& range) override;
	void getClipPreferences(OFX::ClipPreferencesSetter& clipPreferences) override;
	void changedParam(const OFX::InstanceChangedArgs& args, const std::string& paramName) override;
	void changedClip(const OFX::InstanceChangedArgs& args, const std::string& clipName) override;
	void endChanged(OFX::InstanceChangeReason reason) override;
	void purgeCaches() override { pluginPurgeCaches(_gmic); }
	// throws kOfxStatFailed for a render scale that the action must refuse
	void refuseRenderScale(const OfxPointD& renderScale) const;

	// the render fails (a missing image): unless the host aborted it, then the output is discarded
	void failUnlessAborted() const;
	InputsResult fetchInputs(double time, SequenceData& sd, GmicInputs& in) const;
	void fetchParamValues(SequenceData& sd, const OfxRectI& rect, double par, double t, const OfxPointD& renderScale) const;
	LayerTimes layerTimesOfAll(double t) const;
	LayerTimes layerTimesAt(double t) const;
	bool layersUsed() const;
	void inputsUpdateVisibility();
	double inputTime(const LayerTimes& lt, int i, double t) const;
	double runTime(double t) const;
	void setFrameTimes(SequenceData& sd, double t) const;
	std::optional<unsigned int> sequenceLength(LengthRun lengthRun) const;
	bool outsideSequence(double t) const;
	bool cantRenderOnHost() const;
	bool runsNoFilter(double t) const { return cantRenderOnHost() || outsideSequence(t); }
	struct PredictionValues;
	PredictionValues predictionValues(const OfxRectD& sourceRod, double time, const OfxPointD& renderScale) const;
	// the layer input clips' parameter names, in order (the first one is Source)
	const std::string& inputName(int i) const { return _gd.param[_inputParam[i]].paramName; }

	const GlobalData& globalData() const { return _gd; }
	// parameter i if it is a point, else NULL
	OFX::Double2DParam* pointParamAt(int i) const;
	bool pointIsOn(int i, double time) const;
	std::vector<OFX::Param*> pointIsOnParams() const;
	std::optional<OfxRectD> sourceRoD(double time) const;
	// the image that the points are relative to (see pointsImage)
	struct PointsImage
	{
		OfxRectD rect; // canonical
		double par; // its pixel aspect ratio
	};
	std::optional<PointsImage> pointsImage(double time) const;
	void pointChangedByUser(int i, double time, bool moveToSource = true);
	bool pointIsDefault(const Parameter& param, double x, double y) const;
	std::optional<OfxRectD> resultRoD(const OfxRectD& sourceRod, double time, const OfxPointD& renderScale) const;
	void pointsFromSourceRead();
	void pointsFromSourceWrite();
	void pointDenormaliseDefault(OFX::Double2DParam& point);
	void pointsMoveToSource(double time, int onlyParam);
	bool isPointCheckbox(int i) const;
	bool mayBeEnabled(int i, bool draft) const;
	std::optional<bool> draftModeValue() const;
	void pointUpdateEnabled(int checkbox, bool draft);
	void pointsUpdateEnabled(int onlyParam);
	void draftModeUpdateEnabled();
	void predictionLimitUpdateEnabled();
	void runStatus(double time, std::optional<int> button, bool randomized = false);
	// a run for the status at the end of the bracket, at time (see endChanged); randomized: it
	// follows a press of Randomize (see _statusRandomized), which another edit undoes
	void statusPendingAt(double time, bool randomized = false)
	{
		_statusPending = true;
		_statusTime = time;
		_statusRandomized = randomized;
	}
	void statusDisplayFromHost();
	void applyStatusVisibility(const std::vector<std::pair<int, DisplayStatus>>& visibility);
	void favesUpdateOptions();
	void applyFave(double time);
	GmicInputs pointsFrame(double time) const;
	void randomize(double time);
	void setParamValue(int i, const SequenceData& sd, const GmicInputs& in, const OfxPointD& renderScale, double time,
		std::optional<double> exact = std::nullopt);

	const GlobalData& _gd;
	OFX::Clip* _output;
	std::vector<OFX::Clip*> _inputs; // the layer inputs, Source first
	std::vector<int> _inputParam; // the index in _gd.param of each layer input
	std::vector<ParamPtr> _params; // per _gd.param
	OFX::ChoiceParam* _outputLayer;
	OFX::BooleanParam* _animateSeed;
	OFX::BooleanParam* _draftMode;
	OFX::ChoiceParam* _resizeMode;
	OFX::DoubleParam* _predictionLimit;
	OFX::ChoiceParam* _fave;
	// the filter's faves: the options of _fave after the first one (see favesUpdateOptions)
	std::vector<Fave> _faves;
	// Inputs (see layersUsed) and the Layer Times group, NULL for plug-ins without layer inputs
	OFX::ChoiceParam* _inputsChoice = nullptr;
	OFX::GroupParam* _layerTimesGroup = nullptr;
	// layer times (see layerTimesAt), NULL for plug-ins without them
	OFX::IntParam* _layersFromSource = nullptr;
	int _lastLayersFromSource = 0; // its value at the previous change (see changedParam)
	std::array<OFX::IntParam*, kMaxLayers> _timeOffset{}; // per input, NULL for Source
	// a sequence generator's Input Frame and Output Offset (see runTime), NULL for the others
	OFX::IntParam* _inputFrame = nullptr;
	OFX::IntParam* _outputOffset = nullptr;
	// point parameters: the value the plug-in gave each within Source, if any (see
	// pointsMoveToSource), also kept in the hidden parameter kPointsFromSourceParam
	OFX::StringParam* _pointsFromSource = nullptr;
	std::vector<std::optional<OfxPointD>> _pointFromSource; // per _gd.param
	bool _statusRunning = false; // a run for the status is going on (see runStatus)
	// a user edit of the filter's parameters, or of its inputs, asks for a run for the status at
	// the end of its instance changed bracket (see endChanged), at the time of the edit
	bool _statusPending = false;
	double _statusTime = 0.;
	// the pending run for the status follows a press of Randomize (see randomize): it gets
	// _randomized=1, as G'MIC-Qt's preview after its randomize button
	bool _statusRandomized = false;
	// the presses made during a run (see runStatus): (push button, time), run after it, in order
	std::vector<std::pair<int, double>> _pressesPending;
	// per _gd.param: the display status that the last status gave, if any (see
	// applyStatusVisibility); else the declared one (describedDisplayStatus)
	std::vector<std::optional<DisplayStatus>> _statusDisplay;
	// (after _output: the node's _persistent is found by its handle, see GmicInstanceData)
	GmicInstanceData _gmic;
};

GMICEffect::GMICEffect(OfxImageEffectHandle handle, const GlobalData& globalData)
	: OFX::ImageEffect(handle)
	, _gd(globalData)
	, _output(fetchClip(kOfxImageEffectOutputClipName))
	, _params((size_t)globalData.nofParams)
	, _outputLayer(fetchChoiceParam(kOutputLayerParam))
	, _animateSeed(fetchBooleanParam(kAnimateSeedParam))
	, _draftMode(fetchBooleanParam(kDraftModeParam))
	, _resizeMode(fetchChoiceParam(kResizeModeParam))
	, _predictionLimit(fetchDoubleParam(kPredictionLimitParam))
	, _fave(fetchChoiceParam(kFaveParam))
	, _faves(globalData.faves)
	, _pointFromSource((size_t)globalData.nofParams)
	, _statusDisplay((size_t)globalData.nofParams)
	, _gmic(_output->getHandle())
{
	for (int i = 0; i < _gd.nofParams; i++) {
		const Parameter& param = _gd.param[i];
		const std::string& name = param.paramName;
		switch (param.paramType) {
		case ParamType::Layer:
			_inputs.push_back(fetchClip(name));
			_inputParam.push_back(i);
			break;
		case ParamType::Float:
			_params[i] = fetchDoubleParam(name);
			break;
		case ParamType::Int:
			_params[i] = fetchIntParam(name);
			break;
		case ParamType::Bool:
			_params[i] = fetchBooleanParam(name);
			break;
		case ParamType::Select:
			_params[i] = fetchChoiceParam(name);
			break;
		case ParamType::Color:
			if (colorHasAlpha(param)) {
				_params[i] = fetchRGBAParam(name);
			} else {
				_params[i] = fetchRGBParam(name);
			}
			break;
		case ParamType::Point:
			_params[i] = fetchDouble2DParam(name);
			break;
		case ParamType::Text:
			_params[i] = fetchStringParam(name);
			break;
		case ParamType::Button:
			_params[i] = fetchPushButtonParam(name);
			break;
		default:
			break;
		}
	}
	if (hasPoints(_gd)) {
		_pointsFromSource = fetchStringParam(kPointsFromSourceParam);
	}
	if (hasLayerTimes(_gd)) { // (the plug-ins with layer inputs)
		_inputsChoice = fetchChoiceParam(kInputsParam);
		_layerTimesGroup = fetchGroupParam(kLayerTimesGroup);
		_layersFromSource = fetchIntParam(kLayersFromSourceParam);
		_layersFromSource->getValue(_lastLayersFromSource);
		for (size_t l = 1; l < _inputs.size() && l < kMaxLayers; l++) {
			_timeOffset[l] = fetchIntParam(inputName((int)l) + kTimeOffsetParamSuffix);
		}
	}
	if (pluginIsSequence(_gd)) {
		_inputFrame = fetchIntParam(kInputFrameParam);
		_outputOffset = fetchIntParam(kOutputOffsetParam);
	}
	statusDisplayFromHost();
	inputsUpdateVisibility();
	pointsUpdateEnabled(-1);
	draftModeUpdateEnabled();
	predictionLimitUpdateEnabled();
	favesUpdateOptions();
	// (last: it may set values, and the host may call changedParam)
	for (int i = 0; i < _gd.nofParams; i++) {
		if (OFX::Double2DParam* point = pointParamAt(i)) pointDenormaliseDefault(*point);
	}
}

// The display status that the last status gave the parameters (see applyStatusVisibility), from
// their flags: Natron saves the secret and enabled flags that differ from the declared ones, and
// restores them before it creates the instance (Engine/Knob.cpp hasModificationsForSerialization,
// Node::loadKnob, KnobChoice::choiceRestoration), so that draftModeUpdateEnabled() doesn't enable
// a parameter that the status disabled. The enabled flag of a parameter of the preview command
// only (Parameter::draftModeOnly) tells nothing while Preview/Draft Mode is off: it keeps its
// declared state then.
void GMICEffect::statusDisplayFromHost()
{
	if (!statusVisibilityOnHost()) return;
	const bool draft = draftModeValue().value_or(false);
	for (int i = 1; i <= _gd.nofFilterParams; i++) {
		if (!_gd.param[i].followsStatus) continue;
		OFX::Param* const param = paramBase(_params[i]);
		if (!param) continue;
		const std::optional<bool> secret = hostQuery([param] { return param->getIsSecret(); });
		const std::optional<bool> enabled = hostQuery([param] { return param->getIsEnable(); });
		if (!secret || !enabled) continue;
		if (*secret) {
			_statusDisplay[i] = DisplayStatus::Hidden;
		} else if (!_gd.param[i].draftModeOnly || draft) {
			_statusDisplay[i] = *enabled ? DisplayStatus::Normal : DisplayStatus::Disabled;
		}
	}
}

void GMICEffect::failUnlessAborted() const
{
	// no output image, or no Source image (the main input, not optional): the output was not
	// written. If we were interrupted, the failed fetch is fine, just return kOfxStatOK (the
	// host discards an aborted render); otherwise fail, so that the host doesn't use (and
	// cache) an unwritten output (as in the OFX Programming Guide's examples).
	if (!abort()) {
		OFX::throwSuiteStatusException(kOfxStatFailed);
	}
}

// Render scale (issues #49 and #179). G'MIC parameters carry no unit, so pixel-sized ones (radii,
// sizes, amplitudes in pixels) can't be scaled with the render scale, and a zoomed-out viewer or a
// proxy render wouldn't match the full-resolution render.
// - Natron, filters whose preview factor ends with "+" (pluginSupportsRenderScale: G'MIC's "the
//   preview is accurate at any zoom"): every render scale is accepted, and the inputs come at
//   that scale, as in G'MIC-Qt's zoomed preview.
// - Natron, the other filters: the actions fail for render scales other than 1. Natron then marks
//   the effect as not supporting render scale (OfxEffectInstance tries the region of definition at
//   scale 0.5), renders it at full resolution, and downscales the result
//   (renderFullScaleThenDownscale in EffectInstance::renderRoI).
// - Other hosts (Resolve, Nuke, Vegas): every render scale is accepted, as before, with unscaled
//   pixel-sized parameters. They don't fall back to full resolution: a refusal would fail the
//   render.
// Natron is recognized by kNatronOfxHostIsNatron, not by kOfxPropName, which Natron can set to
// another host's name for compatibility. The same rule for every action that has a render scale
// (region of definition, regions of interest, isIdentity, render): throws kOfxStatFailed if the
// action must fail.
void GMICEffect::refuseRenderScale(const OfxPointD& renderScale) const
{
	const bool scaled = renderScale.x != 1. || renderScale.y != 1.;
	if (scaled && hostIsNatron() && !pluginSupportsRenderScale(_gd)) {
		OFX::throwSuiteStatusException(kOfxStatFailed);
	}
}

// A point parameter's canonical coordinates as G'MIC's: percent of the image rect (in pixels, of
// pixel aspect ratio par) at renderScale, from its top-left corner (G'MIC's y goes down); an empty
// rect (no input, empty output) counts as 1 pixel, so as not to divide by 0. pointFromPercent is
// its inverse.
static OfxPointD pointToPercent(const OfxPointD& p, const OfxRectI& rect, double par, const OfxPointD& renderScale)
{
	const int w = std::max(1, rect.x2 - rect.x1), h = std::max(1, rect.y2 - rect.y1);
	return { (p.x * renderScale.x / par - rect.x1) * 100. / w, 100. - (p.y * renderScale.y - rect.y1) * 100. / h };
}

static OfxPointD pointFromPercent(const OfxPointD& percent, const OfxRectI& rect, double par, const OfxPointD& renderScale)
{
	const int w = std::max(1, rect.x2 - rect.x1), h = std::max(1, rect.y2 - rect.y1);
	return { (percent.x * w / 100. + rect.x1) * par / renderScale.x, ((100. - percent.y) * h / 100. + rect.y1) / renderScale.y };
}

// dstRect is in pixels; point parameters are in canonical coordinates: pixel x = canonical x *
// renderScale.x / par, pixel y = canonical y * renderScale.y (par: the pixel aspect ratio of the
// image dstRect belongs to)
void GMICEffect::fetchParamValues(SequenceData& sd, const OfxRectI& dstRect, double par, double t, const OfxPointD& renderScale) const
{
	for (int i = 0; i < _gd.nofParams; i++) {
		const Parameter& param = _gd.param[i];
		float* const value = sd.floatValue[i].data();
		switch (param.paramType) {
		case ParamType::Float:
			value[0] = static_cast<float>(std::get<OFX::DoubleParam*>(_params[i])->getValueAtTime(t));
			break;
		case ParamType::Int:
			value[0] = static_cast<float>(std::get<OFX::IntParam*>(_params[i])->getValueAtTime(t));
			break;
		case ParamType::Color:
			if (colorHasAlpha(param)) {
				const OfxRGBAColourD c = std::get<OFX::RGBAParam*>(_params[i])->getValueAtTime(t);
				value[0] = static_cast<float>(c.r);
				value[1] = static_cast<float>(c.g);
				value[2] = static_cast<float>(c.b);
				value[3] = static_cast<float>(c.a);
			} else {
				const OfxRGBColourD c = std::get<OFX::RGBParam*>(_params[i])->getValueAtTime(t);
				value[0] = static_cast<float>(c.r);
				value[1] = static_cast<float>(c.g);
				value[2] = static_cast<float>(c.b);
				value[3] = 1.f; // not passed to G'MIC
			}
			break;
		case ParamType::Point: {
			const OfxPointD p = pointToPercent(std::get<OFX::Double2DParam*>(_params[i])->getValueAtTime(t), dstRect, par, renderScale);
			value[0] = static_cast<float>(p.x);
			value[1] = static_cast<float>(p.y);
		} break;
		case ParamType::Select:
			value[0] = static_cast<float>(std::get<OFX::ChoiceParam*>(_params[i])->getValueAtTime(t));
			break;
		case ParamType::Bool:
			value[0] = std::get<OFX::BooleanParam*>(_params[i])->getValueAtTime(t) ? 1.f : 0.f;
			break;
		case ParamType::Text:
			std::get<OFX::StringParam*>(_params[i])->getValueAtTime(t, sd.textValue[i]);
			break;
		case ParamType::Button:
			value[0] = 0.f; // pressed: only in the run that the press makes (runStatus)
			break;
		default:
			break;
		}
	}
}

// Does the filter get the layer inputs (issue #289)? Not with Inputs at Active, G'MIC-Qt's "Input
// layers" Active: then Source alone, whatever is connected to the layer inputs. (Not animated.)
bool GMICEffect::layersUsed() const
{
	return _inputsChoice && _inputsChoice->getValue() != kInputsActive;
}

// While the filter doesn't get the layer inputs (layersUsed), the Layer Times group is hidden, and
// the layer inputs too on Natron, whose clips have a secret property (an extension: Natron hides
// the input arrow, and a connected input stays connected). Other hosts ignore it and show every
// input.
void GMICEffect::inputsUpdateVisibility()
{
	if (!_inputsChoice) return;
	const bool used = layersUsed();
#ifdef OFX_EXTENSIONS_NATRON
	for (size_t l = 1; l < _inputs.size(); ++l) {
		_inputs[l]->setIsSecret(!used);
	}
#endif
	if (_layerTimesGroup) _layerTimesGroup->setIsSecret(!used);
}

// the layer times of an instance at time t, for all its inputs: offsets 0 and every input from its
// own clip if the plug-in has no layer times
LayerTimes GMICEffect::layerTimesOfAll(double t) const
{
	LayerTimes lt;
	lt.nofInputs = std::min(_gd.nofInputs, kMaxLayers);
	int fromSource = 0;
	if (_layersFromSource) {
		_layersFromSource->getValueAtTime(t, fromSource);
	}
	int k = 0; // rank of the layer input with a time offset
	const bool temporalAccess = hostHasTemporalClipAccess();
	for (int i = 1; i < lt.nofInputs; i++) {
		if (_timeOffset[i]) {
			_timeOffset[i]->getValueAtTime(t, lt.offset[i]);
			lt.fromSource[i] = (++k <= fromSource);
			if (!temporalAccess && lt.offset[i] != 0) {
				lt.offset[i] = 0;
				lt.offsetIgnored[i] = true;
			}
		}
	}
	return lt;
}

// the layer times of the inputs that the filter gets at time t (getFramesNeeded,
// getRegionsOfInterest, render): only Source (nofInputs 1) with Inputs at Active (layersUsed)
LayerTimes GMICEffect::layerTimesAt(double t) const
{
	LayerTimes lt = layerTimesOfAll(t);
	if (_inputsChoice && !layersUsed()) lt.nofInputs = 1;
	return lt;
}

// The time input i is fetched at (getFramesNeeded, getRegionsOfInterest and render): the render
// time plus its offset, clamped to the frame range of the clip it comes from (its own clip or
// Source), e.g. the first frames of a window before the start of Source. With an offset of 0, the
// render time as before the layer times (the host decides what an input outside its range gives).
double GMICEffect::inputTime(const LayerTimes& lt, int i, double t) const
{
	if (lt.offset[i] == 0) return t;
	double ft = t + lt.offset[i];
	const OFX::Clip* clip = _inputs[lt.clipIndex(i)];
	if (const std::optional<OfxRangeD> range = frameRangeOf(*clip);
		range && range->min <= range->max) {
		ft = std::max(range->min, std::min(ft, range->max));
	}
	return ft;
}

// The time that the filter runs at for a render at time t (issue #255): a sequence generator's
// Input Frame (not animated), whatever t: its inputs (also with layer times, from that time) and
// its parameters' values; t for the other plug-ins, and on a host without temporal clip access
// (issue #292: no input at another frame; a sequence generator's render fails, see render)
double GMICEffect::runTime(double t) const
{
	return (_inputFrame && hostHasTemporalClipAccess()) ? (double)_inputFrame->getValue() : t;
}

// The times of sd for a render at time t (see SequenceData::time): Output Layer "Frame" counts
// frames from the start of Source (0 if none, or infinite), or from the start of a sequence
// generator's sequence, Input Frame + Output Offset
void GMICEffect::setFrameTimes(SequenceData& sd, double t) const
{
	sd.time = runTime(t);
	sd.frameTime = t;
	if (_inputFrame) {
		sd.frameRangeStart = (double)_inputFrame->getValue() + (double)_outputOffset->getValue();
		return;
	}
	if (const std::optional<OfxRangeD> range = frameRangeOf(*_inputs[0]);
		range && range->min <= range->max && std::fabs(range->min) < 1e9) {
		sd.frameRangeStart = range->min;
	}
}

// tells the host what region we are capable of filling: Source's (the host's default if it can't
// be read), or with Resize Mode Dynamic, the result's (see resultRoD); a sequence generator's at
// the time it runs at (runTime)
bool GMICEffect::getRegionOfDefinition(const OFX::RegionOfDefinitionArguments& args, OfxRectD& rod)
{
	refuseRenderScale(args.renderScale);
	OFX::Clip* source = _inputs[0];
	const double t = runTime(args.time);
	const std::optional<OfxRectD> sourceRod = hostQuery([&] { return source->getRegionOfDefinition(t); });
	if (!sourceRod) return false;
	rod = *sourceRod;
	// (a host without multi-resolution keeps the output at Source's size: no probe, see
	// pluginKeepsResultSize)
	// (a sequence generator's frame outside its sequence, transparent black, or on a host where its
	// render fails: no probe either, see runsNoFilter)
	if (pluginKeepsResultSize() && !pluginPassesSourceThrough(_gd) && source->isConnected() && !isEmpty(*sourceRod) &&
		_resizeMode->getValueAtTime(t) == kResizeModeDynamic && !runsNoFilter(args.time)) {
		try {
			if (const std::optional<OfxRectD> result = resultRoD(*sourceRod, args.time, args.renderScale)) {
				rod = *result;
			}
		} catch (const std::bad_alloc&) {
			gmicLog("G'MIC: %s: not enough memory to measure the result's size: the output keeps Source's size\n",
			        _gd.pluginInfo.name.c_str());
		}
	}
	return true;
}

// the pixels of a canonical rectangle, as hosts compute the bounds of images (Natron's
// RectD::toPixelEnclosing, hostDemo's canonicalToPixelEnclosing)
OfxRectI toPixelEnclosing(const OfxRectD& r, const OfxPointD& renderScale, double par)
{
	return OfxRectI{ (int)std::floor(r.x1 * renderScale.x / par), (int)std::floor(r.y1 * renderScale.y),
		(int)std::ceil(r.x2 * renderScale.x / par), (int)std::ceil(r.y2 * renderScale.y) };
}

// The canonical coordinate of a pixel edge p (x: par is the pixel aspect ratio and scale the
// render scale x; y: par 1 and the render scale y), such that the host's rounding of the region of
// definition to pixels (toPixelEnclosing: floor(c * scale / par) for the low edges, ceil for the
// high ones, as Natron's RectD::toPixelEnclosing) gives p back. Exact when it does (e.g. an edge at
// 0 stays 0, which Natron's connection test compares exactly); else moved inwards by 1e-6 pixel,
// the same in both axes.
double canonicalEdge(int p, double par, double scale, bool high)
{
	const double c = p * par / scale;
	const double back = high ? std::ceil(c * scale / par) : std::floor(c * scale / par);
	if (back == p) return c;
	constexpr double kInwards = 1e-6; // pixel
	return (high ? p - kInwards : p + kInwards) * par / scale;
}

// The values of a render at this time (see render) for the predictions (resultRoD,
// sequenceLength): the inputs' sizes without their images, and the parameters, at the time the
// filter runs at (runTime); Source's rectangle sourceRod in pixels at the render scale, and its
// pixel aspect ratio
struct GMICEffect::PredictionValues
{
	explicit PredictionValues(int nofParams) : values(nofParams) {}
	SequenceData values;
	OfxRectI sourcePixels{};
	double par = 1.;
};

// Resize Mode Dynamic (issue #175): the region of definition of the result, from its geometry
// (pluginResultGeometry, which predicts it from small probes of the inputs' regions of
// definition, at the time the filter runs at, with the layer times). Empty if it is Source's (a result of
// Source's size at its corner: Source's region of definition, exactly as before), or if it is
// unknown (G'MIC failed, or a size that isn't affine).
// At the action's render scale (issue #179: the filters whose preview factor ends with "+" in
// Natron, every filter elsewhere): the inputs' pixels and the point percentages at that scale,
// as the render gets them, so the probes' command lines and cache keys are the render's at that
// scale. (Natron's other filters refuse a render scale here, before any probe.) The pixel
// rectangle is the result's, its top-left corner at Source's moved by the result's pos(x,y) in a
// layout, or its bottom-left corner at Source's otherwise (ResultGeometry), in canonical
// coordinates (see canonicalEdge).
std::optional<OfxRectD> GMICEffect::resultRoD(const OfxRectD& sourceRod, double time, const OfxPointD& renderScale) const
{
	const PredictionValues v = predictionValues(sourceRod, time, renderScale);
	const OfxRectI& sourcePixels = v.sourcePixels;
	const double par = v.par;
	const std::optional<ResultGeometry> g = pluginResultGeometry(v.values, _gd);
	const int sw = sourcePixels.x2 - sourcePixels.x1, sh = sourcePixels.y2 - sourcePixels.y1;
	if (!g || (!g->hasMargin() && g->x == 0 && g->y == 0 && g->width == sw && g->height == sh)) return std::nullopt;
	// pixels (y up): the result's rectangle (see ResultGeometry::bottom), then its margin
	const int rx1 = sourcePixels.x1 + g->x, ry1 = g->bottom(sourcePixels.y1, sourcePixels.y2);
	const int x1 = rx1 - g->marginLeft, y1 = ry1 - g->marginBottom;
	const int x2 = rx1 + g->width + g->marginRight, y2 = ry1 + g->height + g->marginTop;
	return OfxRectD{ canonicalEdge(x1, par, renderScale.x, false), canonicalEdge(y1, 1., renderScale.y, false),
		canonicalEdge(x2, par, renderScale.x, true), canonicalEdge(y2, 1., renderScale.y, true) };
}

// (see PredictionValues)
GMICEffect::PredictionValues GMICEffect::predictionValues(const OfxRectD& sourceRod, double time, const OfxPointD& renderScale) const
{
	PredictionValues v(_gd.nofParams);
	SequenceData& values = v.values;
	SequenceData* const sd = &values;
	for (int i = 0; i < _gd.nofParams; i++) {
		sd->textValue[i] = _gd.param[i].text;
		std::copy(_gd.param[i].defaultValue, _gd.param[i].defaultValue + 4, sd->floatValue[i].begin());
	}
	setFrameTimes(values, time);
	const double runT = sd->time;
	double& par = v.par;
	par = hostQuery([this] { return _inputs[0]->getPixelAspectRatio(); }).value_or(1.);
	if (!(par > 0.)) par = 1.;
	v.sourcePixels = toPixelEnclosing(sourceRod, renderScale, par);
	const LayerTimes lt = layerTimesAt(runT);
	for (int i = 0; i < lt.nofInputs; i++) {
		const int c = lt.clipIndex(i);
		OFX::Clip* clip = _inputs[c];
		if (!clip->isConnected()) break;
		const double t = inputTime(lt, i, runT);
		const std::optional<OfxRectD> inRod = i == 0 ? std::optional<OfxRectD>(sourceRod) : hostQuery([&] { return clip->getRegionOfDefinition(t); });
		if (!inRod || isEmpty(*inRod)) break;
		const OfxRectI r = toPixelEnclosing(*inRod, renderScale, par);
		World& in = sd->inWorld[i];
		in.name = inputName(c);
		in.opaque = clipIsOpaque(*clip);
		in.origin_x = r.x1;
		in.origin_y = r.y1;
		in.width = r.x2 - r.x1;
		in.height = r.y2 - r.y1;
		sd->inputConnected[i] = true;
	}
	fetchParamValues(values, v.sourcePixels, par, runT, renderScale);
	return v;
}

// tells the host how much of the input we need to fill the given window
void GMICEffect::getRegionsOfInterest(const OFX::RegionsOfInterestArguments& args, OFX::RegionOfInterestSetter& rois)
{
	refuseRenderScale(args.renderScale);
	// G'MIC processes whole images: ask for the full region of definition of every input, not just
	// the part under the render window (the default), which gave a cropped input when the viewer
	// shows part of the image (issue #2)
	// With layer times, the region of definition of each frame fetched (see render): the union of
	// them for Source, whose frames may also be layers. A sequence generator's at its Input Frame,
	// and none outside its sequence or on a host where its render fails (runsNoFilter: the render
	// fetches no input).
	const int n = std::min((int)_inputs.size(), kMaxLayers);
	if (runsNoFilter(args.time)) {
		for (int c = 0; c < n; ++c) rois.setRegionOfInterest(*_inputs[c], OfxRectD{ 0., 0., 0., 0. });
		return;
	}
	const double runT = runTime(args.time);
	const LayerTimes lt = layerTimesAt(runT);
	std::vector<std::optional<OfxRectD>> roi((size_t)n);
	for (int i = 0; i < lt.nofInputs; ++i) {
		const int c = lt.clipIndex(i);
		OFX::Clip* clip = _inputs[c];
		const double t = inputTime(lt, i, runT);
		const std::optional<OfxRectD> rod = hostQuery([&] { return clip->getRegionOfDefinition(t); });
		if (!rod) continue;
		if (!roi[c] || isEmpty(*roi[c])) {
			roi[c] = *rod;
		} else if (!isEmpty(*rod)) { // (an empty rectangle, e.g. at 0,0, would extend the union)
			roi[c]->x1 = std::min(roi[c]->x1, rod->x1);
			roi[c]->y1 = std::min(roi[c]->y1, rod->y1);
			roi[c]->x2 = std::max(roi[c]->x2, rod->x2);
			roi[c]->y2 = std::max(roi[c]->y2, rod->y2);
		}
	}
	for (int c = 0; c < n; ++c) {
		if (lt.fromSource[c] || c >= lt.nofInputs) {
			// a layer clip not used (its layer comes from Source, or Inputs is Active): an empty
			// region, so that the host doesn't render it (e.g. Natron skips the inputs with an empty RoI)
			roi[c] = OfxRectD{ 0., 0., 0., 0. };
		}
		if (roi[c]) {
			rois.setRegionOfInterest(*_inputs[c], *roi[c]);
		}
	}
}

// the frames needed from each input clip (only with layer times or for a sequence generator, which
// declare temporal clip access): every frame fetched by render, i.e. the time the filter runs at
// (runTime: the render time, or the Input Frame) for Source, and that time plus the offset of each
// layer input from its own clip or from Source
void GMICEffect::getFramesNeeded(const OFX::FramesNeededArguments& args, OFX::FramesNeededSetter& frames)
{
	if ((!_layersFromSource && !_inputFrame) || !hostHasTemporalClipAccess()) {
		return; // the host's default (without temporal clip access: every input at the render time)
	}
	const double runT = runTime(args.time);
	const LayerTimes lt = layerTimesAt(runT);
	const int n = std::min((int)_inputs.size(), kMaxLayers);
	std::vector<std::vector<double>> times((size_t)n);
	for (int i = 0; i < lt.nofInputs; ++i) { // (only Source with Inputs at Active)
		std::vector<double>& f = times[lt.clipIndex(i)];
		const double t = inputTime(lt, i, runT);
		if (std::find(f.begin(), f.end(), t) == f.end()) {
			f.push_back(t);
		}
	}
	for (int c = 0; c < n; ++c) {
		// a clip whose frames all come from Source, or not used (Inputs at Active): the run time (the
		// default for the plug-ins without a sequence; an empty range can't be given), it isn't
		// fetched and its RoI is empty
		// (getRegionsOfInterest)
		if (times[c].empty()) times[c].push_back(runT);
		std::sort(times[c].begin(), times[c].end());
		for (const double t : times[c]) {
			frames.setFramesNeeded(*_inputs[c], OfxRangeD{ t, t });
		}
	}
}

// the frame range of Source (the host's default if it can't be read); only called in the general
// context. A sequence generator with Output Layer "Frame" (issue #255): its sequence, from Input
// Frame + Output Offset, for as many frames as it has results (sequenceLength); Source's if that
// isn't known, or on a host where its render fails (cantRenderOnHost: no length run).
bool GMICEffect::getTimeDomain(OfxRangeD& range)
{
	if (_inputFrame && _outputLayer->getValue() == kOutputLayerFrame && !cantRenderOnHost()) {
		std::optional<unsigned int> n;
		try {
			n = sequenceLength(LengthRun::Measure);
		} catch (const std::exception& e) { // (a host query that failed: Source's range)
			gmicLog("G'MIC: %s: the sequence's length could not be measured (%s): the frame range is Source's\n",
			        _gd.pluginInfo.name.c_str(), e.what());
		}
		if (n) {
			range.min = (double)_inputFrame->getValue() + (double)_outputOffset->getValue();
			range.max = range.min + (double)*n - 1.;
			return true;
		}
	}
	const OFX::Clip* source = _inputs[0];
	const std::optional<OfxRangeD> sourceRange = frameRangeOf(*source);
	if (!sourceRange) return false;
	range = *sourceRange;
	return true;
}

// A sequence generator's number of frames with its current values (pluginSequenceLength), at its
// Input Frame and full scale; empty if it isn't known (no Source, or the run failed). Measure runs
// the filter if it hasn't run yet with these values; LookUp only gives the length measured.
std::optional<unsigned int> GMICEffect::sequenceLength(LengthRun lengthRun) const
{
	const double t = (double)_inputFrame->getValue();
	OFX::Clip* source = _inputs[0];
	if (!source->isConnected()) return std::nullopt;
	const std::optional<OfxRectD> sourceRod = hostQuery([&] { return source->getRegionOfDefinition(t); });
	if (!sourceRod || isEmpty(*sourceRod)) return std::nullopt;
	return pluginSequenceLength(predictionValues(*sourceRod, t, OfxPointD{ 1., 1. }).values, _gd, lengthRun);
}

// Is frame t outside a sequence generator's sequence (issue #293), where its output is transparent
// black (Output Layer "Frame")? Before its first frame, Input Frame + Output Offset, or past its
// end once its length is known (sequenceLength, measured by getTimeDomain, not here). There the
// region of definition is Source's without a prediction, the regions of interest are empty, and
// the render fetches no input. (The frames needed stay those of the sequence, at the Input Frame,
// which the host already has: kOfxImageEffectActionGetFramesNeeded can't say "none", since "the
// default frame range is simply the single frame" of the render time, and "all the frame ranges
// in the outArgs property set must initialised to this value before the action is called".)
bool GMICEffect::outsideSequence(double t) const
{
	if (!_inputFrame || _outputLayer->getValue() != kOutputLayerFrame) return false;
	const double start = (double)_inputFrame->getValue() + (double)_outputOffset->getValue();
	// (the frame of the sequence, rounded as pluginProcess rounds it)
	const double k = std::floor(t - start + 0.5);
	if (k < 0.) return true;
	try {
		const std::optional<unsigned int> n = sequenceLength(LengthRun::LookUp);
		return n && k >= (double)*n;
	} catch (const std::exception&) { // (a host query that failed: maybe inside)
		return false;
	}
}

// Is the plug-in a sequence generator on a host without temporal clip access (issue #292)? Its
// renders then fail, with an error (see render), so the other actions do no work for them (issue
// #302): Source's frame range without the length run (getTimeDomain), Source's region of
// definition without the size prediction, and an empty region of interest (runsNoFilter), as
// outside the sequence.
bool GMICEffect::cantRenderOnHost() const
{
	return _inputFrame != nullptr && !hostHasTemporalClipAccess();
}

// Premultiplication (issue #43). G'MIC filters work on straight (unpremultiplied) colours:
// premultiplied inputs are unpremultiplied before G'MIC. The output is declared premultiplied (and
// the result is premultiplied back) only if the main input is premultiplied. If Source is opaque
// (clipIsOpaque: G'MIC gets it as RGB) and the filter's result has no alpha channel
// (pluginResultIsOpaque, one run on small probes), the output is declared opaque, as G'MIC-Qt's
// result on a layer without alpha has none: a G'MIC node after it then gets RGB too.
// kOfxImageEffectPropPreMultiplication, "out args property in the
// kOfxImageEffectActionGetClipPreferences action (read/write)", has kOfxImageOpaque among its valid
// values (ofxImageEffect.h; the guide's "Specifying Premultiplication" only names the other two),
// and the property is in OFX 1.0, so this works on OFX 1.4 hosts; the render then gives every pixel
// an alpha of 1 ("the alpha component in all pixels is set to the white point"), also if a run on
// other images gives an alpha after all. Otherwise it is declared unpremultiplied: the result has
// straight colours, and its alpha isn't known to be 1.
void GMICEffect::getClipPreferences(OFX::ClipPreferencesSetter& clipPreferences)
{
	// the output clip only supports RGBA (render writes 4 channels), even for an Alpha input.
	// The output depth is not set: the plug-in doesn't support multiple clip depths, so the host
	// gives all clips the same depth (and a spec-conformant host refuses the write).
	clipPreferences.setClipComponents(*_output, OFX::ePixelComponentRGBA);
	OFX::Clip* const source = _inputs[0];
	const bool premultiplied = hostQuery([source] { return source->getPreMultiplication(); }) == OFX::eImagePreMultiplied;
	OFX::PreMultiplicationEnum premult = premultiplied ? OFX::eImagePreMultiplied : OFX::eImageUnPreMultiplied;
	if (!premultiplied && source->isConnected() && clipIsOpaque(*source) && !cantRenderOnHost()) {
		// (at the host's current frame, at full scale)
		const double t = hostQuery([this] { return timeLineGetTime(); }).value_or(0.);
		const std::optional<OfxRectD> sourceRod = hostQuery([&] { return source->getRegionOfDefinition(t); });
		if (sourceRod && !isEmpty(*sourceRod) &&
			pluginResultIsOpaque(predictionValues(*sourceRod, t, OfxPointD{ 1., 1. }).values, _gd).value_or(false)) {
			premult = OFX::eImageOpaque;
		}
	}
	clipPreferences.setOutputPremultiplication(premult);
	// Output Layer "Frame": the output changes with the frame, also for still inputs. Not set for
	// the layer times: a host keys the images by time when an input varies (inputs fetched at
	// other frames), and a frame varying output would re-render still inputs every frame.
	if (_animateSeed->getValue() || _outputLayer->getValue() == kOutputLayerFrame) {
		clipPreferences.setOutputFrameVarying(true);
	}
}

// are the settings of the effect performing an identity operation
bool GMICEffect::isIdentity(const OFX::IsIdentityArguments& args, OFX::Clip*& identityClip, double& identityTime
#ifdef OFX_EXTENSIONS_NUKE
	, int& /*view*/, std::string& /*plane*/
#endif
	)
{
	// a filter with no command (most About pages): Source, as G'MIC-Qt leaves the image unchanged
	if (pluginPassesSourceThrough(_gd)) {
		identityClip = _inputs[0];
		identityTime = args.time;
		return true;
	}
	refuseRenderScale(args.renderScale);
	return false;
}

// relative to Source (the parameters below are set from here only: parameters cannot be set in
// render, and should only be set in the instance changed action or in interacts)
void GMICEffect::changedParam(const OFX::InstanceChangedArgs& args, const std::string& paramName)
{
	// Layers from Source raised by the user: give the layers it adds whose offset is still 0 the
	// previous frames (Layer -k at -k), a frame window instead of copies of the current frame. Not
	// when it is lowered or changed otherwise (undo, redo, reset, project load, a script): its value is
	// tracked on every change. Natron reports some internal edits as user edits. The offset is the
	// parameter's own, also on a host without temporal clip access, which ignores it (issue #307).
	if (_layersFromSource && paramName == kLayersFromSourceParam) {
		const int previous = _lastLayersFromSource;
		_layersFromSource->getValue(_lastLayersFromSource);
		if (args.reason == OFX::eChangeUserEdit && _lastLayersFromSource > previous) {
			const LayerTimes lt = layerTimesOfAll(args.time); // (also while Inputs is Active)
			int k = 0;
			for (int i = 1; i < lt.nofInputs; i++) {
				if (!_timeOffset[i]) continue;
				++k;
				if (k > previous && lt.fromSource[i] && lt.offset[i] == 0 && !lt.offsetIgnored[i]) {
					_timeOffset[i]->setValue(-k);
				}
			}
		}
	}

	// Inputs changed in any way (issue #289): the layer inputs shown or hidden, and _persistent
	// emptied, as G'MIC-Qt's MainWindow::onInputModeChanged() does; by the user, a run for the
	// status (see endChanged), as G'MIC-Qt's preview after a change of the input mode
	if (paramName == kInputsParam) {
		inputsUpdateVisibility();
		_gmic.persistent()->clear();
		if (args.reason == OFX::eChangeUserEdit && _gd.statusOnEdit) {
			statusPendingAt(args.time);
		}
	}

	// Preview/Draft Mode changed in any way: the parameters of the preview command only
	if (paramName == kDraftModeParam) {
		draftModeUpdateEnabled();
	}

	// Resize Mode changed in any way: Size Prediction Limit only matters with Dynamic
	if (paramName == kResizeModeParam) {
		predictionLimitUpdateEnabled();
	}

	// a fave picked by the user (or a script): its values (issue #185). Not on the plug-in's own
	// reset of the choice (a plug-in edit). The pick itself is no undo step (kOfxParamPropCanUndo
	// off): the fave's values are one.
	if (paramName == kFaveParam) {
		if (args.reason == OFX::eChangeUserEdit) applyFave(args.time);
		return;
	}

	// the Randomize button pressed, by the user or a script (Natron reports both as user edits)
	if (paramName == kRandomizeParam) {
		if (args.reason == OFX::eChangeUserEdit) randomize(args.time);
		return;
	}

	// Output Layer changed in any way: no longer Frame, the results kept for it can go
	if (paramName == kOutputLayerParam) {
		pluginOutputLayerChanged(_gmic, _outputLayer->getValue());
	}

	// a removable point's checkbox, changed in any way (user edit, undo, a script...), and a point
	// changed by the user
	for (int i = 1; i < _gd.nofParams; i++) {
		const Parameter& param = _gd.param[i];
		if (param.paramName != paramName) continue;
		if (isPointCheckbox(i)) {
			pointsUpdateEnabled(i);
		}
		break;
	}

	// a push button pressed (issue #174), by the user or a script (Natron reports both as user
	// edits); another parameter of the filter edited by the user (also an undo or a redo, which
	// Natron reports as user edits): a run for the status at the end of the bracket (issue #173,
	// see endChanged). The plug-in's own changes (eChangePluginEdit) ask for none.
	if (args.reason == OFX::eChangeUserEdit) {
		for (int i = 1; i <= _gd.nofFilterParams; i++) {
			if (_gd.param[i].paramName != paramName) continue;
			if (_gd.param[i].paramType == ParamType::Button) {
				runStatus(args.time, i); // (during a run: at the end of the bracket, see endChanged)
			} else if (_gd.statusOnEdit) {
				statusPendingAt(args.time);
			}
			break;
		}
	}

	// we are only interested in user edits below
	if (args.reason != OFX::eChangeUserEdit) return;

	// a point changed by the user
	for (int i = 0; i < _gd.nofParams; i++) {
		const Parameter& param = _gd.param[i];
		if (param.paramType != ParamType::Point || param.paramName != paramName) continue;
		pointChangedByUser(i, args.time);
		break;
	}
}

OFX::Double2DParam* GMICEffect::pointParamAt(int i) const
{
	OFX::Double2DParam* const* point = (i >= 0 && i < _gd.nofParams) ? std::get_if<OFX::Double2DParam*>(&_params[i]) : nullptr;
	return point ? *point : nullptr;
}

// Point i changed by the user, in the parameters or with its handle (GMICPointsInteract, whose changes
// the host reports as plug-in edits), from the instance changed action or an interact action: reset
// to its default (if moveToSource), it goes within Source too (pointsMoveToSource sets parameters:
// the instance changed actions this causes are plug-in edits, ignored in changedParam; the handles
// pass false: a drag is not a reset); moved elsewhere, the plug-in forgets the value it gave it.
void GMICEffect::pointChangedByUser(int i, double time, bool moveToSource)
{
	OFX::Double2DParam* point = pointParamAt(i);
	if (!point) return;
	pointDenormaliseDefault(*point); // (a Reset on a host that ignores normalised defaults)
	const std::optional<OfxPointD> v = hostQuery([point] { return point->getValue(); });
	if (!v) return;
	if (pointIsDefault(_gd.param[i], v->x, v->y)) {
		if (!moveToSource) return;
		pointsMoveToSource(time, i);
	} else {
		// moved elsewhere by the user: forget the value the plug-in gave it
		pointsFromSourceRead();
		if (_pointFromSource[i] && !pointValueIs(*_pointFromSource[i], v->x, v->y)) {
			_pointFromSource[i].reset();
			pointsFromSourceWrite();
		}
	}
}

// An input connected, disconnected or changed by the user (kOfxTypeClip, kOfxChangeUserEdited):
// Source moves the point defaults within it. Source, or a layer input that the filter gets (with
// Inputs not at Active, issue #304), then runs the status (see endChanged), so that the values it
// gives come from the inputs the filter now gets, as in G'MIC-Qt, whose preview reads the layers
// again at each run; not while Source is disconnected (the run needs it). A host that connects the
// clips of a loaded project after kOfxActionCreateInstance gives kOfxChangePluginEdited (Natron;
// upstream openfx main's kOfxActionInstanceChanged), which keeps the loaded values; a host that
// gives kOfxChangeUserEdited there (as main's kOfxActionCreateInstance says, and OFX 1.5.1, where
// loading values is a user edit) may get a run per connected input at load, with the same values.
void GMICEffect::changedClip(const OFX::InstanceChangedArgs& args, const std::string& clipName)
{
	if (args.reason != OFX::eChangeUserEdit || clipName == kOfxImageEffectOutputClipName) return;
	const bool source = clipName == inputName(0);
	if (source) pointsMoveToSource(args.time, -1);
	if (_gd.statusOnEdit && (source || layersUsed()) && _inputs[0]->isConnected()) {
		statusPendingAt(args.time);
	}
}

// The end of a bracket of instance changed actions (kOfxActionEndInstanceChanged; Natron makes one
// per edit, also for the steps of a slider drag that it groups): if the bracket had a user edit
// of the filter's parameters or of its inputs (see changedParam, changedClip), G'MIC-Qt's run of the
// preview command after a change (issue #173, see runStatus), once. Not in render, where an
// effect may not set its parameters. During a run, the host may process its events and so make
// other brackets: an edit then runs again once the run is over.
void GMICEffect::endChanged(OFX::InstanceChangeReason /*reason*/)
{
	if (_statusRunning) return; // (the run that is going on runs them once it is over)
	while (!_pressesPending.empty() || _statusPending) {
		if (!_pressesPending.empty()) {
			// a press also runs with the values that an edit gave
			const std::pair<int, double> press = _pressesPending.front();
			_pressesPending.erase(_pressesPending.begin());
			if (_pressesPending.empty()) {
				_statusPending = false;
				_statusRandomized = false; // (a press's run is a button's, not Randomize's)
			}
			runStatus(press.second, press.first);
		} else {
			_statusPending = false;
			const bool randomized = std::exchange(_statusRandomized, false);
			runStatus(_statusTime, std::nullopt, randomized);
		}
	}
}

// Point defaults (issue #73). They are declared in normalised coordinates, which the host converts
// with the project size, and the render converts points to percent of the first input, Source
// (fetchParamValues), so that they match the overlay handles: with a Source smaller than the project,
// or offset, the defaults fell outside it. So, when the user connects or changes the Source clip
// (instance changed action: parameters cannot be set in render, and should only be set in the
// instance changed action or in interacts), each point parameter still at its default is moved to its G'MIC default within
// Source's region of definition, as openfx-misc's Transform does with its center; so is a point that
// the user resets to its default (or sets to it) in the parameters (a point dragged onto it with its
// handle is not a reset: see GMICPointsInteract). Points don't follow Source when its size changes
// otherwise (e.g. a Reformat upstream edited), as with openfx-misc. A point is at its default if it
// is not animated and has the default converted with the project size and offset, with the size only
// (Natron ignores the offset), or unconverted (hosts without a project size); or the value the
// plug-in gave it at the previous change of Source, kept in kPointsFromSourceParam. Points the user
// moved elsewhere stay where they are; an undo that brings a point back to its default is a user edit
// too, and moves it again.
bool GMICEffect::pointIsDefault(const Parameter& param, double x, double y) const
{
	const OfxPointD n = pointNormalisedDefault(param);
	const std::optional<OfxPointD> size = hostQuery([this] { return getProjectSize(); });
	if (!size || !(size->x > 0. && size->y > 0.)) {
		// no project size: the host can't have converted the default (a user point at these
		// coordinates, a fraction of a pixel, would be taken for the default otherwise)
		return pointValueIs(x, n.x) && pointValueIs(y, n.y);
	}
	const OfxPointD offset = hostQuery([this] { return getProjectOffset(); }).value_or(OfxPointD{ 0., 0. });
	return (pointValueIs(x, n.x * size->x + offset.x) && pointValueIs(y, n.y * size->y + offset.y)) ||
		(pointValueIs(x, n.x * size->x) && pointValueIs(y, n.y * size->y));
}

// Point defaults on hosts that ignore normalised defaults (issue #221: DaVinci Resolve, which lacks
// kOfxParamPropDefaultCoordinateSystem, gives the normalised default as is, a fraction of a pixel):
// on those hosts only, a point still at its normalised default is converted with the project size
// and offset, as the host should have done (SupportExt's ofxsDenormaliseUntouchedDefault, which
// leaves edited and animated points alone). pointIsDefault then sees it as at its default, and
// pointsMoveToSource can move it within Source. Called when the instance is created (a new
// instance, or a loaded untouched default) and when the user changes the point (a Reset or an undo
// that brings the raw default back): parameters may be set in the instance changed action and in
// interacts. Not without a positive project size, where pointIsDefault takes the raw value for the
// default. Best effort: a host failure leaves the point as it is. COMMERCIAL builds have no
// SupportExt (GPL): the points keep the host's value.
void GMICEffect::pointDenormaliseDefault(OFX::Double2DParam& point)
{
#ifndef OFX_GMIC_COMMERCIAL
	hostTry([this, &point] {
		const OfxPointD size = getProjectSize();
		if (size.x > 0. && size.y > 0.) OFX::ofxsDenormaliseUntouchedDefault(*this, point, /*isPosition=*/true);
	});
#else
	(void)point;
#endif
}

// Source's region of definition, if it is connected, finite and not empty
std::optional<OfxRectD> GMICEffect::sourceRoD(double time) const
{
	OFX::Clip* source = _inputs[0];
	if (!source->isConnected()) return std::nullopt;
	const std::optional<OfxRectD> rod = hostQuery([&] { return source->getRegionOfDefinition(time); });
	if (rod && rod->x2 > rod->x1 && rod->y2 > rod->y1 && rod->x1 > kOfxFlagInfiniteMin && rod->y1 > kOfxFlagInfiniteMin &&
		rod->x2 < kOfxFlagInfiniteMax && rod->y2 < kOfxFlagInfiniteMax) {
		return rod;
	}
	return std::nullopt;
}

// The image that the points are relative to at time, a time the filter runs at (its callers
// convert the host's time with runTime: a sequence generator's Input Frame), as in a render
// (fetchInputs): Source's region of definition, else the project's frame; none if the host gives
// neither (no project size, or an empty one)
std::optional<GMICEffect::PointsImage> GMICEffect::pointsImage(double time) const
{
	if (const std::optional<OfxRectD> rod = sourceRoD(time)) {
		return PointsImage{ *rod, hostQuery([this] { return _inputs[0]->getPixelAspectRatio(); }).value_or(1.) };
	}
	const std::optional<OfxPointD> size = hostQuery([this] { return getProjectSize(); });
	if (!size || !(size->x > 0. && size->y > 0. && std::isfinite(size->x) && std::isfinite(size->y))) return std::nullopt;
	const OfxPointD offset = hostQuery([this] { return getProjectOffset(); }).value_or(OfxPointD{ 0., 0. });
	return PointsImage{ { offset.x, offset.y, offset.x + size->x, offset.y + size->y },
		hostQuery([this] { return getProjectPixelAspectRatio(); }).value_or(1.) };
}

// kPointsFromSourceParam: "<parameter name>=<x>,<y>;" for each point the plug-in moved
void GMICEffect::pointsFromSourceRead()
{
	std::fill(_pointFromSource.begin(), _pointFromSource.end(), std::nullopt);
	if (!_pointsFromSource) return;
	const std::optional<std::string> value = hostQuery([this] { return _pointsFromSource->getValue(); });
	if (!value) return;
	const std::string& str = *value;
	std::string::size_type b = 0;
	while (b < str.size()) {
		std::string::size_type e = str.find(';', b);
		if (e == std::string::npos) e = str.size();
		const std::string item = str.substr(b, e - b);
		b = e + 1;
		const std::string::size_type eq = item.rfind('='), comma = item.rfind(',');
		if (eq == std::string::npos || comma == std::string::npos || comma < eq) continue;
		const std::string name = item.substr(0, eq);
		for (int i = 0; i < _gd.nofParams; i++) {
			if (_gd.param[i].paramType == ParamType::Point && _gd.param[i].paramName == name) {
				const std::optional<double> px = pointValueParse(item.substr(eq + 1, comma - eq - 1));
				const std::optional<double> py = pointValueParse(item.substr(comma + 1));
				if (px && py) {
					_pointFromSource[i] = OfxPointD{ *px, *py };
				}
			}
		}
	}
}

void GMICEffect::pointsFromSourceWrite()
{
	if (!_pointsFromSource) return;
	std::string str;
	for (int i = 0; i < _gd.nofParams; i++) {
		if (_gd.param[i].paramType != ParamType::Point || !_pointFromSource[i]) continue;
		str += _gd.param[i].paramName + "=" + pointValueToString(_pointFromSource[i]->x) + "," +
			pointValueToString(_pointFromSource[i]->y) + ";";
	}
	if (hostQuery([this] { return _pointsFromSource->getValue(); }) == str) return;
	_pointsFromSource->setValue(str);
}

// Move the point parameters at their default (and, if onlyParam >= 0, only that one) within Source,
// in one edit block. Called from the instance changed action only.
void GMICEffect::pointsMoveToSource(double time, int onlyParam)
{
	const std::optional<OfxRectD> rod = sourceRoD(time);
	if (!rod) return;
	pointsFromSourceRead(); // the parameter may have been loaded, or undone
	// one undo step, begun at the first change only; best-effort: without an undo block if the host
	// refuses it
	EditBlock editBlock(*this, "Point defaults on Source", EditBlock::eBeginOnChange, EditBlock::eHostErrorsIgnore);
	bool moved = false;
	for (int i = 0; i < _gd.nofParams; i++) {
		const Parameter& param = _gd.param[i];
		if (param.paramType != ParamType::Point || (onlyParam >= 0 && i != onlyParam)) continue;
		OFX::Double2DParam* point = std::get<OFX::Double2DParam*>(_params[i]);
		const std::optional<unsigned int> keys = hostQuery([point] { return point->getNumKeys(); });
		if (keys && *keys > 0) continue; // (not all hosts count keys)
		const std::optional<OfxPointD> v = hostQuery([point] { return point->getValue(); });
		if (!v) continue;
		const bool atDefault = pointIsDefault(param, v->x, v->y) ||
			(_pointFromSource[i] && pointValueIs(*_pointFromSource[i], v->x, v->y));
		if (!atDefault) continue;
		const OfxPointD n = pointNormalisedDefault(param);
		const OfxPointD s = { rod->x1 + n.x * (rod->x2 - rod->x1), rod->y1 + n.y * (rod->y2 - rod->y1) };
		_pointFromSource[i] = s;
		editBlock.open();
		moved = true;
		if (!pointValueIs(s, v->x, v->y)) point->setValue(s.x, s.y);
	}
	if (moved) pointsFromSourceWrite();
}

// param i is the checkbox of a removable point (issue #79): the boolean parameter right after the
// point, see kParamFlagsPointEnabled
bool GMICEffect::isPointCheckbox(int i) const
{
	return i > 0 && i < _gd.nofParams && _gd.param[i].paramType == ParamType::Bool && _gd.param[i].flags == kParamFlagsPointEnabled &&
		_gd.param[i - 1].paramType == ParamType::Point;
}

// whether a parameter may be enabled at all: not disabled in its descriptor
// (DisplayStatus::Disabled), or by the last status (see applyStatusVisibility), and, for the
// parameters of the preview command only (Parameter::draftModeOnly), Preview/Draft Mode on
// (draft, its value)
bool GMICEffect::mayBeEnabled(int i, bool draft) const
{
	const Parameter& param = _gd.param[i];
	const DisplayStatus status = _statusDisplay[i].value_or(describedDisplayStatus(param));
	return status != DisplayStatus::Disabled && (!param.draftModeOnly || draft);
}

// Preview/Draft Mode, at the current time (none if the host fails)
std::optional<bool> GMICEffect::draftModeValue() const
{
	return hostQuery([this] { return _draftMode->getValue(); });
}

// The point of the removable point checkbox i is enabled, with its overlay handle, only when the
// checkbox is on (and mayBeEnabled).
void GMICEffect::pointUpdateEnabled(int checkbox, bool draft)
{
	OFX::BooleanParam* const box = std::get<OFX::BooleanParam*>(_params[checkbox]);
	const std::optional<bool> on = hostQuery([box] { return box->getValue(); });
	if (!on) return;
	OFX::Double2DParam* const point = std::get<OFX::Double2DParam*>(_params[checkbox - 1]);
	const bool enabled = *on && mayBeEnabled(checkbox - 1, draft);
	hostTry([point, enabled] { point->setEnabled(enabled); }); // (also called from createInstance)
}

// Whether point i is in use at time, as pointUpdateEnabled enables it: not disabled, its checkbox on
// if it is removable, and Preview/Draft Mode on if only the preview uses it (true if the host fails)
bool GMICEffect::pointIsOn(int i, double time) const
{
	const std::optional<bool> draft = hostQuery([this, time] { return _draftMode->getValueAtTime(time); });
	if (!mayBeEnabled(i, draft.value_or(true))) return false;
	if (!isPointCheckbox(i + 1)) return true;
	OFX::BooleanParam* const box = std::get<OFX::BooleanParam*>(_params[i + 1]);
	return hostQuery([box, time] { return box->getValueAtTime(time); }).value_or(true);
}

// the parameters that pointIsOn reads: each removable point's checkbox, and Preview/Draft Mode
std::vector<OFX::Param*> GMICEffect::pointIsOnParams() const
{
	std::vector<OFX::Param*> params{ _draftMode };
	for (int i = 1; i < _gd.nofParams; i++) {
		if (isPointCheckbox(i)) params.push_back(std::get<OFX::BooleanParam*>(_params[i]));
	}
	return params;
}

// The removable points (see pointUpdateEnabled). onlyParam >= 0: only for that checkbox.
void GMICEffect::pointsUpdateEnabled(int onlyParam)
{
	const std::optional<bool> draft = draftModeValue();
	if (!draft) return;
	for (int i = 1; i < _gd.nofParams; i++) {
		if (isPointCheckbox(i) && (onlyParam < 0 || i == onlyParam)) pointUpdateEnabled(i, *draft);
	}
}

// The parameters that only the filter's preview command uses (G'MIC's split preview, issue #184,
// Parameter::draftModeOnly) are enabled only when Preview/Draft Mode is on (and mayBeEnabled).
// Their values are passed to G'MIC either way, so renders don't depend on whether they are
// enabled. Updated when the instance is created and when Preview/Draft Mode changes, from its
// value at that time: an animated Preview/Draft Mode, or one driven by an expression, doesn't
// update them when the time or the expression's inputs change.
void GMICEffect::draftModeUpdateEnabled()
{
	const std::optional<bool> draft = draftModeValue();
	if (!draft) return;
	for (int i = 1; i < _gd.nofParams; i++) {
		if (!_gd.param[i].draftModeOnly) continue;
		if (isPointCheckbox(i + 1)) { // a removable point: also its checkbox
			pointUpdateEnabled(i + 1, *draft);
			continue;
		}
		const bool enabled = mayBeEnabled(i, *draft);
		// (markSplitPreviewParams: a choice or a point)
		if (OFX::Param* const param = paramBase(_params[i])) {
			hostTry([param, enabled] { param->setEnabled(enabled); });
		}
	}
}

// Size Prediction Limit (issue #228) is enabled only where there is a prediction: Resize Mode
// Dynamic, on a host with multi-resolution (pluginKeepsResultSize). Updated when the instance is
// created and when Resize Mode changes (it isn't animated).
void GMICEffect::predictionLimitUpdateEnabled()
{
	const std::optional<int> mode = hostQuery([this] { return _resizeMode->getValue(); });
	if (!mode) return;
	const bool enabled = pluginKeepsResultSize() && *mode == kResizeModeDynamic;
	hostTry([this, enabled] { _predictionLimit->setEnabled(enabled); });
}

// A G'MIC button() (issue #174) is a push button, as in G'MIC-Qt, where it gives 1 to the next run
// only (ButtonParameter.cpp: the value is cleared once a run has it, MainWindow.cpp). That run is
// the preview that a click triggers: Apply follows it, so it gets 0, and what a button does
// reaches the result through the values that the preview's status sets (Mandelbrot's zoom
// buttons write new coordinates, Randomize Seed a new seed). Here, renders always give 0 for a
// button; pressing it runs the filter's preview command once, with 1 for it and the other values
// at the time of the press, on the input images at that time scaled down to G'MIC-Qt's preview
// size, and sets the parameter values that the run's status gives, as G'MIC-Qt's preview does
// (pluginRunStatus). These changes are one undo step (an edit block named after the button), set
// at the time of the press on animated parameters; a parameter whose G'MIC argument stays the
// same is not set. The run's image is discarded: a button whose filter sets no status does
// nothing. From the instance changed action, the only place besides interacts where an effect may
// set its parameters; the host's GUI waits for the run, which the user can cancel.
// The same run follows each user edit of a statusOnEdit filter's parameters or of its inputs (no
// button, issues #173 and #304, see changedClip and endChanged), as G'MIC-Qt's preview, or its
// "GUI dynamism" run when the preview is off, after each change: it sets the values that the
// status gives, without an undo step of their own (an undo of the user's edit is a user edit,
// which runs the status again), and, on Natron, the visibilities (applyStatusVisibility). Its
// errors are logged only, as the render reports them.
void GMICEffect::runStatus(double time, std::optional<int> button, bool randomized)
{
	const bool press = button.has_value();
	const std::string what = press ? _gd.param[*button].displayName : std::string("status after an edit");
	// one run at a time: the host may process its events while the run goes on (Natron's progress
	// panel does, so that its Cancel works), and so call the instance changed action again. A press
	// or an edit then runs after this run (see endChanged), as G'MIC-Qt keeps a clicked button at 1
	// until its next preview.
	if (_statusRunning) {
		if (press) _pressesPending.emplace_back(*button, time);
		return;
	}
	struct StatusRunning {
		bool& running;
		explicit StatusRunning(bool& r) : running(r) { running = true; }
		~StatusRunning() { running = false; }
		StatusRunning(const StatusRunning&) = delete;
		StatusRunning& operator=(const StatusRunning&) = delete;
	} statusRunning(_statusRunning);
	if (pluginPassesSourceThrough(_gd)) return;
	if (!press && !_inputs[0]->isConnected()) return; // (nothing to log for every edit)
	SequenceData sd(_gd.nofParams);
	GmicInputs inputs;
	const InputsResult fetched = fetchInputs(time, sd, inputs);
	if (fetched.status != InputsStatus::kOk) {
		gmicLog("openfx-gmic: %s: %s: %s\n", _gd.pluginInfo.name.c_str(), what.c_str(), fetched.message.c_str());
		// a press: a warning, so that the button doesn't just look broken (no Source, or no image
		// from the host in the instance changed action)
		if (press) sendMessage(OFX::Message::eMessageWarning, "", what + ": nothing done. " + fetched.message);
		return;
	}
	// (the host's: 1 in Natron, which gives full-resolution images outside renders)
	OfxPointD renderScale = { 1., 1. };
	{
		const OFX::PropertySet& props = inputs.images[0]->getPropertySet();
		const std::optional<double> sx = hostQuery([&props] { return props.propGetDouble(kOfxImageEffectPropRenderScale, 0); });
		const std::optional<double> sy = hostQuery([&props] { return props.propGetDouble(kOfxImageEffectPropRenderScale, 1); });
		if (sx && sy && *sx > 0. && *sy > 0.) renderScale = { *sx, *sy };
	}
	// (at the time the filter runs at, as in render: a sequence generator's Input Frame)
	const double runT = sd.time;
	fetchParamValues(sd, inputs.firstRect, inputs.firstPAR, runT, renderScale);
	const SequenceData atPress = sd; // the values when the run started
	if (press) sd.floatValue[*button][0] = 1.f;
	sd.randomized = randomized; // (_randomized, see SequenceData::randomized)
	const GmicStatusRun run = pluginRunStatus(sd, _gd, _gmic.persistent(), *this, press);
	if (run.cancelled) {
		_pressesPending.clear(); // (the user's Cancel also drops the presses made during the run)
		return;
	}
	if (run.timedOut) return; // (after an edit, logged: the parameters keep their values)
	if (!run.error.empty()) {
		// (pluginRunStatus logs it)
		if (press) sendMessage(OFX::Message::eMessageError, "", what + ": " + run.error);
		return;
	}
	if (press && !run.warning.empty()) {
		sendMessage(OFX::Message::eMessageWarning, "", what + ": " + run.warning);
	}
	// a press: one undo step, begun at the first change only; best-effort: without an undo block if
	// the host refuses it. An edit: none (see above)
	EditBlock editBlock(*this, what, press, EditBlock::eBeginOnChange, EditBlock::eHostErrorsIgnore);
	// the values now: the user may have changed some during the run (the host processes its events
	// while the run's progress shows), and these changes win over the status
	SequenceData now(_gd.nofParams);
	if (!run.changed.empty()) {
		now = atPress;
		fetchParamValues(now, inputs.firstRect, inputs.firstPAR, runT, renderScale);
	}
	for (const int i : run.changed) {
		if (now.textValue[i] != atPress.textValue[i] ||
			now.floatValue[i] != atPress.floatValue[i]) {
			continue;
		}
		editBlock.open();
		// a value that the host refuses doesn't keep the others from being set
		const auto exact = run.exact.find(i);
		const std::optional<double> exactValue = (exact != run.exact.end()) ? std::optional<double>(exact->second) : std::nullopt;
		hostTry([&] { setParamValue(i, sd, inputs, renderScale, runT, exactValue); });
	}
	applyStatusVisibility(run.visibility);
}

// Shows, hides, enables or disables the parameters as a status says (GmicStatusRun::visibility,
// issue #173), as G'MIC-Qt's AbstractParameter::setVisibilityState(): hidden is secret, disabled
// is shown and disabled, visible is shown and enabled (and, for the parameters of the preview
// command only, Preview/Draft Mode on: see mayBeEnabled). Natron only (statusVisibilityOnHost), as
// declared (describedDisplayStatus): other hosts keep every parameter shown. A flag is set only
// if it changes. Natron saves both flags in projects, and restores them (Node::loadKnob).
void GMICEffect::applyStatusVisibility(const std::vector<std::pair<int, DisplayStatus>>& visibility)
{
	if (visibility.empty() || !statusVisibilityOnHost()) return;
	const bool draft = draftModeValue().value_or(true);
	for (const auto& [i, status] : visibility) {
		_statusDisplay[i] = status;
		OFX::Param* const param = paramBase(_params[i]);
		if (!param) continue;
		const bool secret = status == DisplayStatus::Hidden;
		if (hostQuery([param] { return param->getIsSecret(); }) != secret) {
			hostTry([param, secret] { param->setIsSecret(secret); });
		}
		if (secret) continue; // (as G'MIC-Qt: a hidden parameter keeps its enabled state)
		const bool enabled = mayBeEnabled(i, draft);
		if (hostQuery([param] { return param->getIsEnable(); }) != enabled) {
			hostTry([param, enabled] { param->setEnabled(enabled); });
		}
	}
}

// The options of the Fave parameter (issue #185): on a host that can change them (Natron's dynamic
// choices), the filter's faves in G'MIC-Qt's faves file now, read when the instance is created, so
// that faves added in G'MIC-Qt since the plug-in was loaded appear without a restart; elsewhere
// the faves when the plug-in was loaded (declared in describeInContext). Hidden when there is
// none.
void GMICEffect::favesUpdateOptions()
{
	if (!OFX::getImageEffectHostDescription()->supportsDynamicChoices) return;
	std::vector<Fave> faves = pluginReadFaves(_gd);
	std::vector<std::string> options{ kFaveNone };
	for (const Fave& fave : faves) {
		options.push_back(fave.name);
	}
	// (the options stay the declared ones, and _faves with them, if the host refuses them)
	if (!hostTry([this, &options] { _fave->resetOptions(options); })) return;
	_faves = std::move(faves);
	const bool secret = _faves.empty();
	hostTry([this, secret] { _fave->setIsSecret(secret); });
}

// The fave picked in the Fave parameter, if any (issue #185): as G'MIC-Qt, the parameters get its
// values (pluginApplyFave), at time if they are animated, the points within Source (the project's
// frame without a Source), and, on Natron, its visibilities; then the choice goes back to its
// first option. The values that change are one undo step (an edit block named after the fave);
// the reset of the choice is none. A statusOnEdit filter then runs its status (see endChanged), as
// G'MIC-Qt's preview after a fave is picked. From the instance changed action only.
void GMICEffect::applyFave(double time)
{
	const std::optional<int> picked = hostQuery([this] { return _fave->getValue(); });
	if (!picked || *picked <= 0) return;
	hostTry([this] { _fave->setValue(0); }); // (a plug-in edit: see changedParam)
	if (static_cast<size_t>(*picked) > _faves.size()) return;
	const Fave& fave = _faves[static_cast<size_t>(*picked) - 1];
	// the option that the user saw: nothing if the host's options are not those of _faves
	std::string label;
	if (!hostTry([this, &picked, &label] { _fave->getOption(*picked, label); }) || label != fave.name) {
		gmicLog("openfx-gmic: %s: the Fave option \"%s\" is not the fave \"%s\": nothing done\n", _gd.pluginInfo.name.c_str(),
		        label.c_str(), fave.name.c_str());
		return;
	}
	// (at the time the filter runs at, as in a render: a sequence generator's Input Frame, whose
	// parameters and Source it reads)
	time = runTime(time);
	const GmicInputs frame = pointsFrame(time);
	const OfxPointD renderScale = { 1., 1. };
	SequenceData sd(_gd.nofParams);
	fetchParamValues(sd, frame.firstRect, frame.firstPAR, time, renderScale);
	const GmicStatusRun run = pluginApplyFave(fave, _gd, sd);
	// one undo step, begun at the first change only; best-effort: without an undo block if the host
	// refuses it
	EditBlock editBlock(*this, "Fave " + fave.name, EditBlock::eBeginOnChange, EditBlock::eHostErrorsIgnore);
	for (const int i : run.changed) {
		editBlock.open();
		// a value that the host refuses doesn't keep the others from being set
		const auto exact = run.exact.find(i);
		const std::optional<double> exactValue = (exact != run.exact.end()) ? std::optional<double>(exact->second) : std::nullopt;
		hostTry([&] { setParamValue(i, sd, frame, renderScale, time, exactValue); });
	}
	applyStatusVisibility(run.visibility);
	// _persistent emptied, as when G'MIC-Qt selects a fave (FiltersPresenter::setCurrentFilter()),
	// after the fave's values: a render that started before them can't keep its state
	_gmic.persistent()->clear();
	if (_gd.statusOnEdit) {
		statusPendingAt(time);
	}
}

// The rectangle that points are relative to at time (a run time, see pointsImage), as in a render
// (fetchInputs): pointsImage (Source's, else the project's frame; an empty one if the host gives
// neither) at render scale 1 (firstRect and firstPAR; no images)
GmicInputs GMICEffect::pointsFrame(double time) const
{
	const PointsImage image = pointsImage(time).value_or(PointsImage{ OfxRectD{}, 1. });
	GmicInputs frame;
	frame.firstPAR = (image.par > 0.) ? image.par : 1.;
	frame.firstRect = toPixelEnclosing(image.rect, { 1., 1. }, frame.firstPAR);
	return frame;
}

// The Randomize button pressed (kRandomizeParam): as G'MIC-Qt's randomize button, the filter's
// "~" parameters get random values (pluginRandomize), set at the time the filter runs at (a
// sequence generator's Input Frame, see runTime) as a user's edit sets them (at that time if they
// are animated, see setValueOrKey), the points within Source (the project's frame without a
// Source). The values that change are one undo step (an edit block); a statusOnEdit
// filter then runs its status (see endChanged), as G'MIC-Qt's preview after a randomize. From the
// instance changed action only.
void GMICEffect::randomize(double time)
{
	time = runTime(time);
	const GmicInputs frame = pointsFrame(time);
	const OfxPointD renderScale = { 1., 1. };
	SequenceData sd(_gd.nofParams);
	fetchParamValues(sd, frame.firstRect, frame.firstPAR, time, renderScale);
	const std::vector<int> changed = pluginRandomize(_gd, sd);
	EditBlock editBlock(*this, "Randomize", EditBlock::eBeginOnChange, EditBlock::eHostErrorsIgnore);
	for (const int i : changed) {
		editBlock.open();
		// a value that the host refuses doesn't keep the others from being set
		hostTry([&] { setParamValue(i, sd, frame, renderScale, time); });
	}
	if (_gd.statusOnEdit) {
		statusPendingAt(time, true);
	}
}

// the value of a parameter that may be animated: at time if it has keys, else its only value
template <class P, class... V>
void setValueOrKey(P* param, double time, const V&... value)
{
	const std::optional<unsigned int> keys = hostQuery([param] { return param->getNumKeys(); });
	if (keys && *keys > 0) {
		param->setValueAtTime(time, value...);
	} else {
		param->setValue(value...);
	}
}

// Sets parameter i to its value in sd, at time (see setValueOrKey): the inverse of
// fetchParamValues, points relative to in.firstRect at renderScale. Push buttons have no value.
void GMICEffect::setParamValue(int i, const SequenceData& sd, const GmicInputs& in, const OfxPointD& renderScale, double time,
	std::optional<double> exact)
{
	const Parameter& param = _gd.param[i];
	const float* const value = sd.floatValue[i].data();
	switch (param.paramType) {
	case ParamType::Float: // (exact: the status's number, which sd only has as a float)
		setValueOrKey(std::get<OFX::DoubleParam*>(_params[i]), time, exact.value_or(static_cast<double>(value[0])));
		break;
	case ParamType::Int:
		setValueOrKey(std::get<OFX::IntParam*>(_params[i]), time, static_cast<int>(value[0]));
		break;
	case ParamType::Select:
		setValueOrKey(std::get<OFX::ChoiceParam*>(_params[i]), time, static_cast<int>(value[0]));
		break;
	case ParamType::Bool:
		setValueOrKey(std::get<OFX::BooleanParam*>(_params[i]), time, value[0] != 0.f);
		break;
	case ParamType::Color:
		if (colorHasAlpha(param)) {
			setValueOrKey(std::get<OFX::RGBAParam*>(_params[i]), time, static_cast<double>(value[0]), static_cast<double>(value[1]),
				static_cast<double>(value[2]), static_cast<double>(value[3]));
		} else {
			setValueOrKey(std::get<OFX::RGBParam*>(_params[i]), time, static_cast<double>(value[0]), static_cast<double>(value[1]),
				static_cast<double>(value[2]));
		}
		break;
	case ParamType::Point: {
		// percent of Source to canonical coordinates (see fetchParamValues)
		const OfxPointD p = pointFromPercent({ value[0], value[1] }, in.firstRect, in.firstPAR, renderScale);
		setValueOrKey(std::get<OFX::Double2DParam*>(_params[i]), time, p.x, p.y);
	} break;
	case ParamType::Text: {
		OFX::StringParam* const text = std::get<OFX::StringParam*>(_params[i]);
		setValueOrKey(text, time, sd.textValue[i]);
	} break;
	default:
		break;
	}
}

// the image is the RGBA float or byte image that the plug-in declares
void checkImageFormat(const OFX::Image& image)
{
	if (image.getPixelComponents() != OFX::ePixelComponentRGBA ||
		(image.getPixelDepth() != OFX::eBitDepthUByte && image.getPixelDepth() != OFX::eBitDepthFloat)) {
		OFX::throwSuiteStatusException(kOfxStatErrImageFormat);
	}
}

// The values of a G'MIC run at time (their defaults: fetchParamValues sets the parameters' own),
// and its input images, as in render: the layer inputs up to the first one that is missing, at
// their layer times, converted to float planar buffers (in.buffers, which sd.inWorld points to) and
// unpremultiplied. kNoSource: no Source image; kNoLayer: no image for a layer at another frame
// (unless the host aborted the render), which the render must not drop; with a message.
InputsResult GMICEffect::fetchInputs(double time, SequenceData& sd, GmicInputs& in) const
{
	const float scale = kGmicValueScale;
	for (int i = 0; i < _gd.nofParams; i++) {
		sd.textValue[i] = _gd.param[i].text;
		std::copy(_gd.param[i].defaultValue, _gd.param[i].defaultValue + 4, sd.floatValue[i].begin());
	}
	// (a sequence generator's inputs at its Input Frame)
	setFrameTimes(sd, time);
	const double runT = sd.time;

	const LayerTimes layerTimes = layerTimesAt(runT);
	const int nofInputs = layerTimes.nofInputs; // (only Source with Inputs at Active)
	in.images.clear();
	in.images.resize((size_t)nofInputs);
	in.buffers.clear();
	in.buffers.resize((size_t)nofInputs);
	in.firstPremultiplied = false;
	for (int i = 0; i < nofInputs; i++) {
		// layer times: the input may be another frame, of its clip or of Source (see
		// getFramesNeeded). Point parameters stay relative to Source at the render time.
		const int c = layerTimes.clipIndex(i);
		OFX::Clip* clip = _inputs[c];
		const std::string& clipName = inputName(c);
		const double inTime = inputTime(layerTimes, i, runT);
		sd.inputConnected[i] = false;
		const bool connected = clip->isConnected();
		if (connected) {
			sd.inputConnected[i] = true;
			in.images[i].reset(clip->fetchImage(inTime));
		}
		if (!in.images[i] && connected && layerTimes.offset[i] != 0 && !abort()) {
			// No image for a layer at another frame (within the clip's frame range): fail rather
			// than drop it and the following layers (as for an unconnected layer, the stack stops
			// at the first missing one), or skip it and shift the next frames into its place:
			// the filters that use frames depend on their order.
			char msg[512];
			snprintf(msg, sizeof(msg), "%s: no image from %s at frame %g", inputName(i).c_str(), clipName.c_str(), inTime);
			return { InputsStatus::kNoLayer, msg };
		}
		if (!in.images[i]) {
			sd.inputConnected[i] = false;
			if (i == 0) {
				char msg[512];
				snprintf(msg, sizeof(msg), "No image from %s at frame %g", clipName.c_str(), inTime);
				return { InputsStatus::kNoSource, msg };
			}
			sd.inWorld[i].data = nullptr;
			break;
		}
		const OFX::Image& img = *in.images[i];
		checkImageFormat(img);
		const OfxRectI srcRect = img.getBounds();
		if (i == 0 && srcRect.x2 > srcRect.x1 && srcRect.y2 > srcRect.y1) {
			in.firstRect = srcRect; // not an empty rectangle (point conversion divides by its size)
			in.firstPAR = img.getPixelAspectRatio();
		}
		World& w = sd.inWorld[i];
		w.name = clipName;
		w.opaque = clipIsOpaque(*clip);
		w.origin_x = srcRect.x1;
		w.origin_y = srcRect.y1;
		w.width = srcRect.x2 - srcRect.x1;
		w.height = srcRect.y2 - srcRect.y1;
		std::vector<float>& buffer = in.buffers[i];
		buffer.resize((size_t)w.width * (size_t)w.height * 4);
		w.data = buffer.data();
		if (img.getPixelDepth() == OFX::eBitDepthUByte) {
			convertToPlanar<unsigned char>(img, buffer.data(), kInvMaxChan8 * scale);
		} else {
			convertToPlanar<float>(img, buffer.data(), scale);
		}
		// G'MIC works on straight colours: unpremultiply premultiplied inputs (the converted buffer
		// is float planar for both 8-bit and float images, so this also covers 8-bit inputs)
		if (img.getPreMultiplication() == OFX::eImagePreMultiplied) {
			if (i == 0) in.firstPremultiplied = true;
			unpremultiplyPlanar(buffer.data(), w.width, w.height, scale);
		}
	}
	if (!(in.firstPAR > 0.)) in.firstPAR = 1.;
	// (issue #292) a layer at the render time instead of another frame: say so on the node
	for (int i = 0; i < nofInputs && sd.inputConnected[i]; i++) {
		if (layerTimes.offsetIgnored[i]) {
			sd.hostWarning = kNoTemporalAccessLayersWarning;
			break;
		}
	}
	return {};
}

// the process code that the host sees
void GMICEffect::render(const OFX::RenderArguments& args)
{
	refuseRenderScale(args.renderScale);
	// the render window is not used: tiles are not supported, and the whole output image is rendered
	const double time = args.time;
	const std::unique_ptr<OFX::Image> outputImg(_output->fetchImage(time));
	if (!outputImg) {
		failUnlessAborted();
		return;
	}
	checkImageFormat(*outputImg);
	// a filter with no command, for hosts that render an identity anyway: Source as it is, without
	// G'MIC (nor the unpremultiplication and conversion for it)
	if (pluginPassesSourceThrough(_gd)) {
		const std::unique_ptr<OFX::Image> sourceImg(_inputs[0]->isConnected() ? _inputs[0]->fetchImage(time) : nullptr);
		if (!sourceImg) {
			failUnlessAborted();
			return;
		}
		checkImageFormat(*sourceImg);
		copyImage(*sourceImg, *outputImg);
		clearPersistentMessage();
		return;
	}
	// a sequence generator on a host without temporal clip access (issue #292): it can't get Source
	// at its Input Frame, the render fails, with an error on the node (on a host without persistent
	// messages, in the log, since a modal message would interrupt every render, as showRenderWarning)
	if (cantRenderOnHost()) {
		if (setPersistentMessage(OFX::Message::eMessageError, "", kNoTemporalAccessSequenceError) == OFX::Message::eMessageReplyFailed) {
			gmicLog("openfx-gmic: %s: at frame %g: error (the host shows no persistent message): %s\n",
				_gd.pluginInfo.name.c_str(), time, kNoTemporalAccessSequenceError);
		}
		OFX::throwSuiteStatusException(kOfxStatFailed);
	}
	// a sequence generator's frame outside its sequence (issue #293): transparent black, without
	// its inputs
	if (outsideSequence(time)) {
		clearImage(*outputImg);
		clearPersistentMessage();
		return;
	}
	const OfxRectI dstRect = outputImg->getBounds();
	const float scale = kGmicValueScale;

	// the values of this render (their defaults for the parameters without a value), and the input
	// image(s); the parameters are fetched afterwards, since point parameters are relative to the
	// first input's rectangle (the image G'MIC processes), not the output's (their defaults are
	// moved within Source when it is connected, see pointsMoveToSource)
	SequenceData sd(_gd.nofParams);
	GmicInputs inputs;
	inputs.firstRect = dstRect;
	inputs.firstPAR = outputImg->getPixelAspectRatio();
	const InputsResult fetched = fetchInputs(time, sd, inputs);
	switch (fetched.status) {
	case InputsStatus::kOk:
		break;
	case InputsStatus::kNoLayer:
		showRenderError(*this, fetched.message);
		OFX::throwSuiteStatusException(kOfxStatFailed);
		break;
	case InputsStatus::kNoSource:
		// the render fails: say why, unless the host aborted it
		if (!abort()) {
			showRenderError(*this, fetched.message);
		}
		failUnlessAborted();
		return;
	}
	fetchParamValues(sd, inputs.firstRect, inputs.firstPAR, sd.time, args.renderScale);

	World& out = sd.outWorld;
	out.origin_x = dstRect.x1;
	out.origin_y = dstRect.y1;
	out.width = dstRect.x2 - dstRect.x1;
	out.height = dstRect.y2 - dstRect.y1;
	std::vector<float> outBuffer((size_t)out.width * (size_t)out.height * 4);
	out.data = outBuffer.data();

	sd.outputOpaque = outputImg->getPreMultiplication() == OFX::eImageOpaque;
	// here we call the actual processing function of the plugin! If G'MIC failed, the output
	// buffer holds no valid image: fail the render instead of converting garbage
	if (!pluginProcess(sd, _gd, _gmic, *this)) {
		OFX::throwSuiteStatusException(kOfxStatFailed);
	}

	// the G'MIC result has straight colours, converted here before the conversion to the output depth
	if (inputs.firstPremultiplied && !sd.resultHasAlpha) {
		// no alpha in the result: keep the look of the input composited over black (see
		// multiplyByInputAlphaPlanar)
		multiplyByInputAlphaPlanar(out, sd.inWorld[0], scale);
	}
	// premultiply if the output image is premultiplied: the host's value, normally the one
	// declared in getClipPreferences. An opaque output (see getClipPreferences) has an alpha of 1.
	const OFX::PreMultiplicationEnum outputPremult = outputImg->getPreMultiplication();
	if (outputPremult == OFX::eImagePreMultiplied) {
		premultiplyPlanar(outBuffer.data(), out.width, out.height, scale);
	} else if (outputPremult == OFX::eImageOpaque) {
		// (also where the result doesn't cover the output; a result's alpha has a warning, see
		// pluginProcess)
		const size_t plane = (size_t)out.width * (size_t)out.height;
		std::fill(outBuffer.begin() + (std::ptrdiff_t)(3 * plane), outBuffer.end(), scale);
	}

	// the values that the conversion replaces (resultToPixel): those of G'MIC's result after the
	// alpha steps above, in the log, where the render test counts them (the output no longer shows
	// a filter that gives NaN)
	const size_t nonFinite = static_cast<size_t>(std::count_if(outBuffer.begin(), outBuffer.end(),
		[](float v) { return !std::isfinite(v); }));
	if (nonFinite > 0) {
		gmicLog("openfx-gmic: %s: at frame %g: %zu values of the result (alpha applied) are NaN or infinite\n",
			_gd.pluginInfo.name.c_str(), time, nonFinite);
	}
	if (outputImg->getPixelDepth() == OFX::eBitDepthUByte) {
		convertFromPlanar<unsigned char>(outBuffer.data(), *outputImg, 1.f / scale);
	} else {
		convertFromPlanar<float>(outBuffer.data(), *outputImg, 1.f / scale);
	}
}

// ---------------------------------------------------------------------------------------------
// Point handles (issue #176)

#ifndef OFX_GMIC_COMMERCIAL
// The point handles: SupportExt's OFX::PointsInteract (GPL: COMMERCIAL builds keep the host's own
// handles), one per point parameter, drawn and picked as G'MIC-Qt's keypoints (pointStyle): a disk
// in the colour, opacity and radius that point() gives it (pointHandleArgs in gmic_parser.cpp), with
// G'MIC-Qt's halo, or, with its centre outside Source, at the nearest point of Source with a dotted
// edge. A point sets its value at each pen motion, so the host renders while it moves, as G'MIC-Qt
// refreshes its preview during a drag (when the filter is fast enough: G'MIC 4.1.0's point() has no
// _burst argument any more, which chose between this and a render at pen-up). A point is shown
// when its parameter is enabled and visible (pointUpdateEnabled), and when it is in use
// (GMICEffect::pointIsOn), for the hosts that don't follow the enabled state at run time.
class GMICPointsInteract final : public OFX::PointsInteract
{
public:
	// (the Support library only makes it for the effects of the factories that register it,
	// GMICEffect: dynamic_cast throws std::bad_cast otherwise)
	GMICPointsInteract(OfxInteractHandle handle, OFX::ImageEffect* effect)
		: GMICPointsInteract(handle, dynamic_cast<GMICEffect&>(*effect))
	{
	}

private:
	GMICPointsInteract(OfxInteractHandle handle, GMICEffect& effect)
		: OFX::PointsInteract(handle, &effect, points(effect.globalData()))
		, _effect(effect)
		, _param(pointIndices(effect.globalData()))
	{
		// redrawn when the checkboxes or Preview/Draft Mode change, which isPointShown reads (the base
		// class slaves the points), and when a sequence generator's Input Frame changes (runTime)
		for (OFX::Param* p : effect.pointIsOnParams()) addParamToSlaveTo(p);
		if (effect._inputFrame) addParamToSlaveTo(effect._inputFrame);
	}

	// the index in GlobalData::param of each point, in the order of points()
	static std::vector<int> pointIndices(const GlobalData& gd);
	static std::vector<OFX::PointsInteractPoint> points(const GlobalData& gd);
	bool isPointShown(int i, double time) const override;
	double pointTime(int i, double time) const override;
	OFX::PointsInteractStyle pointStyle(int i, double time, const OfxPointD& pixelScale) const override;
	void setPointValue(int i, double time, const OfxPointD& p, bool firstChange, bool dragEnd) override;

	// the canonical rectangle of the image the points are relative to at time (a run time, see
	// pointTime), none if unknown
	std::optional<OfxRectD> pointsRect(double time) const
	{
		const std::optional<GMICEffect::PointsImage> image = _effect.pointsImage(time);
		return image ? std::optional<OfxRectD>(image->rect) : std::nullopt;
	}

	GMICEffect& _effect;
	const std::vector<int> _param;
};

std::vector<int> GMICPointsInteract::pointIndices(const GlobalData& gd)
{
	std::vector<int> indices;
	for (int i = 0; i < gd.nofParams; i++) {
		if (gd.param[i].paramType == ParamType::Point) indices.push_back(i);
	}
	return indices;
}

std::vector<OFX::PointsInteractPoint> GMICPointsInteract::points(const GlobalData& gd)
{
	std::vector<OFX::PointsInteractPoint> points;
	for (const int i : pointIndices(gd)) {
		const PointHandle& h = gd.param[i].pointHandle;
		OFX::PointsInteractPoint p(gd.param[i].paramName);
		p.colour = { h.color[0] / 255., h.color[1] / 255., h.color[2] / 255. };
		p.updateWhileDragging = true;
		points.push_back(p);
	}
	return points;
}

// The points are shown, drawn and set at the time the filter reads them, runTime(time): a
// sequence generator's Input Frame (an animated point is drawn at its value there, and a drag sets
// its key there), else the viewer's time.
bool GMICPointsInteract::isPointShown(int i, double time) const
{
	return _effect.pointIsOn(_param[i], _effect.runTime(time));
}

double GMICPointsInteract::pointTime(int /*i*/, double time) const
{
	return _effect.runTime(time);
}

static_assert(gmic_ofx::kPointHandleMaxRadius == OFX::kPointsInteractMaxRadius, "G'MIC-Qt's and SupportExt's largest radius");

// G'MIC-Qt's keypoint (see pointHandleStyle): its opacity, kept while dragged with a negative _A,
// and its radius; drawn and picked within the image the filter gets at the run time
// (GMICEffect::pointsImage: Source, else the project's frame), at its nearest point of the image
// with a dotted edge if outside (drawInside, as G'MIC-Qt's keypointToVisiblePointInWidget)
OFX::PointsInteractStyle GMICPointsInteract::pointStyle(int i, double time, const OfxPointD& pixelScale) const
{
	const PointHandle& handle = _effect.globalData().param[_param[i]].pointHandle;
	// (time is the viewer's time, as for isPointShown)
	const std::optional<OfxRectD> image = pointsRect(_effect.runTime(time));
	const gmic_ofx::PointHandleStyle h = gmic_ofx::pointHandleStyle(handle, image, pixelScale);
	OFX::PointsInteractStyle s;
	s.styled = true;
	s.opacity = h.opacity;
	s.keepOpacityWhileDragged = h.keepOpacityWhileDragged;
	s.radius = h.radius;
	if (image) s.drawInside = *image;
	return s;
}

// An edit block for every change, opened and closed here, so that the plug-in's bookkeeping
// (pointChangedByUser: the hidden kPointsFromSourceParam) is in the same undo step as the value: at
// the first change of the drag, and at its end (a click, which moves the point to it, is both). A
// drag is never a reset: a point dropped on its project default stays there (no move within
// Source). The value stays within -200%..300% of the image the filter gets (GMICEffect::pointsImage),
// as G'MIC-Qt's drag gives it (pointHandleDragValue): beyond, the pen's motions give the value the
// point already has, which is not set again (SupportExt compares the pen's positions, not the
// values set).
void GMICPointsInteract::setPointValue(int i, double time, const OfxPointD& p, bool firstChange, bool dragEnd)
{
	// (time is pointTime() of the viewer's time: the run time, see isPointShown)
	OFX::Double2DParam* point = pointParam(i);
	const OfxPointD v = gmic_ofx::pointHandleDragValue(p, pointsRect(time));
	const std::optional<OfxPointD> current = hostQuery([point, time] { return point->getValueAtTime(time); });
	const bool changed = !current || !pointValueIs(*current, v.x, v.y);
	if (!changed && !firstChange && !dragEnd) return;
	OFX::ParamSet::EditBlock block(_effect, "Move point", true, OFX::ParamSet::EditBlock::eBeginNow,
		OFX::ParamSet::EditBlock::eHostErrorsIgnore);
	if (changed) {
		if (hostQuery([point] { return point->getNumKeys(); }).value_or(0) > 0) {
			point->setValueAtTime(time, v.x, v.y); // animated: a key at time
		} else {
			point->setValue(v.x, v.y);
		}
	}
	if (firstChange || dragEnd) _effect.pointChangedByUser(_param[i], time, false);
}
#endif // OFX_GMIC_COMMERCIAL

// whether the plug-in draws the point handles (GMICPointsInteract): not in COMMERCIAL builds, nor
// on hosts without overlays (ofxsSetOverlayInteractDescriptorV2 then registers nothing)
bool pluginDrawsPoints()
{
#ifdef OFX_GMIC_COMMERCIAL
	return false;
#else
	return OFX::getImageEffectHostDescription()->supportsOverlays;
#endif
}

// ---------------------------------------------------------------------------------------------
// The plug-ins

class GMICPluginFactory final : public OFX::PluginFactory
{
public:
	// oldId: the plug-in is the filter's under the identifier that an earlier G'MIC release gave it
	// (gmic_renamed_ids.txt), hidden from the host's menus
	GMICPluginFactory(int pluginIndex, OfxPluginEntryPoint* mainEntry, const std::string& oldId = std::string());

	void load() override;
	void unload() override;
	void describe(OFX::ImageEffectDescriptor& desc) override;
	void describeInContext(OFX::ImageEffectDescriptor& desc, OFX::ContextEnum context) override;
	OFX::ImageEffect* createInstance(OfxImageEffectHandle handle, OFX::ContextEnum context) override;
	const std::string& getID() const override { return _info.identifier; }
	const std::string& getUID() const override { return _uid; }
	unsigned int getMajorVersion() const override { return (unsigned int)_info.major_version; }
	unsigned int getMinorVersion() const override { return (unsigned int)_info.minor_version; }
	OfxPluginEntryPoint* getMainEntry() override { return _mainEntry; }

private:
	// the parameters, from kOfxActionLoad to kOfxActionUnload
	const GlobalData& globalData() const;

	const int _pluginIndex;
	PluginInfo _info;
	std::string _newId; // an old identifier's plug-in: the filter's identifier (else empty)
	std::string _uid; // the key of the Support library's plug-in map
	OfxPluginEntryPoint* const _mainEntry;
	std::unique_ptr<GlobalData> _globalData;
	bool _loaded = false; // counted in gLoadedPlugins
};

// The plug-ins of the binary between kOfxActionLoad and kOfxActionUnload: the host may unload the
// binary once the last one is unloaded (kOfxActionUnload is "the last action passed to the plug-in
// before the binary containing the plug-in is unloaded"; the others may still have instances)
static std::atomic<int> gLoadedPlugins{ 0 };

// info, with the identifier id if not empty (an old identifier, see GMICPluginFactory)
static PluginInfo withIdentifier(PluginInfo info, const std::string& id)
{
	if (!id.empty()) info.identifier = id;
	return info;
}

GMICPluginFactory::GMICPluginFactory(int pluginIndex, OfxPluginEntryPoint* mainEntry, const std::string& oldId)
	: _pluginIndex(pluginIndex)
	, _info(withIdentifier(getPluginInfo(pluginIndex), oldId))
	, _newId(oldId.empty() ? std::string() : getPluginInfo(pluginIndex).identifier)
	// the key of the Support library's plug-in map: any string unique to the plug-in
	, _uid(_info.identifier + "@" + std::to_string(_info.major_version) + "." + std::to_string(_info.minor_version))
	, _mainEntry(mainEntry)
{
}

void GMICPluginFactory::load()
{
	_globalData = pluginSetup(_pluginIndex, _info);
	if (!_loaded) {
		_loaded = true;
		++gLoadedPlugins;
	}
}

void GMICPluginFactory::unload()
{
	// the binary's last plug-in: wait for the runs that go on in its code
	if (_loaded) {
		_loaded = false;
		if (--gLoadedPlugins == 0) pluginJoinAbandonedRuns();
	}
	_globalData.reset();
}

const GlobalData& GMICPluginFactory::globalData() const
{
	if (!_globalData) {
		OFX::throwSuiteStatusException(kOfxStatFailed); // not loaded
	}
	return *_globalData;
}

// the plugin's description routine
void GMICPluginFactory::describe(OFX::ImageEffectDescriptor& desc)
{
	const GlobalData& gd = globalData();
	// We can render both fields in a fielded images in one hit if there is no animation
	// So set the flag that allows us to do this
	desc.setRenderTwiceAlways(false);
	// say we cannot support multiple pixel depths
	desc.setSupportsMultipleClipDepths(false);
	// nor multiple clip pixel aspect ratios (the default, set explicitly)
	desc.setSupportsMultipleClipPARs(false);
	// set the bit depths the plugin can handle
	desc.addSupportedBitDepth(OFX::eBitDepthFloat);
	desc.addSupportedBitDepth(OFX::eBitDepthUByte);

	// set some labels and the group it belongs to
	const PluginInfo& info = gd.pluginInfo;
	std::string description = info.description;
	if (!_newId.empty()) {
		// the identifier of an earlier G'MIC release: in old projects only (registered on the hosts
		// that hide it from their menus, kHostsHidingOldIds)
		desc.setIsObsolete(true);
		description = "The identifier " + _info.identifier + " that an earlier G'MIC version gave this filter, kept for the projects that use it: new nodes are " + _newId + ".\n\n" + description;
	}
	if (hostIsNatron()) {
		desc.setLabel(info.name);
		desc.setPluginGrouping(info.category);
		desc.setPluginDescription(description);
	} else {
		// workaround for bugs in the OpenFX plugin cache, e.g. in Nuke
		desc.setLabel(validateXMLString(info.name));
		desc.setPluginGrouping(validateXMLString(info.category));
		desc.setPluginDescription(validateXMLString(description));
	}

	// define the contexts we can be used in
	desc.addSupportedContext(OFX::eContextFilter);
	desc.addSupportedContext(OFX::eContextGeneral);

	desc.setRenderThreadSafety(OFX::eRenderInstanceSafe);
	desc.setSupportsTiles(false);
	desc.setHostFrameThreading(false);
	// (issue #175) inputs of any size and position, and an output with the result's own (Resize
	// Mode Dynamic): Natron refuses to connect inputs whose regions of definition differ, or don't
	// start at 0,0, to an effect without multi-resolution (checkCanConnectNoMultiRes)
	desc.setSupportsMultiResolution(true);

	// the parameters the clip preferences depend on, by name (they are defined in describeInContext).
	// Not with addClipPreferencesSlaveParam in describeInContext: hosts copy this descriptor's
	// properties into the in-context ones (HostSupport does), where it would list them twice.
	OFX::PropertySet& props = desc.getPropertySet();
	props.propSetString(kOfxImageEffectPropClipPreferencesSlaveParam, kAnimateSeedParam, 0);
	props.propSetString(kOfxImageEffectPropClipPreferencesSlaveParam, kOutputLayerParam, 1);
	// and the values of the filter and of Ignore Alpha, Preview/Draft Mode, Global Random Seed
	// and Inputs, on which the result's alpha depends (an opaque output, see getClipPreferences)
	int slaves = 2;
	bool inputsListed = false;
	for (int i = 0; i < gd.nofParams; i++) {
		const Parameter& param = gd.param[i];
		switch (param.paramType) {
		case ParamType::Float:
		case ParamType::Int:
		case ParamType::Bool:
		case ParamType::Select:
		case ParamType::Color:
		case ParamType::Point:
		case ParamType::Text:
			// (listed above, or no effect on the result's channels)
			if (param.paramName == kAnimateSeedParam || param.paramName == kOutputLayerParam ||
				param.paramName == kResizeModeParam || param.paramName == kPredictionLimitParam ||
				param.paramName == kFaveParam || param.paramName == kReproducibleParam ||
				param.paramName == "Log Verbosity") break;
			inputsListed = inputsListed || param.paramName == kInputsParam;
			props.propSetString(kOfxImageEffectPropClipPreferencesSlaveParam, param.paramName, slaves++);
			break;
		default:
			break;
		}
	}
	if (hasLayerTimes(gd) && !inputsListed) {
		props.propSetString(kOfxImageEffectPropClipPreferencesSlaveParam, kInputsParam, slaves++);
	}

	if (hasLayerTimes(gd) || pluginIsSequence(gd)) {
		// layer times, and a sequence generator's Input Frame: inputs at other frames (getFramesNeeded)
		desc.setTemporalClipAccess(true);
	}

#ifndef OFX_GMIC_COMMERCIAL
	if (hasPoints(gd)) {
		// the point handles (see pluginDrawsPoints); desc owns the descriptor
		OFX::ofxsSetOverlayInteractDescriptorV2(desc, new OFX::PointsOverlayDescriptorV2<GMICPointsInteract>);
	}
#endif
}

// describe the plugin in context
void GMICPluginFactory::describeInContext(OFX::ImageEffectDescriptor& desc, OFX::ContextEnum /*context*/)
{
	const GlobalData& gd = globalData();
	const bool layerTimes = hasLayerTimes(gd);

	// define the single output clip in both contexts
	{
		OFX::ClipDescriptor* output = desc.defineClip(kOfxImageEffectOutputClipName);
		// set the component types we can handle on our output
		output->addSupportedComponent(OFX::ePixelComponentRGBA);
		// clip properties only (thread safety, frame threading, multi-resolution and multiple clip
		// PARs/depths are effect properties, set in describe())
		output->setSupportsTiles(false);
	}

	// the last parameter defined: a separator is a layout hint on it
	OFX::ParamDescriptor* previous = nullptr;
	// unused (always empty), kept so that the projects that saved it still load
	{
		OFX::CustomParamDescriptor* sequenceData = desc.defineCustomParam("SequenceData");
		sequenceData->setIsSecret(true);
		previous = sequenceData;
	}
	// the filter's G'MIC-Qt faves (issue #185, see GMICEffect::applyFave), at the top of the panel
	{
		OFX::ChoiceParamDescriptor* fave = desc.defineChoiceParam(kFaveParam);
		fave->setLabel("Fave");
		fave->setHint("The faves of this filter in G'MIC-Qt (gmic_qt_faves.json in G'MIC's folder): picking one sets the "
			"filter's parameters to its values. The choice itself is not saved.");
		fave->appendOption(kFaveNone);
		for (const Fave& f : gd.faves) {
			fave->appendOption(f.name);
		}
		fave->setDefault(0);
		fave->setAnimates(false);
		fave->setIsPersistent(false);
		fave->setEvaluateOnChange(false);
		// (the values that a pick sets are the undo step, see GMICEffect::applyFave)
		fave->setCanUndo(false);
		fave->setIsSecret(gd.faves.empty());
		previous = fave;
	}
	// the Randomize button (see GMICEffect::randomize), for a filter with "~" parameters
	if (std::any_of(gd.param.begin(), gd.param.end(), [](const Parameter& p) { return p.random; })) {
		OFX::PushButtonParamDescriptor* randomize = desc.definePushButtonParam(kRandomizeParam);
		randomize->setLabel("Randomize");
		randomize->setHint("Gives random values to the parameters that the filter lets G'MIC-Qt randomize, as G'MIC-Qt's "
			"randomize button: each one in its range, at the current frame (a sequence generator's Input Frame), as one "
			"undo step. The other parameters keep their values.");
		previous = randomize;
	}
	if (hasPoints(gd)) {
		OFX::StringParamDescriptor* points = desc.defineStringParam(kPointsFromSourceParam);
		points->setIsSecret(true);
		points->setIsPersistent(true);
		points->setAnimates(false);
		points->setEvaluateOnChange(false);
		points->setDefault("");
		previous = points;
	}

	OFX::GroupParamDescriptor* group = nullptr;
	for (int i = 0; i < gd.nofParams; i++) {
		const Parameter& param = gd.param[i];
		const std::string& name = param.paramName;
		OFX::ParamDescriptor* paramDesc = nullptr;
		switch (param.paramType) {
		case ParamType::Float: {
			OFX::DoubleParamDescriptor* p = desc.defineDoubleParam(name);
			if (param.flags > 0) p->setDoubleType(OFX::eDoubleTypeScale);
			p->setDefault(param.defaultValue[0]);
			p->setRange(param.minValue, param.maxValue);
			const float displayMax = param.displayMaxValue > param.minValue ? param.displayMaxValue : param.maxValue;
			p->setDisplayRange(param.minValue, displayMax);
			const FloatSliderSteps steps = floatSliderSteps(param.minValue, displayMax);
			p->setIncrement(steps.increment);
			p->setDigits(steps.digits);
			if (!param.animates) p->setAnimates(false);
			paramDesc = p;
		} break;
		case ParamType::Color:
			// Natron loads the RGB colour of the projects saved with the RGBA one (of plug-in versions
			// that declared all colours RGBA) and drops the alpha, which G'MIC never got
			if (colorHasAlpha(param)) {
				OFX::RGBAParamDescriptor* p = desc.defineRGBAParam(name);
				p->setDefault(param.defaultValue[0], param.defaultValue[1], param.defaultValue[2], param.defaultValue[3]);
				paramDesc = p;
			} else {
				OFX::RGBParamDescriptor* p = desc.defineRGBParam(name);
				p->setDefault(param.defaultValue[0], param.defaultValue[1], param.defaultValue[2]);
				paramDesc = p;
			}
			break;
		case ParamType::Text: {
			std::string txt = param.text;
			// as G'MIC-Qt, the parser already unescaped the defaults of text() and value(), and
			// file()/folder() defaults are taken as they are: decoding "\n" again would turn the
			// "\\n" of text("C:\\new") into a newline. Only labels (notes) need it.
			if (param.flags == kParamFlagsTextLabel) {
				gmic_ofx::strReplace(txt, "\\r", "\r");
				gmic_ofx::strReplace(txt, "\\n", "\n");
			}
			// force the param to be multiline if there are newlines in the default value
			int textType = param.flags;
			if ((textType == kParamFlagsTextSingleLine || textType == kParamFlagsTextValue) &&
				txt.find_first_of("\r\n") != std::string::npos) {
				textType = kParamFlagsTextMultiLine;
			}
			if (textType == kParamFlagsTextLabel) {
				txt = gmic_ofx::strTrim(gmic_ofx::strXmlToText(txt), " \t\r\n'\"");
			}
			OFX::StringParamDescriptor* p = desc.defineStringParam(name);
			if (textType != kParamFlagsTextFileIn) { // (filein has no default)
				p->setDefault(txt);
			}
			switch (textType) {
			case kParamFlagsTextSingleLine:
			case kParamFlagsTextValue: // (its own flags, for setStatusValues in gmic_plugin.cpp)
				p->setStringType(OFX::eStringTypeSingleLine);
				break;
			case kParamFlagsTextMultiLine:
				p->setStringType(OFX::eStringTypeMultiLine);
				break;
			case kParamFlagsTextFile:
			case kParamFlagsTextFileOut: // (its own flags, for ScratchFolders in gmic_plugin.cpp)
				p->setStringType(OFX::eStringTypeFilePath);
				p->setFilePathExists(false);
				break;
			case kParamFlagsTextFolder:
				p->setStringType(OFX::eStringTypeDirectoryPath);
				break;
			case kParamFlagsTextLabel:
				p->setStringType(OFX::eStringTypeLabel);
				p->setHint(txt); // for long labels
				break;
			case kParamFlagsTextFileIn:
				p->setStringType(OFX::eStringTypeFilePath);
				p->setFilePathExists(true);
				break;
			default:
				break;
			}
			paramDesc = p;
		} break;
		case ParamType::Int: {
			OFX::IntParamDescriptor* p = desc.defineIntParam(name);
			p->setDefault((int)param.defaultValue[0]);
			p->setRange((int)param.minValue, (int)param.maxValue);
			p->setDisplayRange((int)param.minValue, (int)param.maxValue);
			if (param.flags == 1) {
				p->setAnimates(false);
			}
			paramDesc = p;
		} break;
		case ParamType::Point: {
			// point parameter is in % (percent) in gmic: the default is normalised
			const OfxPointD n = pointNormalisedDefault(param);
			OFX::Double2DParamDescriptor* p = desc.defineDouble2DParam(name);
			p->setDefault(n.x, n.y);
			p->setDoubleType(OFX::eDoubleTypeXYAbsolute);
#ifdef OFX_GMIC_COMMERCIAL
			p->setDefaultCoordinateSystem(OFX::eCoordinatesNormalised);
#else
			// also records whether the host ignores it (see pointDenormaliseDefault)
			OFX::ofxsSetDefaultCoordinateSystemNormalised(*p);
#endif
			// DaVinci Resolve clamps a Double2D parameter without a range and a display range to
			// (-1, 1) (openfx-misc's README-hosts.txt). The range is the spec's default, which the
			// Support library already sets: written again, as SupportExt's points do, so that it
			// isn't lost with another Support version. The display range is SupportExt's.
			p->setRange(-DBL_MAX, -DBL_MAX, DBL_MAX, DBL_MAX);
			p->setDisplayRange(-kPointDisplayRange, -kPointDisplayRange, kPointDisplayRange, kPointDisplayRange);
			// the host's handle only where the plug-in draws none (pluginDrawsPoints). Elsewhere the
			// plug-in's coloured point wins over a native handle of the host (Natron reports one for
			// XYAbsolute points, NatronGitHub/Natron#1932): PointsInteract draws it, since it reads this
			// property on the instance, and Natron draws no handle of its own without it.
			p->setUseHostNativeOverlayHandle(!pluginDrawsPoints());
			paramDesc = p;
		} break;
		case ParamType::Button: {
			// (see GMICEffect::runStatus)
			OFX::PushButtonParamDescriptor* p = desc.definePushButtonParam(name);
			paramDesc = p;
		} break;
		case ParamType::Bool: {
			OFX::BooleanParamDescriptor* p = desc.defineBooleanParam(name);
			p->setDefault((int)param.defaultValue[0] != 0);
			p->setAnimates(false);
			paramDesc = p;
		} break;
		case ParamType::Select: {
			const std::vector<std::string> choices = gmic_ofx::strSplit(param.text, '|');
			OFX::ChoiceParamDescriptor* p = desc.defineChoiceParam(name);
			const int nofOptions = std::min((int)param.maxValue + 1, (int)choices.size());
			// the option's label, and its text as its name (Natron saves the name in projects,
			// kOfxParamPropChoiceEnum, an extension): the projects saved before the labels were
			// decoded keep their option
			const std::vector<std::string>& labels = param.optionLabels;
			for (int k = 0; k < nofOptions; k++) {
				p->appendOption(k < (int)labels.size() ? labels[k] : choices[k], "", choices[k]);
			}
			p->setDefault((int)std::min(param.maxValue, param.defaultValue[0]));
			p->setAnimates(false);
			paramDesc = p;
		} break;
		case ParamType::Separator:
#ifdef OFX_EXTENSIONS_NUKE
			if (previous) {
				previous->setLayoutHint(OFX::eLayoutHintDivider);
			}
#endif
			continue;
		case ParamType::Layer: {
			OFX::ClipDescriptor* clip = desc.defineClip(name);
			if (i > 0) {
				clip->setOptional(true);
			}
			clip->addSupportedComponent(OFX::ePixelComponentRGBA);
			clip->setSupportsTiles(false);
			if (layerTimes || pluginIsSequence(gd)) {
				// layer times, a sequence generator's Input Frame: frames other than the render time
				// (see getFramesNeeded)
				clip->setTemporalClipAccess(true);
			}
			previous = nullptr; // (a clip has no layout hint)
			continue;
		}
		case ParamType::TopicStart: {
			OFX::GroupParamDescriptor* p = desc.defineGroupParam(name);
			p->setOpen(param.flags <= 0);
			group = p;
			paramDesc = p;
		} break;
		case ParamType::TopicEnd:
			group = nullptr;
			continue;
		default:
			continue;
		}

		const DisplayStatus displayStatus = describedDisplayStatus(param);
		if (displayStatus == DisplayStatus::Disabled) {
			paramDesc->setEnabled(false);
		} else if (displayStatus == DisplayStatus::Hidden) {
			paramDesc->setIsSecret(true);
		}
		paramDesc->setScriptName(name);
		paramDesc->setLabel(param.displayName);
		if (!param.hint.empty()) {
			paramDesc->setHint(param.hint);
		}
		if (group && param.paramType != ParamType::TopicStart) {
			paramDesc->setParent(*group);
		}
		previous = paramDesc;
	}
}

OFX::ImageEffect* GMICPluginFactory::createInstance(OfxImageEffectHandle handle, OFX::ContextEnum /*context*/)
{
	// owned by the Support library, which deletes it on kOfxActionDestroyInstance
	return new GMICEffect(handle, globalData());
}

// The hosts that hide from their menus a plug-in that sets kOfxImageEffectPluginPropObsolete when
// another identifier supersedes it, by their kOfxPropName: the plug-in registers the old
// identifiers of the renamed filters (gmic_renamed_ids.txt) on these hosts only. Upstream OpenFX
// defines the property only for the other versions of the same identifier (the NatronGitHub/openfx
// fork extends it, https://github.com/AcademySoftwareFoundation/openfx/issues/221): another host may
// list each old identifier next to its filter, under the same name. Natron is also recognized by
// kNatronOfxHostIsNatron, since its preferences can give it another host's name.
constexpr const char* kHostsHidingOldIds[] = { "fr.inria.Natron" };

// Does the host hide the old identifiers (see kHostsHidingOldIds)? Set by OfxSetHost, which an
// OpenFX 1.5 host calls before OfxGetNumberOfPlugins; false on a host that doesn't call it (OpenFX
// 1.4), which is only known per plug-in, after the list of the plug-ins (OfxPlugin::setHost).
bool gHostHidesOldIds = false;

// Does the host "host" (OfxSetHost's) hide the old identifiers (see kHostsHidingOldIds)?
bool hidesOldIds(const OfxHost& host)
{
	if (!host.fetchSuite) return false;
	const auto* const props = static_cast<const OfxPropertySuiteV1*>(host.fetchSuite(host.host, kOfxPropertySuite, 1));
	if (!props) return false;
	const char* name = nullptr;
	if (props->propGetString(host.host, kOfxPropName, 0, &name) == kOfxStatOK && name) {
		for (const char* known : kHostsHidingOldIds) {
			if (std::strcmp(name, known) == 0) return true;
		}
	}
#ifdef OFX_EXTENSIONS_NATRON
	int isNatron = 0;
	if (props->propGetInt(host.host, kNatronOfxHostIsNatron, 0, &isNatron) == kOfxStatOK && isNatron) return true;
#endif
	return false;
}

// The factories, one per G'MIC filter and one per old identifier of a renamed filter (on the hosts
// of kHostsHidingOldIds), made on the first OfxGetNumberOfPlugins (see registerGmicPlugins) and
// kept until the binary is unloaded: the host may keep the identifiers, and the Support library
// the factories.
std::vector<std::unique_ptr<GMICPluginFactory>>& factories()
{
	static std::vector<std::unique_ptr<GMICPluginFactory>> f;
	return f;
}

// The Support library calls a plug-in's actions through its main entry point, by the key of its
// factory: one entry point per plug-in index (this idea was originally found in Alexandre
// Gauthier-Foichat's OFX G'MIC plugin).
template <std::size_t N>
OfxStatus pluginMainEntry(const char* action, const void* handle, OfxPropertySetHandle inArgs, OfxPropertySetHandle outArgs)
{
	return OFX::Private::mainEntryStr(action, handle, inArgs, outArgs, factories()[N]->getUID().c_str());
}

template <std::size_t... N>
constexpr std::array<OfxPluginEntryPoint*, sizeof...(N)> makeMainEntries(std::index_sequence<N...>)
{
	return { { &pluginMainEntry<N>... } };
}

constexpr std::array<OfxPluginEntryPoint*, kMaxNofPlugins> kMainEntries = makeMainEntries(std::make_index_sequence<kMaxNofPlugins>());

// Lazy registration (lazyRegistration, below): the Support library calls this once, from the first
// OfxGetNumberOfPlugins or OfxGetPlugin, and keeps the list. The filters are loaded then, not in a
// static constructor at dlopen (see pluginGlobalData). If it throws, the host gets no plug-ins (the
// Support library catches the exception, but only logs it in debug builds): say why (gmicLog: on stderr or in the log file).
void registerGmicPlugins(OFX::PluginFactoryArray& ids)
{
	try {
		// no entry point beyond kMainEntries
		const size_t nofFilters = static_cast<size_t>(std::max(0, getNofPlugins()));
		const size_t n = std::min(nofFilters, kMaxNofPlugins);
		if (nofFilters > n) {
			gmicLog("openfx-gmic: Warning: %zu G'MIC filters, only the first %zu are plug-ins (kMaxNofPlugins in gmic_ofx.cpp)\n",
				nofFilters, n);
		}
		factories().reserve(n);
		ids.reserve(ids.size() + n);
		std::map<std::string, int> filterIndex; // the filters' identifiers
		for (size_t i = 0; i < n; i++) {
			factories().push_back(std::make_unique<GMICPluginFactory>(static_cast<int>(i), kMainEntries[i]));
			ids.push_back(factories().back().get());
			filterIndex.emplace(factories().back()->getID(), static_cast<int>(i));
		}
		// The identifiers that earlier G'MIC releases gave the renamed filters (gmic_renamed_ids.txt):
		// each is the filter's plug-in too, hidden (see describe), so that the projects saved with it
		// still load. Only on the hosts that hide them (gHostHidesOldIds), not for a filter that is no
		// plug-in (disabled by the user's list, or not in a user's filter file), nor for an identifier
		// that a filter has now.
		if (gHostHidesOldIds) {
			for (size_t k = 0; gmic_renamed_ids[k][0]; ++k) {
				const auto found = filterIndex.find(gmic_renamed_ids[k][1]);
				if (found == filterIndex.end() || filterIndex.count(gmic_renamed_ids[k][0])) continue;
				if (factories().size() >= kMaxNofPlugins) {
					gmicLog("openfx-gmic: Warning: no entry point left for the old identifier %s (kMaxNofPlugins in gmic_ofx.cpp)\n",
						gmic_renamed_ids[k][0]);
					break;
				}
				factories().push_back(std::make_unique<GMICPluginFactory>(found->second, kMainEntries[factories().size()], gmic_renamed_ids[k][0]));
				ids.push_back(factories().back().get());
			}
		}
	} catch (const std::exception& e) {
		gmicLog("openfx-gmic: plug-in registration failed: %s\n", e.what());
		throw; // the Support library gives the host no plug-ins
	} catch (...) {
		gmicLog("openfx-gmic: plug-in registration failed: unknown exception\n");
		throw;
	}
}

// the plug-ins are the G'MIC filters, only known once they are loaded: not static factory objects
// registered at dlopen
const OFX::PluginFactories lazyRegistration(&registerGmicPlugins);

} // namespace

// The optional entry point of OpenFX 1.5 (ofxCore.h: "The order of calls is then: 1) OfxSetHost,
// 2) OfxGetNumberOfPlugins, 3) OfxGetPlugin"): the plug-in learns the host before its list of
// plug-ins, to register the old identifiers on the hosts that hide them (gHostHidesOldIds). It
// never refuses a host. The host pointer is only used here ("only assumed valid until
// OfxGetPlugin"). (No exception can reach the host: hidesOldIds only calls the host's C suites.)
OfxExport OfxStatus OfxSetHost(const OfxHost* host)
{
	gHostHidesOldIds = host && hidesOldIds(*host);
	return kOfxStatOK;
}

void showRenderError(OFX::ImageEffect& effect, const std::string& msg, const std::string& modalId)
{
	// (the Support library checks that the host has the message suites)
	if (effect.setPersistentMessage(OFX::Message::eMessageError, "", msg) == OFX::Message::eMessageReplyFailed) {
		effect.sendMessage(OFX::Message::eMessageError, modalId, msg);
	}
}

void showRenderWarning(OFX::ImageEffect& effect, const std::string& filterName, double time, const std::string& msg)
{
	// (the Support library checks that the host has the message suites; OFX 1.1 hosts lack
	// persistent messages, and a host may refuse them)
	if (effect.setPersistentMessage(OFX::Message::eMessageWarning, "", msg) == OFX::Message::eMessageReplyFailed) {
		// one log line per line of the warning, each with the filter's name and the frame
		std::istringstream lines(msg);
		for (std::string line; std::getline(lines, line);) {
			gmicLog("openfx-gmic: %s: at frame %g: warning (the host shows no persistent message): %s\n",
				filterName.c_str(), time, line.c_str());
		}
	}
}
