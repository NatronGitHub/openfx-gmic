/* -*- Mode:C++; c-file-style:"gnu"; indent-tabs-mode:t; tab-width:2; c-basic-offset: 2 -*- */
/*
 #
 #  File        : gmic_plugin.cpp
 #
 #  Description : The sources of an OpenFX plugin which interfaces the
 #                G'MIC library
 #
 #  Copyright   : Tobias Fleischer / reduxFX Productions (http://www.reduxfx.com)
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

// (The plug-in's history is in CHANGELOG.md; it started from
// https://github.com/dtschump/gmic-community/tree/master/gmic_plugin, version 0.3.2.)

// description of the plug-ins (the name, grouping and identifier are the filter's; the version is
// G'MIC's, see getPluginInfo)
constexpr const char* kPluginDescription = "Wrapper for the G'MIC framework (http://gmic.eu) written by Tobias Fleischer (http://www.reduxfx.com) and Frederic Devernay.";
// The pixel values that G'MIC gets, in every plug-in's description (pluginDescription): the
// pixels and colours pass raw, in the host's working space, which G'MIC-Qt's hosts don't do
constexpr const char* kPixelValuesNote = "G'MIC gets the pixels and colours as the host gives them, in its working colour "
	"space (linear in Natron), while G'MIC-Qt's hosts give sRGB-encoded values: for G'MIC-Qt's look, convert the input to "
	"sRGB before this node and back after it, and pick the colour parameters' values in sRGB.";

// Layout of the last parameters (see pluginSetup): Command, [Advanced Options group start], Output Layer,
// Resize Mode, Size Prediction Limit, Ignore Alpha, Preview/Draft Mode, Global Random Seed, Animate
// Random Seed, Reproducible Results, Log Verbosity, [group end].
#define PARAM_COMMAND (globalDataP->nofParams - 12)
#define PARAM_OUTPUT (globalDataP->nofParams - 10)
#define PARAM_RESIZE (globalDataP->nofParams - 9)
#define PARAM_PREDICTION_LIMIT (globalDataP->nofParams - 8)
#define PARAM_NOALPHA (globalDataP->nofParams - 7)
#define PARAM_PREVIEW (globalDataP->nofParams - 6)
#define PARAM_SRAND (globalDataP->nofParams - 5)
#define PARAM_ANIMSEED (globalDataP->nofParams - 4)
#define PARAM_REPRODUCIBLE (globalDataP->nofParams - 3)
#define PARAM_VERBOSITY (globalDataP->nofParams - 2)

// G'MIC needs NaN and infinities (see CMakeLists.txt): with -ffinite-math-only, the compiler folds
// its NaN tests to constants. The G'MIC sources are compiled with the same options as this file.
#if defined(__FINITE_MATH_ONLY__) && __FINITE_MATH_ONLY__
#error "-ffinite-math-only (in -ffast-math and -Ofast) breaks G'MIC: add -fno-finite-math-only after it"
#endif
#if defined(_M_FP_FAST)
#error "/fp:fast breaks G'MIC: use /fp:precise"
#endif

#ifdef _WIN32
// CreateThread (the render thread) and GlobalMemoryStatusEx (physicalMemoryBytes), without the
// min/max macros. Before the other headers, so that no using-directive for std can be in effect
// there: the Windows SDK's byte would then be ambiguous with C++17's std::byte (C2872).
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#include "gmic_plugin.h"
#include "gmic_parser.h"
#include "gmic_libc.h"
#include "gmic_plugin_call.h"
#include "gmic_log.h"
#include "gmic_string.h"
#include "ofxsImageEffect.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>

using std::string;
using std::vector;
using namespace gmic_ofx;

#include <sstream>
#include <map>
#include <list>
#include <optional>
#include <set>
#include <limits>
#include <memory>
#include <vector>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cassert>
#include <fstream>
#include <iterator>
#include <numeric>
#include <chrono>
#include <condition_variable>
#include <exception>
#include <filesystem>
#include <random>
#include <mutex>
#if defined(cimg_use_fftw3) && !defined(cimg_use_fftw3_singlethread)
#include <fftw3.h>
#endif
#include <atomic>
#include <system_error>
#include <thread>
#ifndef _WIN32
#include <pthread.h>
#endif


#ifdef _WIN32
// A wide string in UTF-8; empty if it can't be converted (e.g. an unpaired surrogate).
static string wideToUtf8(const std::wstring& wide)
{
	if (wide.empty()) return string();
	const int wideSize = static_cast<int>(wide.size());
	const int size = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, wide.data(), wideSize, nullptr, 0, nullptr, nullptr);
	if (size <= 0) return string();
	string utf8(static_cast<size_t>(size), '\0');
	if (WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, wide.data(), wideSize, utf8.data(), size, nullptr, nullptr) != size) return string();
	return utf8;
}

// The value of the environment variable "name" in UTF-8, read as UTF-16 (as G'MIC's gmic_getenv
// does): getenv gives the ANSI code page, which may not have every character of the value (issue
// #201). Empty if it is not set or can't be converted.
static string getenvUtf8(const wchar_t* name)
{
	const DWORD size = GetEnvironmentVariableW(name, nullptr, 0); // (with the terminating null)
	if (size == 0) return string();
	std::wstring wide(static_cast<size_t>(size), L'\0');
	const DWORD length = GetEnvironmentVariableW(name, wide.data(), size);
	if (length == 0 || length >= size) return string();
	wide.resize(length);
	return wideToUtf8(wide);
}
#endif

namespace {
// closes a file opened by openUtf8FileForReading (an unnamed namespace: no ODR clash with
// another translation unit)
struct FileCloser
{
	void operator()(std::FILE* file) const { std::fclose(file); }
};
using UniqueFile = std::unique_ptr<std::FILE, FileCloser>;
}

#ifdef _WIN32
// The UTF-16 form of the UTF-8 path, empty if it is empty or not valid UTF-8: fopen,
// std::ifstream and a std::filesystem::path made from a narrow string read it in the ANSI code
// page, which may not have every character of it (issue #201).
static std::wstring utf8ToWide(const string& path)
{
	const int size = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path.c_str(), -1, nullptr, 0);
	if (size <= 1) return std::wstring();
	std::wstring wide(static_cast<size_t>(size), L'\0');
	if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path.c_str(), -1, wide.data(), size) != size) return std::wstring();
	wide.resize(static_cast<size_t>(size) - 1); // (without the terminating null)
	return wide;
}
#endif

// Opens the file "path" (UTF-8) for reading, as binary (null if it can't): on Windows with
// _wfopen (see utf8ToWide).
static UniqueFile openUtf8FileForReading(const string& path)
{
#ifdef _WIN32
	const std::wstring wide = utf8ToWide(path);
	if (wide.empty()) return UniqueFile();
	return UniqueFile(_wfopen(wide.c_str(), L"rb"));
#else
	return UniqueFile(std::fopen(path.c_str(), "rb"));
#endif
}

// The path of a file or folder from its UTF-8 name (empty if it is not valid UTF-8 on Windows,
// see utf8ToWide)
static std::filesystem::path utf8Path(const string& path)
{
#ifdef _WIN32
	return std::filesystem::path(utf8ToWide(path));
#else
	return std::filesystem::path(path);
#endif
}

// Are the files a and b (UTF-8 paths) the same file? The same path, or both exist and are the same
// file (std::filesystem::equivalent: the same device and inode, on Windows the same volume and
// file index), e.g. through a symbolic link, "." or a doubled separator (issue #308).
static bool isSameFile(const string& a, const string& b)
{
	if (a == b) return true;
	const std::filesystem::path pathA = utf8Path(a), pathB = utf8Path(b);
	if (pathA.empty() || pathB.empty()) return false;
	std::error_code error;
	const bool same = std::filesystem::equivalent(pathA, pathB, error);
	return !error && same;
}

// The contents of a file (its path in UTF-8), or an empty string if it can't be read (missing, a
// directory, unreadable, or too large to hold). The size isn't taken from ftell(), which is
// meaningless for a directory (ext4 htree): fread fails on one (EISDIR).
static
string loadStringFromFile(const string& filename)
{
	if (filename.empty()) return string();
	const UniqueFile file = openUtf8FileForReading(filename);
	if (!file) return string();
	string buffer;
	char chunk[16384];
	try {
		for (;;) {
			const size_t n = std::fread(chunk, 1, sizeof(chunk), file.get());
			if (n == 0) break;
			buffer.append(chunk, n);
		}
	} catch (const std::exception&) { // bad_alloc, length_error
		return string();
	}
	if (std::ferror(file.get())) return string();
	return buffer;
}

// The user's home folder in UTF-8, as G'MIC (gmic::path_user) and Qt (QDir::homePath()) find it:
// $HOME, %USERPROFILE% on Windows; empty if the variable is not set or empty.
static
string homeFolder()
{
#ifndef _WIN32
	const char* const home = getenv("HOME");
	return home ? string(home) : string();
#else
	return getenvUtf8(L"USERPROFILE");
#endif
}

// The layer inputs of the filters with layer inputs, after Source: "Layer -1" to "Layer -15", 16
// inputs in all, as openfx-misc's Switch and ContactSheet have on hosts that don't fold inputs.
// Natron doesn't fold these: it folds only the inputs named after the first one, here Source. 4
// before issue #187: the others come after them, so that saved projects keep their connections.
// The filters that declare G'MIC-Qt's input mode "Active and below" have Layer -1 only
// (#336): G'MIC-Qt gives them the active layer and the one below, Source and Layer -1 here
// (they had 4 layer inputs before, and the others changed results such as Blend [Fade]'s).
static constexpr int kNofLayerInputs = 15;
static constexpr int kNofLayerInputsActiveAndBelow = 1;
static_assert(1 + kNofLayerInputs <= kMaxLayers, "Source and the layer inputs fit in SequenceData::inWorld");

// the number of layer inputs of a filter (see kNofLayerInputs)
static int nofLayerInputs(const EffectData& effectData)
{
	if (!effectData.multiLayer) return 0;
	return effectData.activeAndBelow ? kNofLayerInputsActiveAndBelow : kNofLayerInputs;
}

// G'MIC-Qt's InputMode (GmicQt.h) that the filter gets as $_input_layers (issue #286): 1 (Active)
// for a filter with Source only or with Inputs at Active (inputsChoice, issue #289), else 3
// (ActiveAndBelow) for a filter that declares it ("+"), 2 (All) for the other filters
static int inputLayersMode(const EffectData& effectData, int inputsChoice)
{
	if (!effectData.multiLayer || inputsChoice == kInputsActive) return 1;
	return effectData.activeAndBelow ? 3 : 2;
}


// the name of layer input k (1 to kNofLayerInputs), as G'MIC-Qt counts the layers below the active
// one (Source, Layer 0)
static string layerInputName(int k)
{
	return "Layer -" + std::to_string(k);
}

// the number of parameters of the plug-in of a filter (see pluginSetup): Source and the filter's
// own; for a filter with n layer inputs, these inputs, Inputs, the "Layer Times" group (start and
// end), Layers from Source and the n time offsets; for a sequence generator, the "Sequence" group
// (start and end), Input Frame and Output Offset; then Command, and the "Advanced Options" group
// (start and end) with its 9 parameters
static int nofPluginParams(const EffectData& effectData)
{
	const int n = nofLayerInputs(effectData);
	return 1 + (int)effectData.param.size() + (effectData.multiLayer ? 2 * n + 4 : 0) + (effectData.sequence ? 4 : 0) + 1 + 2 + 9;
}

static constexpr const char* kSequenceGroup = "Sequence"; // (the group of Input Frame and Output Offset)

// Does the host support multi-resolution (kOfxImageEffectPropSupportsMultiResolution)? Without
// it, the output keeps Source's size whatever the region of definition says: Resize Mode Fixed and
// Dynamic then resize the result to Source's size, as before issue #175, and there is no probe.
// OFX_GMIC_MULTIRES=0, read once, makes the plug-in act as on a host without it: a test aid (the
// CI tests use it on openfx's hostDemo, which has multi-resolution), with a note, once, if the host
// has it. Another value is ignored, with a note.
static bool hostSupportsMultiResolution()
{
	static const HostPropertyTestAid testAid("OFX_GMIC_MULTIRES", "multi-resolution support");
	const OFX::ImageEffectHostDescription* const host = OFX::getImageEffectHostDescription();
	return testAid(host && host->supportsMultiResolution);
}

HostPropertyTestAid::HostPropertyTestAid(const char* var, const char* property)
	: _var(var), _property(property)
{
	const char* const env = std::getenv(var);
	if (!env) return;
	if (strcmp(env, "0") == 0) {
		_forcedOff = true;
	} else {
		gmicLog("openfx-gmic: %s=\"%s\" is not 0: ignored\n", var, env);
	}
}

bool HostPropertyTestAid::operator()(bool hostProperty) const
{
	if (_forcedOff && hostProperty) {
		std::call_once(_noted, [this] {
			gmicLog("openfx-gmic: %s=0: the plug-in acts as on a host without %s (a test aid)\n", _var, _property);
		});
	}
	return hostProperty && !_forcedOff;
}

// Ignore Alpha (see fullCommand): _openfx_gmic_alpha_split stores the alpha channel of every image
// (an empty image for images without alpha) in the global variable _openfx_gmic_alpha, and
// _openfx_gmic_alpha_restore gives them back to the gray or RGB results of the same size (a result
// with its own alpha is kept as is), then frees the stored alphas:
// - a single input: every such result gets a copy of its alpha (e.g. Channels to Layers);
// - as many results as inputs: each result gets the alpha of the input at the same position;
// - several inputs and another number of results: only the first result (the active layer's)
//   gets the first alpha, the others can't be matched to an input.
// Results of another size (frames, rotation, crop, resize...) stay without alpha, and are made
// opaque (see kOpaqueResizedCommand).
// The positional case goes from the last result, so that appending (which removes the alpha
// image) does not shift the alphas still to be appended.
static const char* const kIgnoreAlphaCommands =
	"\n_openfx_gmic_alpha_split :\n"
	"  n=$!\n"
	"  repeat $n {\n"
	"    if s#$>==2 +channels[$>] 1 channels[$>] 0\n"
	"    elif s#$>>=4 +channels[$>] 3 channels[$>] 0,2\n"
	"    else i 0 fi\n"
	"  }\n"
	"  store[$n--1] _openfx_gmic_alpha\n"
	"_openfx_gmic_alpha_restore :\n"
	"  n=$! i $_openfx_gmic_alpha _openfx_gmic_alpha=\n"
	"  if $!-$n==1\n"
	"    repeat $n { if w#$>==w#$n&&h#$>==h#$n&&d#$>==d#$n&&(s#$>==1||s#$>==3) a[$>] [$n],c fi }\n"
	"  else\n"
	"    m={$!-$n==$n?$n:min($n,1)}\n"
	"    repeat $m {\n"
	"      k={$m-1-$>} a={$n+$k}\n"
	"      if w#$k==w#$a&&h#$k==h#$a&&d#$k==d#$a&&(s#$k==1||s#$k==3) a[$k,$a] c fi\n"
	"    }\n"
	"  fi\n"
	"  if $!>$n rm[$n--1] fi\n";

// _openfx_gmic_opaque_resized w,h: gives an opaque alpha channel to the gray or RGB images whose
// size is not w,h (the size of the processed main input, as the filter got it), at the end of the
// render's command, before Resize Mode Downsample 1/N scales the results back (kUpscaleCommand): a
// result without alpha from a premultiplied input gets its colours multiplied by the input's alpha
// (see multiplyByInputAlphaPlanar in gmic_ofx.cpp), which only lines up with a result of the
// input's size. A rotated, framed or cropped result would otherwise be darkened by the misaligned
// input alpha (issue #66).
static const char* const kOpaqueResizedCommand =
	"\n_openfx_gmic_opaque_resized :\n"
	"  repeat $! { if (w#$>!=$1||h#$>!=$2)&&(s#$>==1||s#$>==3) to_a[$>] fi }\n";

// _openfx_gmic_upscale W,H,w,h: Resize Mode "Downsample 1/N" (issue #318), at the end of the
// render's command: each result scaled back to Source's resolution, by Source's size W,H over its
// downsampled size w,h (N when N divides it: a result of the downsampled Source's size gets
// Source's size back), its size rounded and at least 1 pixel, as the inputs were scaled down
// (scaledSize); an empty result stays empty. Its pos(x,y) is scaled at the copy to the output
// (pluginProcess, upscaledOffset).
static const char* const kUpscaleCommand =
	"\n_openfx_gmic_upscale :\n"
	"  repeat $! { if w#$>&&h#$> r[$>] {max(1,round(w#$>*$1/$3))},{max(1,round(h#$>*$2/$4))} fi }\n";

// _openfx_gmic_merge_layers: Output Layer "Merged" (see fullCommand), G'MIC's gui_merge_layers on
// the results, with a copy of the first one only (nothing to merge with a single result, or none).
// If it fails (e.g. a result with more than 4 channels, or a layer name that gui_merge_layers can't
// read), that copy, which is the result that Layer 0 gives, and the status kMergeFailedStatus
// followed by G'MIC's error, for the warning on the node (see pluginProcess). The probes run the
// same command, so the region of definition is Layer 0's too.
static constexpr const char* kMergeFailedStatus = "openfx_gmic_merge_failed ";
static constexpr const char* kMergeLayersCommand =
	"\n_openfx_gmic_merge_layers :\n"
	"  if $!>1 l [0] mv. 0 gui_merge_layers[1--1] k[1] onfail k[0] u \"openfx_gmic_merge_failed \"${} done fi\n";
static_assert(std::string_view(kMergeLayersCommand).find(kMergeFailedStatus) != std::string_view::npos,
	"kMergeLayersCommand sets the status kMergeFailedStatus");

// Hot fixes for bugs in the G'MIC standard library (gmic_hotfixes.gmic, embedded by the build as
// the null-terminated array gmic_hotfixes[]): corrected command definitions, passed to G'MIC as
// custom commands, which replace the built-in ones. Angle brackets: the header generated by CMake
// in the build directory must be found before a stale one left in the source directory.
#include <gmic_hotfixes.h>

static inline bool gmicIsBlank(char c) { return (unsigned char)c <= ' '; } // as cimg::is_blank

// Get the definitions of the commands that are keys of defs from a G'MIC command file, as G'MIC
// reads them (see gmic::add_commands): comments, blank lines and leading and trailing blanks
// removed, each line followed by '\n'. A later definition replaces an earlier one.
static void gmicGetDefinitions(const string& content, std::map<string, string>& defs)
{
	string* def = NULL;
	const size_t len = content.size();
	for (size_t pos = 0; pos < len; ) {
		size_t b = pos, e = content.find('\n', pos);
		if (e == string::npos) e = len;
		pos = e + 1;
		if (content[b] == '#') continue;
		for (size_t i = b + 1; i < e; ++i) {
			if (content[i] == '#' && gmicIsBlank(content[i - 1])) { e = i - 1; break; }
		}
		while (e > b && gmicIsBlank(content[e - 1])) --e;
		while (b < e && gmicIsBlank(content[b])) ++b;
		if (b == e) continue;
		// a command definition is '[+]name :', where the name has at most 255 characters
		// [a-zA-Z0-9_] and does not start with a digit, and ':' is not followed by '='
		size_t n = b + (content[b] == '+' ? 1 : 0), ne = n;
		while (ne < e && ne - n < 255 && (isalnum((unsigned char)content[ne]) || content[ne] == '_')) ++ne;
		size_t c = ne;
		while (c < e && gmicIsBlank(content[c])) ++c;
		if (ne > n && !isdigit((unsigned char)content[n]) && c < e && content[c] == ':' && (c + 1 == e || content[c + 1] != '=')) {
			std::map<string, string>::iterator it = defs.find(content.substr(b, ne - b));
			def = (it == defs.end()) ? NULL : &it->second;
			if (def) def->clear();
		}
		if (def) {
			def->append(content, b, e - b);
			*def += '\n';
		}
	}
}

// FNV-1a 64-bit hash of a definition, as 16 hexadecimal digits
static string gmicChecksum(const string& def)
{
	unsigned long long h = 14695981039346656037ULL;
	for (size_t j = 0; j < def.size(); ++j) {
		h = (h ^ (unsigned char)def[j]) * 1099511628211ULL;
	}
	char s[17];
	snprintf(s, sizeof(s), "%016llx", h);
	return s;
}

// A block of gmic_hotfixes.gmic (see gmicGetHotfixes)
struct HotfixBlock
{
	// (command, checksum of its original definition), then (callee, checksum or empty) for each callee
	vector<std::pair<string, string> > checks;
	string fixedChecksum; // the checksum of the fixed definition
	string text; // the block's lines
};

// The hot fixes that apply to the commands that G'MIC runs: those of the standard library stdlib,
// replaced by those that userCommands defines again (the user's filter file userFile, passed as
// custom commands, see PluginGlobalData::userCommands; empty with the built-in filters). Each
// block of gmic_hotfixes.gmic starts with '#@hotfix <command> <original> <fixed>
// [<callee>:<checksum>...]': the FNV-1a 64-bit hashes of the built-in definition the fix was made
// from, of the fixed definition (the block's own), and of the built-in definitions of the commands
// the fix relies on; <original> is "-" for a command that the built-in G'MIC no longer defines
// (but still calls). A block is applied if the command is the original one (or, for "-", is not
// defined) and the callees are unchanged, and skipped silently if the command already is the
// fixed one (fixed upstream).
// Otherwise it is skipped: with a note if the user's file defines the command or a callee another
// way (its definition is kept: a copy of the built-in definition still gets the fix), else with a
// warning for the developers.
static string gmicGetHotfixes(const string& stdlib, const string& userCommands, const string& userFile)
{
	static const string marker = "#@hotfix ";
	vector<HotfixBlock> blocks;
	std::istringstream ss(string((const char*)gmic_hotfixes));
	string line;
	while (getline(ss, line)) {
		if (line.compare(0, marker.size(), marker) == 0) {
			std::istringstream ls(line.substr(marker.size()));
			HotfixBlock block;
			string name, checksum, callee;
			ls >> name >> checksum >> block.fixedChecksum;
			block.checks.push_back(std::make_pair(name, checksum));
			while (ls >> callee) {
				const string::size_type colon = callee.find(':');
				block.checks.push_back(std::make_pair(callee.substr(0, colon), colon == string::npos ? string() : callee.substr(colon + 1)));
			}
			blocks.push_back(std::move(block));
		}
		if (!blocks.empty()) {
			blocks.back().text += line + '\n';
		}
	}
	std::map<string, string> defs;
	for (const HotfixBlock& block : blocks) {
		for (const auto& check : block.checks) {
			defs[check.first];
		}
	}
	gmicGetDefinitions(stdlib, defs);
	std::map<string, string> userDefs;
	for (const auto& d : defs) {
		userDefs[d.first];
	}
	gmicGetDefinitions(userCommands, userDefs);
	for (const auto& d : userDefs) {
		if (!d.second.empty()) {
			defs[d.first] = d.second; // (G'MIC loads the user's file after the built-in stdlib)
		}
	}
	// OFX_GMIC_TEST_LOG_HOTFIXES=1 (a test aid): also log the fixes that are applied, and those
	// that G'MIC no longer needs, for the CI (gmic_develop_report.py lists them); the others always
	// get a note or a warning
	const char* const logEnv = std::getenv("OFX_GMIC_TEST_LOG_HOTFIXES");
	const bool logOutcomes = logEnv && std::strcmp(logEnv, "1") == 0;
	string hotfixes;
	for (const HotfixBlock& block : blocks) {
		const string& command = block.checks[0].first;
		std::map<string, string> own;
		own[command];
		gmicGetDefinitions(block.text, own);
		const string ownChecksum = gmicChecksum(own[command]);
		if (own[command].empty() || ownChecksum != block.fixedChecksum) {
			gmicLog("openfx-gmic: Warning: hot fix for the G'MIC command '%s' not applied: the fixed definition has checksum %s, but its '#@hotfix' line says '%s', update it in gmic_hotfixes.gmic\n",
			        command.c_str(), ownChecksum.c_str(), block.fixedChecksum.c_str());
			continue;
		}
		const string& current = defs[command];
		if (!current.empty() && gmicChecksum(current) == ownChecksum) {
			// already fixed in G'MIC (then the callees do not matter)
			if (logOutcomes) {
				gmicLog("openfx-gmic: hot fix for the G'MIC command '%s' not needed: G'MIC has the fixed definition\n", command.c_str());
			}
			continue;
		}
		bool ok = true;
		for (size_t k = 0; k < block.checks.size(); ++k) {
			const string& name = block.checks[k].first;
			const string& expected = block.checks[k].second;
			const string& def = defs[name];
			const string found = gmicChecksum(def);
			// a callee given without a checksum only has to exist; a command whose original is "-"
			// must not exist
			const bool absent = (k == 0 && expected == "-");
			if (absent ? !def.empty() : (def.empty() || ((k == 0 || !expected.empty()) && expected != found))) {
				ok = false;
				if (!userDefs[name].empty()) {
					if (k == 0) {
						gmicLog("openfx-gmic: '%s' is defined by %s: its definition is kept\n", name.c_str(), userFile.c_str());
					} else {
						gmicLog("openfx-gmic: '%s', which the plug-in's fix of '%s' calls, is defined by %s: the definition of '%s' is kept\n",
						        name.c_str(), command.c_str(), userFile.c_str(), command.c_str());
					}
					continue;
				}
				gmicLog("openfx-gmic: Warning: hot fix for the G'MIC command '%s' not applied: the built-in definition of '%s' %s (checksum %s, the fix is for %s), review it in gmic_hotfixes.gmic\n",
				        command.c_str(), name.c_str(), absent ? "exists" : def.empty() ? "is missing" : "changed", found.c_str(), expected.c_str());
			}
		}
		if (ok) {
			if (logOutcomes) {
				gmicLog("openfx-gmic: hot fix for the G'MIC command '%s' applied\n", command.c_str());
			}
			hotfixes += block.text;
		}
	}
	return hotfixes;
}

namespace {

// The list of the plug-ins (README, "Choosing the plug-ins"; issue #157): its name, in the bundle's
// Resources and in G'MIC's folder, with the user's other files (gmicFolder())
constexpr const char* kPluginListFile = "gmic_ofx_plugins.txt";
// the log file (gmicOpenLog): in the user's G'MIC configuration directory, if the user made it
constexpr const char* kLogFile = "gmic_ofx_log";

// "text" as UTF-8 if it is UTF-16 with a byte-order mark (FF FE: little-endian, FE FF: big-endian;
// e.g. Windows PowerShell 5's "> file"), else unchanged. An unpaired surrogate becomes U+FFFD, an odd
// last byte is dropped.
string utf16ToUtf8(const string& text)
{
	const bool le = text.compare(0, 2, "\xFF\xFE") == 0;
	if (!le && text.compare(0, 2, "\xFE\xFF") != 0) {
		return text;
	}
	const auto unit = [&text, le](size_t i) {
		const unsigned lo = static_cast<unsigned char>(text[i + (le ? 0 : 1)]);
		const unsigned hi = static_cast<unsigned char>(text[i + (le ? 1 : 0)]);
		return hi << 8 | lo;
	};
	string utf8;
	utf8.reserve(text.size() / 2);
	for (size_t i = 2; i + 1 < text.size(); i += 2) {
		unsigned c = unit(i);
		if (c >= 0xD800 && c < 0xDC00 && i + 3 < text.size() && unit(i + 2) >= 0xDC00 && unit(i + 2) < 0xE000) {
			c = 0x10000 + ((c - 0xD800) << 10) + (unit(i + 2) - 0xDC00);
			i += 2;
		} else if (c >= 0xD800 && c < 0xE000) {
			c = 0xFFFD;
		}
		appendUtf8(utf8, c);
	}
	return utf8;
}

// The plug-in identifiers that "list" (the contents of a gmic_ofx_plugins.txt: UTF-8, ASCII, or
// UTF-16 with a byte-order mark; LF, CRLF or CR line endings) disables. Each line
// is a plug-in identifier, enabled, or disabled if commented out with one or more '#' (and spaces),
// either one optionally followed by a '#' comment; any other line is a comment. If an identifier is
// on several lines, the last one wins. (The identifiers aren't checked here: one that is no plug-in,
// e.g. of a filter that G'MIC removed, changes nothing; see pluginListSummary.)
std::set<string> disabledPlugins(const string& list)
{
	constexpr const char* kSpaces = " \t";
	std::set<string> disabled;
	string text = utf16ToUtf8(list);
	if (text.compare(0, 3, "\xEF\xBB\xBF") == 0) { // (UTF-8 BOM)
		text.erase(0, 3);
	}
	// (a CRLF gives an empty line between its CR and LF, which is skipped as any empty line)
	for (size_t start = 0; start < text.size();) {
		const size_t end = std::min(text.find_first_of("\r\n", start), text.size());
		const string line = text.substr(start, end - start);
		start = end + 1;
		size_t b = line.find_first_not_of(kSpaces);
		const bool commented = b != string::npos && line[b] == '#';
		if (commented) {
			b = line.find_first_not_of(" \t#", b); // ("##eu.gmic.X", "# # eu.gmic.X")
		}
		if (b == string::npos) {
			continue;
		}
		string id = line.substr(b, line.find('#', b) - b); // (up to the comment, if any)
		id.erase(id.find_last_not_of(kSpaces) + 1);
		if (id.empty() || id.find_first_of(kSpaces) != string::npos) {
			continue; // a comment
		}
		if (commented) {
			disabled.insert(id);
		} else {
			disabled.erase(id);
		}
	}
	return disabled;
}

// The line that reports a user's list at "path" that disables "disabled": how many of the plug-ins
// "pluginIds" it disables, and the first 10, in sorted order, of its disabled identifiers that are
// none of them (a typo, or a filter that G'MIC removed or renamed).
string pluginListSummary(const string& path, const std::set<string>& disabled, const std::set<string>& pluginIds)
{
	constexpr size_t kMaxUnknown = 10;
	size_t nDisabled = 0;
	size_t nUnknown = 0;
	string unknown;
	for (const string& id : disabled) {
		if (pluginIds.count(id)) {
			++nDisabled;
		} else if (++nUnknown <= kMaxUnknown) {
			unknown += (nUnknown == 1 ? "; unknown identifiers: " : ", ") + id;
		}
	}
	if (nUnknown > kMaxUnknown) {
		unknown += ", ... (" + std::to_string(nUnknown) + " in all)";
	}
	return "openfx-gmic: " + path + ": " + std::to_string(nDisabled) + (nDisabled == 1 ? " plug-in" : " plug-ins") + " disabled" + unknown;
}

// Write the list of the plug-ins "filters" to "path": grouped by menu (in their order within
// each), each with its menu and label in a comment, those in "disabled" commented out. The build
// writes the bundle's list so, with every plug-in enabled (GMIC_OFX/gmic_ofx_plugin_list.cpp).
// It is written to "<path>.tmp", then renamed: false if it could not be written, and then a file
// that was at "path" is kept.
[[nodiscard]] bool writePluginList(const string& path, const vector<Filter>& filters, const std::set<string>& disabled)
{
	vector<const EffectData*> sorted;
	sorted.reserve(filters.size());
	for (const Filter& f : filters) {
		sorted.push_back(&f.data);
	}
	std::stable_sort(sorted.begin(), sorted.end(), [](const EffectData* a, const EffectData* b) { return a->category < b->category; });
	const string tmp = path + ".tmp";
	std::ofstream out(tmp.c_str(), std::ios::out | std::ios::binary);
	out << "# The OpenFX plug-ins of openfx-gmic: one plug-in identifier per line (as saved in projects).\n"
	       "# To disable a plug-in, comment out its line (\"# eu.gmic.AddGrain\"); after another '#', the\n"
	       "# rest of a line is a comment. The plug-ins that this list doesn't mention are enabled; if an\n"
	       "# identifier is on several lines, the last one wins. Copy this file to\n"
	       "# G'MIC's folder, by default ~/.config/gmic/" << kPluginListFile << " (Windows: %APPDATA%\\gmic\\" << kPluginListFile << "),\n"
	       "# to edit it (README, \"Filters\", says where G'MIC's folder is).\n"
	       "# After a change, restart the host and CLEAR ITS PLUG-IN CACHE (Natron: Cache > Clear Plug-ins\n"
	       "# Load Cache, or start it once with --clear-openfx-cache): with a stale cache, a host may keep\n"
	       "# the old menus and create the wrong filter for a node. A project that uses a disabled plug-in\n"
	       "# can't load that node. See README, \"Choosing the plug-ins\".\n";
	const string* category = nullptr;
	for (const EffectData* d : sorted) {
		if (!category || *category != d->category) {
			category = &d->category;
			out << "\n# --- " << *category << " ---\n";
		}
		out << (disabled.count(d->uniqueId) ? "# " : "") << d->uniqueId << "  # " << d->category << ": " << d->name << '\n';
	}
	out.close();
	if (!out) {
		std::remove(tmp.c_str());
		return false;
	}
	std::remove(path.c_str()); // (Windows: rename doesn't replace a file)
	return std::rename(tmp.c_str(), path.c_str()) == 0;
}

// The filters, parsed from the G'MIC stdlib (or a user file) once, on first use.
struct PluginGlobalData
{
	vector<Filter> filters;
	// The filter file (gmic_ofx.gmic, gmic_stdlib.gmic or G'MIC's update file), when the filters
	// come from one, then the user sources (~/.gmic, see loadUserSources): custom commands for every
	// run, so that their filters find the commands they define, as in G'MIC-Qt. Without them
	// empty: G'MIC loads the built-in stdlib itself.
	string userCommands;
	// the filters come from a filter file, whose #@gui lines are in userCommands (else they are
	// added to each run, see fullCommand)
	bool filterFile = false;
	string hotfixes; // custom commands for every run, see gmicGetHotfixes()
	// G'MIC-Qt's faves (issue #185, readFaves), and the index in filters of the filter of each, -1
	// if none (faveFilters)
	vector<Fave> faves;
	vector<int> faveFilters;
};

// A filter file: its path, for messages, and its contents.
struct FilterFile
{
	string path;
	string content;
};

// Is file still CImg-compressed (a serialized CImg, G'MIC-Qt's Updater::isCImgCompressed), which
// only G'MIC could read? Then with a warning: the plug-in reads filter files as text.
static bool isCompressed(const FilterFile& file)
{
	static const string kCImgPrefix = "1 uint8 ";
	if (file.content.compare(0, kCImgPrefix.size(), kCImgPrefix) != 0) return false;
	gmicLog("openfx-gmic: Warning: %s is compressed, the plug-in only reads it as text: ignored\n", file.path.c_str());
	return true;
}

// G'MIC's filter update file of this G'MIC version (update411.gmic for G'MIC 4.1.1), in G'MIC's
// own folder (gmicFolder()), where G'MIC-Qt and G'MIC's 'update' command download it as text (the
// plug-in never downloads it). Read only if OFX_GMIC_UPDATE_FILE is 1, since G'MIC-Qt rewrites it
// on its own and a host's stale plug-in cache would then swap filters (README, "Environment"),
// and never in COMMERCIAL builds, since it brings back the filters under the GPL. Its path and
// contents, or an empty content if it is not read, missing, has no filter (G'MIC-Qt leaves an
// empty file after a failed download), or is still CImg-compressed, which only G'MIC could read.
static FilterFile loadUpdateFile()
{
	const char* const optIn = std::getenv("OFX_GMIC_UPDATE_FILE");
	if (!optIn) return FilterFile();
	if (string(optIn) != "1") {
		gmicLog("openfx-gmic: OFX_GMIC_UPDATE_FILE=\"%s\" is not 1: G'MIC's update file is not read\n", optIn);
		return FilterFile();
	}
#ifdef OFX_GMIC_COMMERCIAL
	gmicLog("openfx-gmic: OFX_GMIC_UPDATE_FILE ignored: the update file has GPL filters, which COMMERCIAL builds leave out\n");
	return FilterFile();
#else
	const string folder = gmicFolder();
	if (folder.empty()) return FilterFile();
	FilterFile file{folder + gmicUpdateFileName(), string()};
	file.content = loadStringFromFile(file.path);
	if (isCompressed(file)) return FilterFile();
	if (file.content.find("#@gui") == string::npos) return FilterFile(); // (as G'MIC-Qt)
	return file;
#endif
}

// The user source in folder (UTF-8, empty: none): its path, folder/.gmic (Windows:
// folder\user.gmic; without the folder's trailing separators), and contents, an empty content if it
// is missing or CImg-compressed (only G'MIC could read it).
static FilterFile loadUserSourceIn(string folder)
{
#ifdef _WIN32
	const char* const kSeparators = "/\\";
	const char* const kName = "\\user.gmic";
#else
	const char* const kSeparators = "/";
	const char* const kName = "/.gmic";
#endif
	if (folder.empty()) return FilterFile();
	const size_t end = folder.find_last_not_of(kSeparators);
	folder.erase(end == string::npos ? 0 : end + 1); // (the root "/": empty, the file is "/.gmic")
	FilterFile file{folder + kName, string()};
	file.content = loadStringFromFile(file.path);
	if (isCompressed(file)) return FilterFile();
	return file;
}

// The user sources, in order: G'MIC-Qt's default filter sources (SourcesWidget::defaultList, read
// after the standard library or the update file, Updater::buildFullStdlib): $GMIC_PATH/.gmic
// (Windows: %GMIC_PATH%\user.gmic) when GMIC_PATH is set, then ~/.gmic (Windows:
// %USERPROFILE%\user.gmic), also the file of custom commands that G'MIC's command line loads
// (gmic::path_user). The second is left out when it is the same file as the first (isSameFile),
// so that its filters are not declared twice (issue #308). Only those with a content.
static vector<FilterFile> loadUserSources()
{
#ifdef _WIN32
	const string gmicPath = getenvUtf8(L"GMIC_PATH");
#else
	const char* const gmicPathEnv = std::getenv("GMIC_PATH");
	const string gmicPath = gmicPathEnv ? string(gmicPathEnv) : string();
#endif
	vector<FilterFile> sources;
	for (const string& folder : { gmicPath, homeFolder() }) {
		FilterFile file = loadUserSourceIn(folder);
		if (file.content.empty() || (!sources.empty() && isSameFile(sources.back().path, file.path))) continue;
		sources.push_back(std::move(file));
	}
	return sources;
}

// The filter file the filters come from, the first of these that the plug-in can use (README,
// "Filters"): gmic_ofx.gmic or gmic_stdlib.gmic in G'MIC's folder (configFolder, from
// gmicFolder(); none if it is empty) if not empty, then G'MIC's update file (loadUpdateFile). An
// empty content if none: the filters then come from the built-in stdlib.
static FilterFile loadFilterFile(const string& configFolder)
{
	if (configFolder.empty()) return FilterFile();
	FilterFile file{configFolder + "gmic_ofx.gmic", string()};
	file.content = loadStringFromFile(file.path);
	if (file.content.empty()) {
		file.path = configFolder + "gmic_stdlib.gmic";
		file.content = loadStringFromFile(file.path);
	}
	if (file.content.empty()) {
		file = loadUpdateFile();
	}
	return file;
}

// G'MIC-Qt's faves file, in G'MIC's folder (FavesModelReader::loadFaves)
constexpr const char* kFavesFile = "gmic_qt_faves.json";

// whether the functions that read the faves log what they leave out: when the plug-in loads, not
// when an instance reads the file again (pluginReadFaves), which would repeat it for every node
enum class FaveMessages { kLogged, kQuiet };

// The faves of G'MIC-Qt's faves file in folder (G'MIC's folder, gmicFolder(); none if it is
// empty), none if it is missing, empty or unreadable. If it is not a faves file, none (logged).
// (G'MIC-Qt's older faves file, gmic_qt_faves, which G'MIC-Qt replaces with the JSON file, is not
// read.)
vector<Fave> readFaves(const string& folder, FaveMessages messages)
{
	if (folder.empty()) return vector<Fave>();
	const string path = folder + kFavesFile;
	const string text = loadStringFromFile(path);
	if (text.empty()) return vector<Fave>();
	string error;
	vector<Fave> faves = parseFaves(text, error);
	if (!error.empty() && messages == FaveMessages::kLogged) {
		gmicLog("openfx-gmic: %s: %s: no fave read\n", path.c_str(), error.c_str());
	}
	return faves;
}

// The filter of each fave (its index in filters, -1 if none), as G'MIC-Qt finds it: the filter
// with the fave's command and preview command (EffectData::guiCommand, guiPreviewCommand), and, if
// several filters have them, the one of the fave's original name (EffectData::guiName). This is
// more lenient than G'MIC-Qt, which matches a hash of all three (so a fave of a renamed filter is
// lost there), and only relinks a fave whose name differs in case
// (FiltersPresenter::restoreFaveHashLinksAfterCaseChange). A fave whose commands are those of no
// filter (another filter list, a disabled plug-in) has none; one whose commands are those of
// several filters, none of its name, has none (logged).
vector<int> faveFilters(const vector<Fave>& faves, const vector<Filter>& filters, FaveMessages messages)
{
	std::map<std::pair<string, string>, vector<int>> byCommands;
	for (size_t k = 0; k < filters.size(); ++k) {
		const EffectData& d = filters[k].data;
		byCommands[{ d.guiCommand, d.guiPreviewCommand }].push_back((int)k);
	}
	vector<int> result;
	result.reserve(faves.size());
	for (const Fave& fave : faves) {
		const auto it = byCommands.find({ fave.command, fave.previewCommand });
		int found = -1;
		if (it != byCommands.end() && it->second.size() == 1) {
			found = it->second.front();
		} else if (it != byCommands.end()) {
			for (const int k : it->second) {
				if (filters[(size_t)k].data.guiName == fave.originalName) {
					found = k;
					break;
				}
			}
			if (found < 0 && messages == FaveMessages::kLogged) {
				gmicLog("openfx-gmic: %s: the fave \"%s\" has the commands of %zu filters, none named \"%s\": ignored\n", kFavesFile,
				        fave.name.c_str(), it->second.size(), fave.originalName.c_str());
			}
		}
		result.push_back(found);
	}
	return result;
}

PluginGlobalData loadPluginGlobalData()
{
	PluginGlobalData data;
	vector<Filter>& filters = data.filters;
	setDownloadCommands(); // (before any G'MIC run)
	{
		// The hot fixes are checked against the built-in stdlib, which G'MIC always loads, and the
		// filter file's commands, which replace its own: decompress it once here (~35 ms), even
		// when the filters come from a file.
		string stdlib;
		{
			const char* lib = gmic_get_stdlib();
			stdlib = string(lib);
			gmic_delete_external((float*)lib);
		}
		// the user's files (gmic_ofx.gmic, gmic_ofx_plugins.txt, the log file...) are in G'MIC's
		// folder, as G'MIC-Qt's (README, "Filters")
		const string configFolder = gmicFolder();
		// OFX_GMIC_WRITE_PLUGIN_LIST=<file>: write the list of the plug-ins there (the build writes
		// the bundle's, see below)
		const char* const listEnv = std::getenv("OFX_GMIC_WRITE_PLUGIN_LIST");
		const string listPath = listEnv ? listEnv : "";
		// before the first message (also G'MIC's: the hot fixes, the renders); not when the build
		// writes the bundle's plug-in list: its messages stay on stderr, in the build log
		if (!configFolder.empty() && listPath.empty()) gmicOpenLog(configFolder + kLogFile);
		FilterFile file = loadFilterFile(configFolder);
		const vector<FilterFile> userSources = loadUserSources();
		string effectContent = std::move(file.content);
		// the custom commands of the files (see PluginGlobalData::userCommands), and their paths
		string userCommands = effectContent;
		string userFiles = effectContent.empty() ? string() : file.path;
		// As G'MIC-Qt (Updater::buildFullStdlib): the user sources come after the filters, in
		// order, each followed by a folder line that goes back to the top level, so that its filters
		// are not in the last folder before it. Their filters and commands come after those of the
		// filter file (they replace them), ~/.gmic's after $GMIC_PATH/.gmic's.
		static const string kTopLevel = "#@gui " + string(80, '_') + "\n";
		for (const FilterFile& userSource : userSources) {
			if (!userCommands.empty()) userCommands += "\n" + kTopLevel;
			userCommands += userSource.content + "\n" + kTopLevel;
			userFiles += (userFiles.empty() ? "" : " and ") + userSource.path;
		}
		data.hotfixes = gmicGetHotfixes(stdlib, userCommands, userFiles);
		if (!effectContent.empty()) {
			data.filterFile = true;
		} else {
			effectContent.swap(stdlib); // the built-in filters
		}
		for (const FilterFile& userSource : userSources) {
			effectContent += "\n" + kTopLevel + userSource.content + "\n" + kTopLevel;
		}
		filters = gmic_parse_multi(effectContent);
		data.userCommands = std::move(userCommands);
		// leave out the filters for which leaveOut(filter) is true
		const auto leaveOutFilters = [&filters](const auto& leaveOut) {
			filters.erase(std::remove_if(filters.begin(), filters.end(), [&leaveOut](const Filter& f) { return leaveOut(f.data); }),
			              filters.end());
		};
		// The plug-ins that the user's list disables are not registered (OFX has no way to only hide
		// them from the menus). The bundle's list enables every plug-in: it isn't read.
		const string userList = configFolder.empty() ? string() : loadStringFromFile(configFolder + kPluginListFile);
		const std::set<string> disabled = disabledPlugins(userList);
		if (!userList.empty()) { // (on stderr or in the log file: Natron's GUI shows neither)
			std::set<string> pluginIds;
			for (const Filter& f : filters) {
				pluginIds.insert(f.data.uniqueId);
			}
			gmicLog("%s\n", pluginListSummary(configFolder + kPluginListFile, disabled, pluginIds).c_str());
		}
		if (!listPath.empty() && !writePluginList(listPath, filters, disabled)) {
			gmicLog("openfx-gmic: Error: could not write the plug-in list %s\n", listPath.c_str());
		}
		if (!disabled.empty()) {
			leaveOutFilters([&disabled](const EffectData& d) { return disabled.count(d.uniqueId) > 0; });
		}
		// the plug-ins that run their preview command first (#206), one line each. CI's describe
		// test (.github/workflows/describe_plugins.sh) reads these lines: keep their text the same
		for (const Filter& f : filters) {
			if (f.data.previewFirst) gmicLog("openfx-gmic: previewFirst %s\n", f.data.uniqueId.c_str());
		}
		// (once the filters are final: faveFilters gives their indices)
		data.faves = readFaves(configFolder, FaveMessages::kLogged);
		data.faveFilters = faveFilters(data.faves, filters, FaveMessages::kLogged);
	}
	return data;
}

// Built on first use (OfxGetNumberOfPlugins), not in a global constructor during dlopen, where an
// exception would terminate the host and gmic_get_stdlib() could run before the statics of gmic.cpp
// are initialised (C++ Core Guidelines I.22); a function-local static is initialised once,
// thread-safely. A failure gives zero plug-ins.
const PluginGlobalData& pluginGlobalData()
{
	static const PluginGlobalData data = []() {
		try {
			return loadPluginGlobalData();
		} catch (const std::exception& e) {
			gmicLog("openfx-gmic: Error: could not load the G'MIC filters: %s\n", e.what());
		} catch (...) {
			gmicLog("openfx-gmic: Error: could not load the G'MIC filters\n");
		}
		return PluginGlobalData();
	}();
	return data;
}

} // namespace

// the results kept for Output Layer "Frame" (see frameCacheStore)
static void frameCacheRelease(const void* owner);

// The _persistent of the node "node" (see GmicInstanceData): one per output clip handle, shared by
// the instances with that handle while one of them has it. The OFX spec makes clip handles, as the
// instance data, per instance: clipGetHandle's handle "will be distanct to clip handles in any
// other instance of the plugin" and "will be valid for the life time of the instance"
// (ofxImageEffect.h), so on most hosts each instance has its own _persistent. Natron renders a node
// through render clones, other instances (OfxEffectInstance::createRenderClone()) that share the
// node's clips and parameters (HostSupport's ImageEffect::Instance copy constructor) but not its
// instance data (kOfxPropInstanceData); they share the node's _persistent. Natron destroys the
// clones before their node, so a handle is not reused while its entry lives.
static std::shared_ptr<GmicPersistent> pluginNodePersistent(const void* node)
{
	static std::mutex mutex;
	static std::map<const void*, std::weak_ptr<GmicPersistent>> nodes;
	std::lock_guard<std::mutex> lock(mutex);
	for (auto it = nodes.begin(); it != nodes.end();) {
		it = it->second.expired() ? nodes.erase(it) : std::next(it);
	}
	std::weak_ptr<GmicPersistent>& entry = nodes[node];
	std::shared_ptr<GmicPersistent> persistent = entry.lock();
	if (!persistent) {
		persistent = std::make_shared<GmicPersistent>();
		entry = persistent;
	}
	return persistent;
}

GmicInstanceData::GmicInstanceData(const void* node)
	: GmicInstanceData()
{
	_persistent = pluginNodePersistent(node);
	_node = node;
}

GmicInstanceData::GmicInstanceData()
	: _options()
	, _errorMessage()
{
	_options.custom_commands = NULL;
	_options.error_message_buffer = _errorMessage.data();
	_options.ignore_stdlib = false;
	_options.p_is_abort = NULL;
	_options.p_progress = NULL;
	_options.output_format = E_FORMAT_FLOAT;
	_options.interleave_output = false;
	_options.no_inplace_processing = false;
}

GmicInstanceData::~GmicInstanceData()
{
	frameCacheRelease(this);
}

// Help note on Ignore Alpha for the filters with layer inputs, whose results can't always be
// matched to an input (see kIgnoreAlphaCommands). The parameter's hint covers the general case.
static string ignoreAlphaNote(const EffectData& effectData)
{
	if (!effectData.multiLayer) return string();
	return "\n\nIgnore Alpha: the alpha of each input is put back on the gray or RGB result at the same "
		"position (a result with its own alpha is kept as is). With only Source connected, every result "
		"gets Source's alpha (none for an input that the host says is opaque). With several inputs "
		"connected, if the filter returns a different number of images than it got, only the first "
		"result gets the first input's alpha. Gray or RGB results "
		"whose size changed (frames, rotation, crop, resize...) are opaque.";
}

// Help note on Layer Times (issue #63) for the filters with layer inputs. The same for all: G'MIC
// doesn't say which filters treat their layers as frames. The time offsets default to 0 (saved
// projects don't store parameters that didn't exist). With Layer -1 only ("Active and below"),
// the note names that one.
static string layerTimesNote(const EffectData& effectData)
{
	if (!effectData.multiLayer) return string();
	if (nofLayerInputs(effectData) == 1) {
		return "\n\nLayer Times (closed group below): if this filter treats its layers as successive frames, set "
			"Layers from Source to 1 to get the previous frame of Source as Layer -1 (at the time offset -1, set by "
			"default), or connect another clip to Layer -1 and set its time offset. Both need Inputs (above) at "
			"Active and below: Active gives the filter Source alone.";
	}
	return "\n\nLayer Times (closed group below): if this filter treats its layers as successive frames, set "
		"Layers from Source to the number of frames to get the previous frames of Source (Layer -1, Layer -2... "
		"at the time offsets -1, -2... set by default), or connect other clips to the layer inputs and set their "
		"time offsets. Both need Inputs (above) at All (or Active and below): Active gives the filter Source alone.";
}

// Help note on the sequence generators (issue #255)
static string sequenceNote(const EffectData& effectData)
{
	if (!effectData.sequence) return string();
	return "\n\nSequence: the filter runs once, on Source (and its layers) at Input Frame, with the parameters' "
		"values at that frame, and its results are the frames of the output, from Input Frame + Output Offset "
		"(Output Layer Frame). The output is transparent black outside them.";
}

// The plug-in's description: the filter's notes (with those of its note() parameters), the notes
// on Ignore Alpha, Layer Times and sequences, the one on pixel values, and the plug-in's own.
static string pluginDescription(const EffectData& effectData)
{
	// OFX strings are UTF-8, as G'MIC's: no transliteration on the OFX path
	string d = strXmlToText(effectData.notes);
	strReplace(d, "<", "(");
	strReplace(d, ">", ")");
	return d + ignoreAlphaNote(effectData) + layerTimesNote(effectData) + sequenceNote(effectData) + "\n" + kPixelValuesNote + "\n" + kPluginDescription;
}

#if defined(cimg_use_fftw3) && !defined(cimg_use_fftw3_singlethread)
// FFTW is a shared library: other plug-ins of the host process (e.g. openfx-misc's CImg plug-ins)
// share its global planner and thread pool, and each one only locks its own mutex around its
// FFTs. Two fixes make this safe:
// - FFTW's planner is made thread-safe, once per process, at the first plug-in load (FFTW >=
//   3.3.5, in libfftw3_threads; CImg calls fftw_init_threads at library initialisation, calling
//   it again is harmless);
// - CImg never calls fftw_cleanup_threads() (since G'MIC 4.1.0,
//   https://github.com/GreycLab/CImg/issues/500): it freed the planner and the threads without
//   the planner lock while another plug-in may be planning or executing an FFT, and, in the
//   destructor of CImg's static FFTW3_static, inside the host's dlclose(), it returned while
//   FFTW's detached worker threads were still exiting through FFTW's code, which crashed once the
//   plug-in was unmapped. The idle threads and the planner are kept until the process exits.
// fftw_plan_with_nthreads(), called by CImg before each plan, remains a process-wide setting: a
// plug-in may plan with another one's thread count (performance only, results are the same).
static void makeFftwThreadSafe()
{
	static std::once_flag once;
	std::call_once(once, [] { fftw_init_threads(); fftw_make_planner_thread_safe(); });
}
#endif

// a color channel clamped to G'MIC's 0..255, as G'MIC-Qt's clampedChannel() (ColorParameter.cpp),
// and a NaN (which G'MIC-Qt's integers never are) as 0: for a color() default, a status value and
// a host's value
static double clampedChannel(double v)
{
	return v > 0. ? std::min(v, 255.) : 0.;
}

static vector<Fave> filterFaves(const vector<Fave>& faves, const vector<int>& faveFilters, const GlobalData* globalDataP,
	FaveMessages messages);

std::unique_ptr<GlobalData> pluginSetup(int pluginIndex, const PluginInfo& pluginInfo)
{
#if defined(cimg_use_fftw3) && !defined(cimg_use_fftw3_singlethread)
	makeFftwThreadSafe();
#endif
	auto globalData = std::make_unique<GlobalData>();
	GlobalData* const globalDataP = globalData.get();
	globalDataP->pluginIndex = pluginIndex;
	globalDataP->pluginInfo = pluginInfo;

	// a copy: the note() parameters are appended to its notes (the description)
	EffectData effectData = pluginGlobalData().filters[globalDataP->pluginIndex].data;

	// (no limit on their number, as in G'MIC-Qt: Transfer Color [Reduced Colors] has 842)
	globalDataP->param.resize(nofPluginParams(effectData));
	globalDataP->param[0] = Parameter(kOfxImageEffectSimpleSourceClipName, "", ParamType::Layer);
	int p = 1;
	for (int i = 0; i < (int)effectData.param.size(); i++) {
		ParamType t = ParamType::Float;
		int flags = 0;
		bool h = false;
		float d1 = 0.f;
		float d2 = 0.f;
		float d3 = 0.f;
		float d4 = 0.f;
		const EffectParameter& param = effectData.param[i];
		std::string name = param.name;
		std::string label = param.label; // (see EffectParameter::label)
		// a filter parameter must not reuse the name of a parameter added below (none does in
		// G'MIC 4.0.7, but a clash would make the host reject the duplicate parameter)
		static const vector<string> reservedNames = [] {
			vector<string> names = { kInputsParam, kLayerTimesGroup, kLayersFromSourceParam, "Command", "Advanced Options",
				kOutputLayerParam, "Resize Mode", kPredictionLimitParam, "Ignore Alpha", kDraftModeParam,
				"Global Random Seed", kAnimateSeedParam, kReproducibleParam, "Log Verbosity", kFaveParam, kRandomizeParam };
			for (int k = 1; k <= kNofLayerInputs; ++k) {
				names.push_back(layerInputName(k));
				names.push_back(layerInputName(k) + kTimeOffsetParamSuffix);
			}
			return names;
		}();
		// (and a sequence generator's: only there, so that other plug-ins keep their names)
		if (std::find(reservedNames.begin(), reservedNames.end(), name) != reservedNames.end() ||
			(effectData.sequence && (name == kSequenceGroup || name == kInputFrameParam || name == kOutputOffsetParam))) {
			name += " (filter)";
			label += " (filter)";
		}
		const std::string& minValue = param.minValue;
		const std::string& maxValue = param.maxValue;
		const std::string& defaultValue = param.defaultValue;
		const std::string& text = param.text;
		const std::string& paramType = param.paramType;
		if (paramType == "color") {
			t = ParamType::Color;
			// the parser's integer channels: one (gray), two (color(R,G): the blue is 0), three or four
			vector<string> r = strSplit(defaultValue, '|');
			if (r.size() == 1) { r.push_back(r[0]); r.push_back(r[0]); } // gray: color(V)
			while (r.size() < 3) r.push_back("0");
			// each channel clamped to 0..255, as G'MIC-Qt's ColorParameter::initFromText(): e.g.
			// Hat Monotile's color(240,220,270,255) is a blue of 255
			const auto channel = [](const string& v) { return (float)clampedChannel(stringToDouble(v)) / kGmicValueScale; };
			d1 = channel(r[0]);
			d2 = channel(r[1]);
			d3 = channel(r[2]);
			// color(R,_G,_B,_A): only pass alpha to G'MIC if the filter declares it
			// (as G'MIC-Qt, alpha only with exactly four channels: of five or more, the parser
			// keeps three)
			flags = (r.size() == 4) ? kParamFlagsColorRGBA : kParamFlagsColorRGB;
			d4 = (flags == kParamFlagsColorRGBA) ? channel(r[3]) : 1.f;
		} else if (paramType == "point") {
			t = ParamType::Point;
			vector<string> r = strSplit(defaultValue, '|'); // drops empty fields: pad below
			while (r.size() < 2) r.push_back("50");
			d1 = (float)stringToDouble(r[0]);
			d2 = (float)stringToDouble(r[1]);
			name = pointDisplayName(name);
		} else {
			d1 = (float)stringToDouble(defaultValue);
			d2 = d1; d3 = d1; d4 = d1;
			if (paramType == "bool") {
				t = ParamType::Bool;
			} else if (paramType == "button") {
				t = ParamType::Button; // (issue #174)
			} else if (paramType == "pointenabled") {
				// enables the removable point before it, see kParamFlagsPointEnabled
				t = ParamType::Bool;
				flags = kParamFlagsPointEnabled;
			} else if (paramType == "choice") {
				t = ParamType::Select;
				// "color" and "point": see above
			} else if (paramType == "value") {
				// (its own flags: a status's value is not unescaped, see setStatusValues)
				h = true;
				t = ParamType::Text;
				flags = kParamFlagsTextValue;
			} else if (paramType == "file") {
				t = ParamType::Text;
				flags = kParamFlagsTextFile;
			} else if (paramType == "fileout") {
				// (a file that the filter writes: see ScratchFolders, issue #314)
				t = ParamType::Text;
				flags = kParamFlagsTextFileOut;
			} else if (paramType == "filein") {
				t = ParamType::Text;
				flags = kParamFlagsTextFileIn;
			} else if (paramType == "float") {
				t = ParamType::Float;
			} else if (paramType == "folder") {
				t = ParamType::Text;
				flags = kParamFlagsTextFolder;
			} else if (paramType == "int") {
				t = ParamType::Int;
			} else if (paramType == "note" || paramType == "link") {
				t = ParamType::Text;
				string note = strRemoveXmlTags(strTrim(text, " \t\r\n'\""));
				strReplace(note, "\\n", "\n");
				effectData.notes += note + '\n';
				flags = kParamFlagsTextLabel;
			} else if (paramType == "text") {
				t = ParamType::Text;
				// text(1,...): multi-line (the parser stores the flag in maxValue)
				flags = (maxValue == "1") ? kParamFlagsTextMultiLine : kParamFlagsTextSingleLine;
			} else if (paramType == "separator") {
				t = ParamType::Separator;
			} else if (paramType == "input") {
				t = ParamType::Layer;
			} else {
				// a type this plug-in doesn't know (e.g. from a newer G'MIC, or a malformed line in
				// ~/.config/gmic; the parser warns): a hidden float, which passes 0 in its slot, so
				// that the later arguments keep their positions
				t = ParamType::Float;
				h = true;
			}
		}
		// a value(...) parameter is a hidden constant argument: its value is the default, which
		// the parser stores in defaultValue (it used to be passed as an empty string)
		const std::string& paramText = (paramType == "value") ? defaultValue : text;
		globalDataP->param[p] = Parameter(
		  name, label, t, (float)stringToDouble(minValue), (float)stringToDouble(maxValue), d1, d2, d3, d4, paramText);
		globalDataP->param[p].flags = flags;
		globalDataP->param[p].optionLabels = param.optionLabels;
		// "~": as G'MIC-Qt, for the types whose randomize() sets a value (a push button has none),
		// in a filter that G'MIC-Qt previews (MainWindow::onRandomizeParameters)
		const bool randomType = t == ParamType::Float || t == ParamType::Int || t == ParamType::Select ||
			(t == ParamType::Bool && flags != kParamFlagsPointEnabled) || t == ParamType::Color || t == ParamType::Point ||
			paramType == "text";
		globalDataP->param[p].random = param.random && randomType && !h && !effectData.noPreview && !effectData.command.empty();
		// as G'MIC-Qt, "_0" hides the parameter and "_1" disables it (a hidden one still passes its value)
		if (h || param.visibility == EffectParameter::Visibility::Hidden) {
			globalDataP->param[p].displayStatus = DisplayStatus::Hidden;
		} else if (param.visibility == EffectParameter::Visibility::Disabled) {
			globalDataP->param[p].displayStatus = DisplayStatus::Disabled;
		}
		if (t == ParamType::Point) globalDataP->param[p].pointHandle = param.pointHandle;
		// the status changes it at run time (issue #173): not the always hidden ones, nor the points
		// and their checkboxes, which stay visible (see gmic_parse_single), nor the separators,
		// which are only a layout hint
		globalDataP->param[p].followsStatus = effectData.dynamicVisibility && !h && paramType != "point" &&
			paramType != "pointenabled" && paramType != "separator";
		if (param.splitPreview) { // (see markSplitPreviewParams)
			globalDataP->param[p].draftModeOnly = true;
			globalDataP->param[p].hint = "Used by the filter's preview only, as in G'MIC-Qt: "
				"turn on Preview/Draft Mode (Advanced Options) to see it. Natron's viewer wipe also "
				"compares the input and the result.";
		}
		if (paramType == "button") {
			// (a preview of the full image, "*", runs on the input at full size: see pluginRunStatus)
			const bool fullImage = effectData.previewFactor == EffectData::PreviewFactor::FullImage;
			globalDataP->param[p].hint = string("Runs the filter's preview command once with this button pressed, on the input") +
				(fullImage ? "" : " scaled down to at most 512 pixels") + ", then sets the parameters that the filter "
				"changes in that run, as G'MIC-Qt does after a click. Renders get 0 for it.";
		}
		if (paramType == "pointenabled") {
			globalDataP->param[p].hint = (param.removable < 0) ?
				"Use the point above. Off by default, since G'MIC-Qt starts with this point removed. "
				"When off, the filter gets nan,nan for the point, as for a point removed in G'MIC-Qt." :
				"Use the point above. When off, the filter gets nan,nan for the point, as for a point removed in G'MIC-Qt.";
		}
		p++;
	}
	globalDataP->nofFilterParams = p - 1;
	globalDataP->statusOnEdit = effectData.statusOnEdit;

	if (effectData.multiLayer) {
		const int nofLayers = nofLayerInputs(effectData);
		for (int k = 1; k <= nofLayers; ++k) {
			globalDataP->param[p] = Parameter(layerInputName(k), "", ParamType::Layer);
			++p;
		}
		// Inputs (issue #289), G'MIC-Qt's "Input layers": Active by default, as G'MIC-Qt's default
		// for a filter that declares no input mode (those that the parser's text rules find), the
		// layers for those that declare them ("*" All, "+" Active and below). Saved projects
		// without it get its default. A choice is not animated (see describeInContext).
		const bool layersByDefault = effectData.declaredAll || effectData.activeAndBelow;
		globalDataP->inputsParam = p;
		globalDataP->param[p] = Parameter(kInputsParam, "", ParamType::Select, 0, kInputsLayers,
			(float)(layersByDefault ? kInputsLayers : kInputsActive), 0, 0, 0,
			effectData.activeAndBelow ? "Active|Active and below" : "Active|All");
		globalDataP->param[p].hint = effectData.activeAndBelow ?
			"The images that the filter gets, as G'MIC-Qt's Input layers. Active: Source alone (Layer -1 is "
			"ignored, and hidden on Natron). Active and below: Source and Layer -1, as G'MIC-Qt's active layer and "
			"the one below it." :
			"The images that the filter gets, as G'MIC-Qt's Input layers. Active: Source alone (the layer inputs are "
			"ignored, and hidden on Natron). All: Source, then the layer inputs, up to the first unconnected one.";
		++p;
		// Layer times (issue #63). Placed before Command, so that the PARAM_* indices of the
		// trailing parameters don't change. The defaults (no layer from Source, offsets 0) give the
		// behaviour of the plug-ins without these parameters, also for the saved projects, which
		// don't store them. Not animated: the frames needed are given to the host for a render time.
		// Integer parameters with flags 1 are not animated (see describeInContext).
		globalDataP->param[p] = Parameter(kLayerTimesGroup, "", ParamType::TopicStart);
		globalDataP->param[p].flags = 1; // closed
		++p;
		globalDataP->param[p] = Parameter(kLayersFromSourceParam, "", ParamType::Int, 0, nofLayers, 0, 0, 0, 0, "");
		globalDataP->param[p].flags = 1;
		globalDataP->param[p].hint = "Number of layer inputs taken from Source instead of their own input: "
			"Layer -1 to Layer -N are then Source at the render time plus their time offset, e.g. the "
			"previous frames with offsets -1, -2... (set when N is raised, for offsets still at 0). 0: off.";
		++p;
		for (int k = 1; k <= nofLayers; ++k) {
			globalDataP->param[p] = Parameter(layerInputName(k) + kTimeOffsetParamSuffix, "", ParamType::Int, -1000, 1000, 0, 0, 0, 0, "");
			globalDataP->param[p].flags = 1;
			globalDataP->param[p].hint = "Frame offset of " + layerInputName(k) + ": its image is fetched at "
				"the render time plus this offset (-1: the previous frame). Source is always at the render time.";
			++p;
		}
		globalDataP->param[p] = Parameter(kLayerTimesGroup, "", ParamType::TopicEnd);
		++p;
	}
	if (effectData.sequence) {
		// Sequence generators (issue #255): the filter runs at Input Frame, and its results are the
		// frames from Input Frame + Output Offset (see pluginIsSequence). Placed before Command, as
		// the layer times. Not animated: one run gives every frame (integer parameters with flags 1
		// are not animated, see describeInContext). Input Frame defaults to 1, the first frame of a
		// Natron project.
		globalDataP->param[p] = Parameter(kSequenceGroup, "", ParamType::TopicStart);
		++p;
		globalDataP->param[p] = Parameter(kInputFrameParam, "", ParamType::Int, -1000000, 1000000, 1, 0, 0, 0, "");
		globalDataP->param[p].flags = 1;
		globalDataP->param[p].hint = "The frame of Source (and of the layer inputs) that the filter runs on, once for all "
			"the frames of the sequence. The filter's parameters are also read at this frame.";
		++p;
		globalDataP->param[p] = Parameter(kOutputOffsetParam, "", ParamType::Int, -1000000, 1000000, 0, 0, 0, 0, "");
		globalDataP->param[p].flags = 1;
		globalDataP->param[p].hint = "Where the sequence starts, in frames from Input Frame: its first frame is at Input "
			"Frame + Output Offset (e.g. 10: 10 frames after Input Frame). The output is transparent black before and "
			"after the sequence. Changing it doesn't run the filter again while its results are kept (see Output Layer).";
		++p;
		globalDataP->param[p] = Parameter(kSequenceGroup, "", ParamType::TopicEnd);
		++p;
	}
	// Not read: a filter with no command passes Source through (pluginPassesSourceThrough). Hidden
	// on every plug-in; kept because PARAM_COMMAND, the bound of the filter's own parameters in
	// gmicCommand, and the other PARAM_* macros count from the end of the table.
	globalDataP->param[p] = Parameter("Command", "", ParamType::Text, 0, 0, 0, 0, 0, 0, "-blur 2");
	globalDataP->param[p].displayStatus = DisplayStatus::Hidden;
	++p;
	globalDataP->param[p] = Parameter("Advanced Options", "", ParamType::TopicStart);
	globalDataP->param[p].flags = 1;
	++p;
	// "Frame" is added at the end (issue #65): the choice is saved as its index (and label in
	// Natron), so the other options keep their meaning in saved projects
	static constexpr std::array<const char*, kOutputLayerFrame + 1> kOutputLayerOptions = {
		"Merged", "Layer 0", "Layer -1", "Layer -2", "Layer -3", "Layer -4", "Layer -5", "Layer -6", "Layer -7", "Layer -8", "Layer -9", "Frame" };
	static_assert(std::string_view(kOutputLayerOptions[kOutputLayerMerged]) == "Merged", "kOutputLayerMerged is the index of \"Merged\"");
	static_assert(std::string_view(kOutputLayerOptions[kOutputLayerFrame]) == "Frame", "kOutputLayerFrame is the index of \"Frame\"");
	string outputLayerOptions;
	for (const char* option : kOutputLayerOptions) {
		outputLayerOptions += (outputLayerOptions.empty() ? "" : "|") + string(option);
	}
	// Merged, the default (issue #207): the results composited by G'MIC's gui_merge_layers, which
	// approximates what GIMP shows of the separate layers that G'MIC-Qt's Apply gives it. With
	// "Layer 0", the default before, the filters that add a layer (Light Leaks, Rooster...) output
	// only that layer
	// (a sequence generator: Frame, its sequence, see pluginIsSequence)
	globalDataP->param[p] = Parameter(kOutputLayerParam, "", ParamType::Select, 0, kOutputLayerFrame,
		effectData.sequence ? kOutputLayerFrame : kOutputLayerMerged, 0, 0, 0, outputLayerOptions);
	globalDataP->param[p].hint = "The image of the G'MIC results to output. Merged, the default: all the results composited into one "
		"image, as GIMP shows them after G'MIC-Qt's Apply. "
		"Layer 0, Layer -1...: one result, counted from the top of the stack as in G'MIC-Qt (Layer 0 is the first). "
		"The filters that split an image into layers (e.g. Channels to Layers) give the image back when Merged: pick "
		"Layer 0, Layer -1... to see one layer, or Frame to play them over time. If G'MIC can't merge the results, "
		"Merged outputs Layer 0, with a warning. "
		"Frame: the result whose number is the frame number minus the first frame of Source, modulo the number of "
		"results, for the filters that make several frames in one run (often set by a number of frames or layers "
		"among their parameters). The results are kept in memory, so that the next frames "
		"don't run the filter again while its inputs and parameters stay the same (up to 1/8 of the memory, 1 to 4 GiB, "
		"or OFX_GMIC_FRAME_CACHE_MB megabytes). Each run computes all the results before one is picked or kept, so "
		"it needs the memory of all of them whatever that limit (e.g. 512 HD frames take about 17 GB): the filter's "
		"own number of frames sets it. The node's frame range is Source's: for a still image, extend it "
		"upstream to the number of results (e.g. with a FrameRange node).";
	if (effectData.sequence) {
		globalDataP->param[p].hint = "The image of the G'MIC results to output. Frame, the default: the sequence, result k "
			"at frame Input Frame + Output Offset + k, transparent black before and after it; the node's frame range is "
			"the sequence's. The results are kept in memory (up to 1/8 of the memory, 1 to 4 GiB, or "
			"OFX_GMIC_FRAME_CACHE_MB megabytes), so that the filter runs once while its inputs and parameters stay the "
			"same; past that limit, it runs again for each frame. "
			"Merged: all the results composited into one image, as GIMP shows them after G'MIC-Qt's Apply. "
			"Layer 0, Layer -1...: one result, counted from the top of the stack as in G'MIC-Qt. These are the same at "
			"every frame.";
	}
	++p;
	// (issue #175) "Dynamic", the default, outputs the result at its own size and position, as
	// G'MIC-Qt does (the region of definition, see pluginResultGeometry); "Fixed (Inplace)" keeps
	// Source's rectangle, a result of another size placed as with Dynamic, then cropped or padded
	// (#238; it was resized to Source's size in both modes before #175). The option indices and
	// labels are kept for saved projects.
	globalDataP->param[p] = Parameter(kResizeModeParam, "", ParamType::Select, 0, 5, kResizeModeDynamic, 0, 0, 0, "Fixed (Inplace)|Dynamic|Downsample 1/2|Downsample 1/4|Downsample 1/8|Downsample 1/16");
	globalDataP->param[p].hint = "Dynamic: the output has the result's size and position, e.g. larger for a frame or a rotation, "
		"smaller for a crop, as in G'MIC-Qt; a result that the filter doesn't place keeps Source's bottom-left corner. "
		"Fixed (Inplace): the output keeps Source's size; a result of another size is placed as with Dynamic, then "
		"cropped or padded. Downsample 1/N: the filter runs on the inputs downsampled N times, faster, "
		"each keeping its place relative to Source, and the result, scaled back by N, is placed as with Fixed (Inplace).";
	++p;
	// (issue #228) not animated: the region of definition action reads it at its own time
	globalDataP->param[p] = Parameter(kPredictionLimitParam, "", ParamType::Float, 0, 3600, 0, 0, 0, 0, "");
	globalDataP->param[p].animates = false;
	globalDataP->param[p].displayMaxValue = 600; // (the useful values; 3600 is the hard maximum)
	globalDataP->param[p].hint = "Resize Mode Dynamic: the most time, in seconds, that the plug-in may spend running the filter "
		"on test images to find the result's size and position, which the host needs before the render. "
		"In Natron's GUI, the interface can freeze for up to this time after each edit of the node. Past it, the "
		"output keeps Source's size: that render is cropped or padded, and the other frames with the same settings "
		"get the result's size. 0: automatic, 10 s in an interactive host, 30 min in a background render "
		"(NatronRenderer); in a background render, a larger value raises the limit, a smaller one doesn't lower it. "
		"Raise it for a slow filter whose output is cropped.";
	++p;
	globalDataP->param[p] = Parameter("Ignore Alpha", "", ParamType::Bool, 0, 1, 0, 0, 0, 0, "");
	globalDataP->param[p].hint = "Run the filter on the RGB channels only, then give the inputs' alpha back to the results. "
		"Gray or RGB results of another size than the input (frames, rotation, crop, resize...) are opaque. "
		"An input that the host says is opaque reaches the filter without alpha anyway, as in G'MIC-Qt.";
	++p;
	globalDataP->param[p] = Parameter(kDraftModeParam, "", ParamType::Bool, 0, 1, 0, 0, 0, 0, "");
	if (effectData.command == effectData.preview_command) {
		globalDataP->param[p].displayStatus = DisplayStatus::Hidden;
	}
	++p;
	// Reproducibility (issue #44): -srand seeds G'MIC's process-global random generator, which
	// concurrent G'MIC runs share (other instances or frames: the effect is instance-safe; runs are
	// not serialised, by design). Within a run, the local patches and hot fixes (gmic_sources.txt,
	// gmic_hotfixes.gmic; issues #44, #396, #405, #408, #409, #410) make the results independent of
	// thread scheduling, and, with Reproducible Results (plasma: always), of the number of threads;
	// G'MIC's parallel command still varies.
	globalDataP->param[p] = Parameter("Global Random Seed", "", ParamType::Int, 0, 1<<24, 0, 0, 0, 0, "");
	globalDataP->param[p].hint = "Seed of the random numbers used by the filter. For most filters, results are reproducible "
		"for a given seed and number of OpenMP threads; filters using patch matching with Reproducible Results off, "
		"or G'MIC's parallel command, and concurrent renders, can still vary. The number of threads depends on the host and on the renders "
		"running at once: set the OMP_NUM_THREADS environment variable for a fixed one.";
	++p;
	globalDataP->param[p] = Parameter(kAnimateSeedParam, "", ParamType::Bool, 0, 1, 0, 0, 0, 0, "");
	globalDataP->param[p].hint = "Add the frame number to the Global Random Seed, so that the random numbers change "
		"from frame to frame (reproducibility: see Global Random Seed).";
	++p;
	// (issues #396, #409) patches/gmic-matchpatch-grid.sh: G'MIC's variable _matchpatch_grid,
	// kReproducibleGrid when on: patch matching in a grid of tiles and the math parser's merge() in
	// fixed chunks; 0 when off: CImg's own parallel code (faster for some filters, e.g. Stylize,
	// whose results then vary from render to render). The hint holds for either default.
	globalDataP->param[p] = Parameter(kReproducibleParam, "", ParamType::Bool, 0, 1, kReproducibleDefault ? 1 : 0, 0, 0, 0, "");
	globalDataP->param[p].hint = "On, the filters that use patch matching or combine results computed by several "
		"threads (e.g. Stylize) give the same result at each render, whatever the number of threads (see Global "
		"Random Seed), unless other G'MIC renders run at the same time; their renders are up to about 8 % slower. "
		"Off, patch matching gives a different result at each render on a multi-core machine, and the filters that "
		"combine results computed by several threads change with the number of threads.";
	++p;
	// (see verbosityLevel; the options are unchanged: strSplit drops the empty field that the
	// text used to end with)
	globalDataP->param[p] = Parameter("Log Verbosity", "", ParamType::Select, 0, 3, 0, 0, 0, 0, "Off|Level 1|Level 2|Level 3");
	++p;
	globalDataP->param[p] = Parameter("Advanced Options", "", ParamType::TopicEnd);
	++p;
	assert(p == (int)globalDataP->param.size());
	globalDataP->nofParams = p;

	globalDataP->pluginInfo.description = pluginDescription(effectData);
	globalDataP->nofInputs = (int)std::count_if(globalDataP->param.begin(), globalDataP->param.end(),
		[](const Parameter& param) { return param.paramType == ParamType::Layer; });
	const PluginGlobalData& data = pluginGlobalData();
	globalDataP->faves = filterFaves(data.faves, data.faveFilters, globalDataP, FaveMessages::kLogged);
	return globalData;
}

static
const EffectData&
effectDataOf(const GlobalData* globalDataP)
{
    return pluginGlobalData().filters[globalDataP->pluginIndex].data;
}

// Is filter parameter i passed to G'MIC (one argument, of one or more values)? Not the notes and
// links, separators, and the checkboxes of removable points (see kParamFlagsPointEnabled): the
// parameters that G'MIC-Qt passes (AbstractParameter::isActualParameter()).
static bool isGmicArgument(const GlobalData* globalDataP, int i)
{
	switch (globalDataP->param[i].paramType) {
	case ParamType::Int:
	case ParamType::Select:
	case ParamType::Float:
	case ParamType::Color:
	case ParamType::Point:
	case ParamType::Button: // (0, except in the run of a press: see gmicArgument)
		return true;
	case ParamType::Bool:
		return globalDataP->param[i].flags != kParamFlagsPointEnabled;
	case ParamType::Text:
		return globalDataP->param[i].flags != kParamFlagsTextLabel;
	default:
		return false;
	}
}

// A decimal number of a status value, as G'MIC-Qt reads it (QString::toFloat(), toInt()), '.' as
// decimal point whatever the locale, blanks around it allowed (parseDecimal). integer: digits
// only, with an optional sign, within int; else within float.
static bool statusNumber(const string& text, bool integer, double& v)
{
	const std::optional<double> n = parseDecimal(text, integer ? DecimalSyntax::SignedInteger : DecimalSyntax::SignedDecimal);
	if (!n) return false;
	v = *n;
	if (integer) {
		return v >= (double)std::numeric_limits<int>::min() && v <= (double)std::numeric_limits<int>::max();
	}
	return std::fabs(v) <= (double)std::numeric_limits<float>::max();
}

// The G'MIC argument of a text, file, folder or value() parameter whose value is s, quoted as
// G'MIC-Qt's quotedString() quotes each of them: only the double quotes that are not escaped yet
// are escaped (or a text containing one, e.g. G'MIC code, ends the argument early); backslashes
// and newlines are kept. G'MIC's parser keeps a backslash and the character after it, unless that
// is one of $ { } , " or a space, so a Windows path ("C:\Users\me") reaches the filter as it is,
// and a status that gives it back gives the same path; a text's escape sequences are left to the
// filter ("\251" is a ©), and a "#" comment in multi-line G'MIC code ends at its line
static string quotedArgument(string s)
{
	strReplace(s, "\r\n", "\n");
	strReplace(s, "\r", "\n");
	string q;
	bool escaped = false;
	for (size_t k = 0; k < s.size(); ++k) {
		if (escaped) {
			escaped = false;
		} else if (s[k] == '\\') {
			escaped = true;
		} else if (s[k] == '"') {
			q += '\\';
		}
		q += s[k];
	}
	// a trailing odd backslash ("C:\") would escape the closing quote and run into the next
	// argument: double it, as G'MIC-Qt's escapeUnescapedQuotes() does. The parser keeps both, so
	// the filter gets "C:\\", and a status that gives it back turns the value into "C:\\" once;
	// that even count is then stable
	if (escaped) q += '\\';
	return "\"" + q + "\"";
}

// The filter parameters passed to G'MIC, in order (isGmicArgument): the parameters of the
// filter's own come first, the layers and their times follow
static vector<int> gmicArguments(const GlobalData* globalDataP)
{
	const int nofFilterParams = std::min((int)effectDataOf(globalDataP).param.size(), PARAM_COMMAND - 1);
	vector<int> args;
	for (int i = 1; i <= nofFilterParams; i++) {
		if (isGmicArgument(globalDataP, i)) args.push_back(i);
	}
	return args;
}

// Is filter parameter i, a point, removable (issue #79)? Its checkbox (kParamFlagsPointEnabled)
// is then parameter i + 1.
static bool isRemovablePoint(const GlobalData* globalDataP, int i)
{
	return globalDataP->param[i].paramType == ParamType::Point && i + 1 < PARAM_COMMAND &&
		globalDataP->param[i + 1].paramType == ParamType::Bool && globalDataP->param[i + 1].flags == kParamFlagsPointEnabled;
}

// Is parameter i a text() (the flags that pluginSetup gives it: single-line or multi-line)?
static bool isTextParam(const GlobalData* globalDataP, int i)
{
	const Parameter& par = globalDataP->param[i];
	return par.paramType == ParamType::Text &&
		(par.flags == kParamFlagsTextSingleLine || par.flags == kParamFlagsTextMultiLine);
}

// Sets the values of sequenceData that the status of a run of the filter's preview command
// gives, as G'MIC-Qt's FilterParametersWidget::setValues() (only if there is one value per
// argument, else nothing changes) and each parameter's setValue() (FilterParameters/*Parameter.cpp)
// apply them: an empty value ("{}", or "{}_1" with a visibility) leaves the parameter as it is,
// whatever its type (issue #231); the values of a fave (fromStatus false, issue #185) are a
// status's, but for an empty value, which they give each parameter as G'MIC-Qt's setValue() does
// (an empty text, a bool off; the others can't read it, and keep their value); a value that it
// can't read leaves the parameter's own; a text() decodes the escape sequences of a status's
// value (\n, \t, \\, \"..., textUnescaped), as of its default (issue #254, G'MIC-Qt's
// TextParameter::setValueFromGmicStatus()), but not of a fave's, and a file(), folder() or
// value() takes it as it is (G'MIC-Qt's setValue()); an int or float is clamped to the
// parameter's range, as by G'MIC-Qt's spin box; a choice outside its options, or a color that is
// not 3 or 4 values or has a channel that is not an integer, is ignored; a bool is on for "1"
// only; a button is left as it is.
// Visibilities are not applied. False if the status doesn't apply (an empty status, or another
// number of values).
static bool setStatusValues(const std::vector<std::string>& status, const GlobalData* globalDataP, SequenceData* sequenceDataP,
	std::map<int, double>* exact = nullptr, bool fromStatus = true)
{
	if (status.empty()) return false;
	const vector<int> args = gmicArguments(globalDataP);
	if (status.size() != args.size()) {
		// (render_plugins.py fails a render whose log has "the preview's status has": keep it)
		gmicLog("G'MIC: %s: the preview's status has %u values, for %u parameters: ignored\n",
		        effectDataOf(globalDataP).name.c_str(), (unsigned int)status.size(), (unsigned int)args.size());
		return false;
	}
	for (size_t a = 0; a < args.size(); ++a) {
		const int i = args[a];
		const Parameter& par = globalDataP->param[i];
		const string& value = status[a];
		// G'MIC-Qt's status2StringList(): a null string, which setValues() skips
		if (value.empty() && fromStatus) continue;
		float* const fv = sequenceDataP->floatValue[i].data();
		double v = 0.;
		switch (par.paramType) {
		case ParamType::Int:
			if (statusNumber(value, true, v)) {
				fv[0] = (float)(int)std::min(std::max(v, (double)par.minValue), (double)par.maxValue);
			}
			break;
		case ParamType::Select:
			if (statusNumber(value, true, v) && v >= 0. && v <= (double)par.maxValue) {
				fv[0] = (float)(int)v;
			}
			break;
		case ParamType::Bool:
			// BoolParameter::setValue(): true only for "1" ("true", "2"... are false)
			fv[0] = (value == "1") ? 1.f : 0.f;
			break;
		case ParamType::Button:
			// left as it is: renders get 0 for a button, as G'MIC-Qt's Apply, which clears the
			// buttons first (MainWindow::processImage(), clearButtonParameters()); a status that
			// gives "1" (ButtonParameter::setValue()) would only press it for G'MIC-Qt's next run
			break;
		case ParamType::Float:
			if (statusNumber(value, false, v)) {
				const double clamped = std::min(std::max(v, (double)par.minValue), (double)par.maxValue);
				fv[0] = (float)clamped;
				if (exact) (*exact)[i] = clamped;
			}
			break;
		case ParamType::Text:
			sequenceDataP->textValue[i] = (fromStatus && isTextParam(globalDataP, i)) ? textUnescaped(value) : value;
			break;
		case ParamType::Color: {
			const vector<string> c = strSplitKeepEmpty(value, ',');
			if (c.size() != 3 && c.size() != 4) break;
			// as ColorParameter::setValue(): nothing changes unless each channel it reads is an
			// integer, then each is clamped to 0..255. The alpha is read for a color with alpha
			// only: elsewhere a fourth value is ignored, and a color without one is opaque (the
			// plug-in's colors are in 0..1)
			const size_t channels = (c.size() == 4 && par.flags == kParamFlagsColorRGBA) ? 4 : 3;
			int rgba[4] = { 0, 0, 0, 255 };
			bool valid = true;
			for (size_t k = 0; k < channels && valid; ++k) {
				valid = statusNumber(c[k], true, v);
				rgba[k] = (int)clampedChannel(v);
			}
			if (!valid) break;
			for (int k = 0; k < 4; ++k) {
				fv[k] = (float)rgba[k] / kGmicValueScale;
			}
		} break;
		case ParamType::Point: {
			const vector<string> c = strSplitKeepEmpty(value, ',');
			if (c.size() == 2) {
				// each coordinate that is a number (not "nan") moves the point; "nan,nan" removes a
				// removable point (its checkbox goes off), anything else puts it back
				bool nan[2];
				for (int k = 0; k < 2; ++k) {
					nan[k] = strLowercase(c[k]) == "nan";
					if (!nan[k] && statusNumber(c[k], false, v)) fv[k] = (float)v;
				}
				if (isRemovablePoint(globalDataP, i)) {
					sequenceDataP->floatValue[i + 1][0] = (nan[0] && nan[1]) ? 0.f : 1.f;
				}
			}
		} break;
		default:
			break;
		}
	}
	return true;
}

// Is parameter i a folder() (the flags that pluginSetup gives it)?
static bool isFolderParam(const GlobalData* globalDataP, int i)
{
	return globalDataP->param[i].paramType == ParamType::Text && globalDataP->param[i].flags == kParamFlagsTextFolder;
}

// Is parameter i a fileout(), a file that the filter writes (the flags that pluginSetup gives it)?
static bool isFileOutParam(const GlobalData* globalDataP, int i)
{
	return globalDataP->param[i].paramType == ParamType::Text && globalDataP->param[i].flags == kParamFlagsTextFileOut;
}

// The folder of folder() parameter i, as the filter gets it (UTF-8): the user's, or the home
// folder if it is empty, as in G'MIC-Qt (FolderParameter::setValue(), with Settings'
// FolderParameterDefaultValue), with '/' as Qt gives it; empty if there is none.
static string userFolder(const SequenceData* sequenceDataP, int i)
{
	string folder = sequenceDataP->textValue[i];
	if (folder.empty()) {
		folder = homeFolder();
		std::replace(folder.begin(), folder.end(), '\\', '/');
	}
	return folder;
}

// the copy of folder() parameter i in a measuring run's temporary folder (see ScratchFolders)
static string scratchCopyOf(const string& scratchFolder, int i)
{
	return scratchFolder + "/folder-" + std::to_string(i);
}

// at most this many files, of at most this many bytes in all, are copied from a folder()
// parameter's folder for a measuring run (ScratchFolders)
static constexpr size_t kScratchCopyFiles = 256;
static constexpr std::uintmax_t kScratchCopyBytes = 64u << 20;

// The files of folder() parameter i that a measuring run gets a copy of (see ScratchFolders):
// those directly in the user's folder, not its subfolders. None for an empty parameter, the home
// folder (its files are the user's own, e.g. credentials, and no filter sizes a result from
// them). tooLarge, and no file, past kScratchCopyFiles or kScratchCopyBytes: the run gets an empty
// copy, as for an output folder that holds many frames. fingerprint: their names and sizes, or
// "too large", for the keys of the probes (probeKey).
struct FolderFiles
{
	std::vector<std::filesystem::path> files;
	string fingerprint;
	bool tooLarge = false;
};

static FolderFiles folderFiles(const SequenceData* sequenceDataP, int i)
{
	namespace fs = std::filesystem;
	FolderFiles r;
	if (sequenceDataP->textValue[i].empty()) return r;
	const fs::path folder = utf8Path(sequenceDataP->textValue[i]);
	if (folder.empty()) return r;
	std::error_code ec;
	std::uintmax_t bytes = 0;
	for (fs::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
		std::error_code fileError;
		if (!it->is_regular_file(fileError) || fileError) continue;
		const std::uintmax_t size = it->file_size(fileError);
		if (fileError) continue;
		bytes += size;
		if (r.files.size() == kScratchCopyFiles || bytes > kScratchCopyBytes) {
			r = FolderFiles();
			r.tooLarge = true;
			r.fingerprint = "too large";
			return r;
		}
		r.files.push_back(it->path());
		const auto name = it->path().filename().u8string(); // (std::u8string in C++20)
		r.fingerprint += string(name.begin(), name.end()) + ' ' + std::to_string(size) + '\n';
	}
	return r;
}

// the fingerprints of the folder() parameters' files (folderFiles), for the keys of the probes:
// a result sized from them is measured again when they change
static string folderFingerprints(const SequenceData* sequenceDataP, const GlobalData* globalDataP)
{
	string f;
	for (int i = 0; i < globalDataP->nofParams; ++i) {
		if (isFolderParam(globalDataP, i)) f += "\nfolder " + std::to_string(i) + ":\n" + folderFiles(sequenceDataP, i).fingerprint;
	}
	return f;
}

// The plug-in's measuring runs of a filter read the user's folders, and never write into them
// (issue #291, maintainer's decisions): the size prediction's probes and the sequence's length
// run (probeRun), whose images are not the render's. The other runs get the folders and files
// that the user chose, as in G'MIC-Qt: a render, the press of a push button (as a click, it may
// export into the user's folder, e.g. Map from Reference's Export), and the runs of the preview
// command for its status (after an edit, pluginRunStatus, and before a render's main command), as
// G'MIC-Qt's preview, which reads the user's input folders (Map from Reference's From Folder) and
// gives its status (a status that gives a folder() back, e.g. Premade Palette's, gives the
// user's); a filter that writes in every run of its preview command writes there too.
// G'MIC doesn't say whether a filter reads a folder() or writes into it (3D Video Conversion has
// one of each). While a measuring run runs, every folder() parameter is a copy of the user's
// folder in a new temporary folder (sequenceData.scratchFolder, scratchCopyOf), only the owner's,
// with the files of folderFiles, so that the run reads what a render reads (a result sized from
// an image in the folder is predicted), and what it writes goes into the copy. A folder with too
// many files (tooLarge, e.g. an output folder of frames) gets an empty copy: a result sized from
// its files is then mispredicted (cropped or padded, with a warning), but a run that only writes
// into it (a sequence's length run) still measures it. A folder that the filter writes into on
// every render changes after each one, and the next prediction runs its probes again. Every
// fileout() is a file of the same name in the temporary folder (issue #314). All of it is removed
// after the run. A filter that only takes a fileout()'s name and writes elsewhere still writes
// there (Gradient [from Curve] writes <GIMP folder>/gradients/<name>.ggr). Nothing for a filter
// without a folder() or fileout() parameter. If the temporary folder can't be made, its path is
// passed anyway, so that a write fails rather than go into the user's folder.
class ScratchFolders
{
public:
	ScratchFolders(SequenceData& sequenceData, const GlobalData* globalDataP)
		: _sequenceData(sequenceData)
	{
		bool hasScratchParam = false;
		for (int i = 0; i < globalDataP->nofParams && !hasScratchParam; ++i) {
			hasScratchParam = isFolderParam(globalDataP, i) || isFileOutParam(globalDataP, i);
		}
		if (!hasScratchParam || !sequenceData.scratchFolder.empty()) return; // (none, or an outer run's)
		std::error_code ec;
		const std::filesystem::path tmp = std::filesystem::temp_directory_path(ec);
		static std::atomic<unsigned long> counter{ 0 };
		static const unsigned long seed = std::random_device{}();
		// (a new name until one is free: another process may have the same seed)
		for (int attempt = 0; attempt < 100 && !ec && !_made; ++attempt) {
			_path = tmp / ("openfx-gmic-" + std::to_string(seed) + "-" + std::to_string(counter++));
			_made = std::filesystem::create_directory(_path, ec) && !ec;
		}
		// (the copies of the user's files: only for the user, also in a shared /tmp)
		if (_made) std::filesystem::permissions(_path, std::filesystem::perms::owner_all, std::filesystem::perm_options::replace, ec);
		_active = true;
		if (!_made) {
			gmicLog("openfx-gmic: could not make a temporary folder for the folder parameters of a measuring run\n");
			// (a relative path in no folder: a write there fails)
			_sequenceData.scratchFolder = "openfx-gmic-no-temporary-folder/none";
			return;
		}
		const auto u8 = _path.u8string(); // (std::u8string in C++20)
		string path(u8.begin(), u8.end());
		std::replace(path.begin(), path.end(), '\\', '/');
		_sequenceData.scratchFolder = path;
		for (int i = 0; i < globalDataP->nofParams; ++i) {
			if (isFolderParam(globalDataP, i)) copyFolder(folderFiles(&sequenceData, i), utf8Path(scratchCopyOf(path, i)));
		}
	}
	// a folder() parameter has too many files to copy (see above)
	bool tooLarge() const { return _tooLarge; }
	~ScratchFolders()
	{
		if (!_active) return;
		_sequenceData.scratchFolder.clear();
		if (!_made) return;
		std::error_code ec;
		std::filesystem::remove_all(_path, ec); // (noexcept with ec)
		if (ec) gmicLog("openfx-gmic: could not remove the temporary folder of a measuring run (%s)\n", ec.message().c_str());
	}
	ScratchFolders(const ScratchFolders&) = delete;
	ScratchFolders& operator=(const ScratchFolders&) = delete;

private:
	// makes the folder copy, with the files of folder (none if it is tooLarge). The copies are
	// writable: a read-only one would stop remove_all on Windows (libstdc++)
	void copyFolder(const FolderFiles& folder, const std::filesystem::path& copy)
	{
		namespace fs = std::filesystem;
		_tooLarge = _tooLarge || folder.tooLarge;
		std::error_code ec;
		fs::create_directory(copy, ec);
		if (ec) return;
		for (const fs::path& file : folder.files) {
			// (a file that can't be copied, e.g. removed meanwhile, is left out)
			const fs::path to = copy / file.filename();
			if (fs::copy_file(file, to, ec)) fs::permissions(to, fs::perms::owner_read | fs::perms::owner_write, fs::perm_options::add, ec);
		}
	}

	SequenceData& _sequenceData;
	std::filesystem::path _path;
	bool _made = false; // _path was made (and is removed)
	bool _active = false; // this object set _sequenceData.scratchFolder
	bool _tooLarge = false; // (see tooLarge)
};

// The G'MIC argument of filter parameter i (isGmicArgument), from its value in sequenceData.
static string gmicArgument(const SequenceData* sequenceDataP, const GlobalData* globalDataP, int i)
{
	const Parameter& par = globalDataP->param[i];
	const float* const fv = sequenceDataP->floatValue[i].data();
	switch (par.paramType) {
	case ParamType::Int:
	case ParamType::Select:
	case ParamType::Bool:
	case ParamType::Button: // 0, except in the run of a press (pluginRunStatus)
		return std::to_string((int)fv[0]);
	case ParamType::Float:
		return floatToString(fv[0]);
	case ParamType::Text: {
		const string& text = sequenceDataP->textValue[i];
		// a folder() in one of the plug-in's measuring runs: its copy in their temporary folder; a
		// fileout(): a file of the same name in it, empty if the user's is (ScratchFolders)
		if (!sequenceDataP->scratchFolder.empty()) {
			if (isFolderParam(globalDataP, i)) return quotedArgument(scratchCopyOf(sequenceDataP->scratchFolder, i));
			if (isFileOutParam(globalDataP, i) && !text.empty()) {
				const size_t slash = text.find_last_of("/\\");
				const string name = slash == string::npos ? text : text.substr(slash + 1);
				return quotedArgument(
					sequenceDataP->scratchFolder + "/" + (name.empty() ? string("file") : name));
			}
		}
		return quotedArgument(isFolderParam(globalDataP, i) ? userFolder(sequenceDataP, i) : text);
	}
	case ParamType::Color: {
		// each channel clamped to 0..255, as G'MIC-Qt's colors (a host's color widget may accept a
		// value typed outside 0..1), a NaN as 0
		const auto channel = [](float v) { return floatToString((float)clampedChannel((double)kGmicValueScale * v)); };
		string arg = channel(fv[0]) + "," + channel(fv[1]) + "," + channel(fv[2]);
		if (par.flags == kParamFlagsColorRGBA) arg += "," + channel(fv[3]);
		return arg;
	}
	case ParamType::Point:
		// a removable point that is off: removed, as G'MIC-Qt passes it (issue #79)
		if (isRemovablePoint(globalDataP, i) && sequenceDataP->floatValue[i + 1][0] == 0) return "nan,nan";
		return floatToString(fv[0]) + "," + floatToString(fv[1]);
	default:
		return string();
	}
}

// the filter's command line, with its main or preview command, and the values of sequenceData
static
std::string
gmicCommand(const SequenceData* sequenceDataP, const GlobalData* globalDataP, bool preview)
{
    const EffectData& effectData = effectDataOf(globalDataP);
    string cmd = preview ? effectData.preview_command : effectData.command;

    if (cmd.empty()) {
        // a filter with no command: G'MIC doesn't run (render passes Source through)
        return cmd;
    } else {
        cmd = "-" + strTrim(cmd, " \t\r\n") + " ";
        for (const int i : gmicArguments(globalDataP)) {
            cmd += gmicArgument(sequenceDataP, globalDataP, i) + ",";
        }
        cmd = cmd.substr(0, cmd.size() - 1);
    }
    // (the newlines of text parameters are kept: see quotedArgument)

    return cmd;
}

// Output Layer "Frame" (issue #65): at most that many results (a frame per result, e.g. Spline
// Spirograph makes up to 512 frames, Fade Layers up to 401); the other modes use at most
// kMaxLayers (Layer -9 is the last one that can be picked)
static const int kMaxFrameResults = 1024;
static size_t frameCacheBudget();

static bool outputIsFrame(const SequenceData* sequenceDataP, const GlobalData* globalDataP)
{
	return sequenceDataP->floatValue[PARAM_OUTPUT][0] == (float)kOutputLayerFrame;
}

static int maxResultsOf(const SequenceData* sequenceDataP, const GlobalData* globalDataP)
{
	return outputIsFrame(sequenceDataP, globalDataP) ? kMaxFrameResults : kMaxLayers;
}

// Output Layer "Frame" of a sequence generator (issue #255, see pluginIsSequence): its frames are
// its results from the start of the sequence, none outside them
static bool outputIsSequence(const SequenceData* sequenceDataP, const GlobalData* globalDataP)
{
	return outputIsFrame(sequenceDataP, globalDataP) && effectDataOf(globalDataP).sequence;
}

// Output Layer "Frame": the result of frame (see frameNumberOf) among n > 0 results, [frame mod n],
// or for a sequence generator [frame], none outside [0, n)
static std::optional<size_t> frameResult(long long frame, size_t n, bool sequence)
{
	if (sequence) {
		if (frame < 0 || (unsigned long long)frame >= n) return std::nullopt;
		return (size_t)frame;
	}
	const long long m = (long long)n;
	return (size_t)(((frame % m) + m) % m);
}

// The bound of a pos(x,y) coordinate (imagePosOf, below)
static constexpr long kMaxPos = 1000000;

// _openfx_gmic_frame_select frame,max_results,max_bytes,sequence: if there are more than max_results
// results, or they take more than max_bytes, keeps only result [frame mod N] (frameResult; with
// sequence 1, [frame], and outside [0, N) a 1x1 image named kFrameOutsideName instead), renamed
// kFrameSelectedName + "layout(L),pos(x,y)" (Output Layer "Frame": the results are then not kept,
// see pluginProcess), where L is 1 if the results were a layout (runIsLayout) and x,y is its own
// pos: so that it is placed as if all the results had been kept (issues #253, #267). The run's
// status is then x,y (from _openfx_gmic_frame_pos), not the filter's own: nothing reads the status
// of a Frame run (only Merged sets kMergeFailedStatus).
// _openfx_gmic_frame_pos k: the status is the pos(x,y) of image [k]'s name, read as imagePosOf
// reads the names the plug-in gets (their first MAX_IMAGE_NAME_LENGTH characters, see
// gmic_plugin_call), 0,0 if it has none: its first "pos(", then two of strtol's base-10 integers
// with any one character between them, the second followed by ')', each at most kMaxPos in
// magnitude. (POS_NAMES in tests/user_filters/functional/result_size.py checks that both read the
// same pos.)
// _openfx_gmic_frame_count: replaces the results by one image, N + 1 pixels wide, for N results
// (the sequence's length, see pluginSequenceLength).
static constexpr std::string_view kFrameSelectedName = "openfx_gmic_frame_selected,";
static constexpr std::string_view kFrameOutsideName = "openfx_gmic_frame_selected,outside";
static constexpr std::string_view kFrameSelectedLayout = "layout(1)"; // after kFrameSelectedName
static constexpr std::string_view kFrameSelectCommand =
	"\n_openfx_gmic_frame_pos :\n"
	"  u {nam=name(#$1,256);nam[255]=0;xy=[0,0];ok=0;at=find(nam,[112,111,115,40]);"
	"if(at>=0,at+=4;ok=1;for(ii=0,ii<2&&ok,++ii,"
	"while(nam[at]==32||(nam[at]>=9&&nam[at]<=13),++at);"
	"sgn=1;if(nam[at]==45,sgn=-1;++at,if(nam[at]==43,++at));"
	"beg=at;val=0;while(nam[at]>=48&&nam[at]<=57,val=10*val+nam[at]-48;++at);"
	"xy[ii]=sgn*val;ok=at>beg&&(ii?nam[at]==41:nam[at]!=0&&nam[at]!=41);++at);"
	"ok=ok&&abs(xy[0])<=1000000&&abs(xy[1])<=1000000);ok?xy:[0,0]}\n"
	"\n_openfx_gmic_frame_select :\n"
	"  b=0 repeat $! { b={$b+w#$>*h#$>*d#$>*s#$>*4} }\n"
	"  if $!>$2||$b>$3\n"
	"    if $4&&($1<0||$1>=$!)\n"
	"      rm i 1,1,1,1 nm \"openfx_gmic_frame_selected,outside\"\n"
	"    else\n"
	"      l=0 repeat $! { _openfx_gmic_frame_pos $> px,py=${} if $px||$py l=1 break fi }\n"
	"      k={$4?$1:(($1%$!)+$!)%$!} _openfx_gmic_frame_pos $k px,py=${}\n"
	"      k[$k] nm \"openfx_gmic_frame_selected,layout(\"$l\"),pos(\"$px\",\"$py\")\"\n"
	"    fi\n"
	"  fi\n"
	"\n_openfx_gmic_frame_count :\n"
	"  n=$! rm i {$n+1},1,1,1\n";
// (the G'MIC text above against the constants it repeats)
static_assert(kMaxPos == 1000000 && kFrameSelectCommand.find("abs(xy[0])<=1000000&&abs(xy[1])<=1000000") != std::string_view::npos,
	"kFrameSelectCommand bounds the pos as imagePosOf, by kMaxPos");
static_assert(MAX_IMAGE_NAME_LENGTH == 255 && kFrameSelectCommand.find("nam=name(#$1,256);nam[255]=0;") != std::string_view::npos,
	"kFrameSelectCommand reads the first MAX_IMAGE_NAME_LENGTH characters of a name, as gmic_plugin_call keeps them");
static_assert(kFrameSelectCommand.find("nm \"openfx_gmic_frame_selected,layout(\"$l\")") != std::string_view::npos &&
	kFrameSelectedName == "openfx_gmic_frame_selected," && kFrameSelectedLayout == "layout(1)",
	"kFrameSelectCommand names the result kFrameSelectedName, then layout(1) for a layout");
static_assert(kFrameSelectCommand.find("nm \"openfx_gmic_frame_selected,outside\"") != std::string_view::npos &&
	kFrameOutsideName == "openfx_gmic_frame_selected,outside" && kFrameOutsideName.substr(0, kFrameSelectedName.size()) == kFrameSelectedName,
	"kFrameSelectCommand names a sequence's frame outside the results kFrameOutsideName, a selected result");

// Log Verbosity: Off, Level 1, Level 2, Level 3 (0 to 3), from the parameter's value
static int verbosityLevel(float value)
{
	return std::min(std::max((int)value, 0), 3);
}

// G'MIC's verbosity for a Log Verbosity level: -1 (quiet), 0, 1, or 3 for Level 3, as G'MIC-Qt's
// "Very verbose" output messages ("v 3", commandFromOutputMessageMode in Misc.cpp)
static int gmicVerbosity(int level)
{
	return level >= 3 ? 3 : level - 1;
}

// G'MIC-Qt's OutputMessageMode (GmicQt.h) for a Log Verbosity level, for _output_messages: Quiet
// (0), VerboseConsole (2), VeryVerboseConsole (4, which runs "v 3")
static int outputMessageMode(int level)
{
	return level == 0 ? 0 : (level >= 3 ? 4 : 2);
}

// in the log line of a failed preview-first run (see pluginProcess), which
// tests/functional/render_plugins.py (PREVIEW_FIRST_FAILED) looks for: keep them the same
static const char* const kPreviewFirstFailed = "run before the main command, failed";

// The G'MIC run that a command line is for
enum class GmicRun
{
	kMain, // a render with the main command
	kPreview, // a render with the preview command (Preview/Draft Mode, or a "_none_" main command)
	// the run of the preview command before the main command (see pluginProcess), for the
	// _persistent and the status that it leaves: its results are discarded
	kPreviewState,
	// the run of the preview command that the press of a push button (issue #174), or a user edit
	// of the parameters (issue #173), makes (pluginRunStatus), for its status: as kPreviewState, on
	// a preview-sized image, with G'MIC-Qt's _preview_timeout
	kPress,
};

// the Resize Mode of a render (kResizeModeFixed...)
static int resizeModeOf(const SequenceData* sequenceDataP, const GlobalData* globalDataP)
{
	return (int)sequenceDataP->floatValue[PARAM_RESIZE][0];
}

// N for Resize Mode "Downsample 1/N" (2, 4, 8 or 16: modes 2 to 5), 1 for the other modes
static int downsampleFactorOf(const SequenceData* sequenceDataP, const GlobalData* globalDataP)
{
	const int mode = resizeModeOf(sequenceDataP, globalDataP);
	return mode >= 2 ? 1 << (mode - 1) : 1;
}

// An input's size and offset in pixels scaled by zoom (at most 1: Resize Mode "Downsample 1/N",
// 1/N; a press's preview image), as G'MIC-Qt scales its layers for its zoomed preview: the size
// rounded, at least 1 pixel (issue #311: G'MIC's resize refuses 0) and at most the size
// (CroppedImageListProxy.cpp, scaledSize); the pos(dx,dy) offset truncated
// (GmicProcessor::updateImageNames, clampedToInt), also a negative one (a layer left of or above
// Source; G'MIC-Qt's pattern "pos\((\d*)..." leaves a pos with a negative x unscaled).
static int scaledSize(int size, double zoom)
{
	return (int)std::max(1., std::min(std::round(size * zoom), (double)size));
}
static int scaledOffset(int offset, double zoom)
{
	return (int)(offset * zoom);
}
// Resize Mode "Downsample 1/N" (issue #318): the offset of a result, in the pixels of the
// downsampled inputs, scaled back to Source's resolution by Source's size over its downsampled
// size, as its size is (kUpscaleCommand): truncated, as scaledOffset
static int upscaledOffset(int offset, int size, int downsampled)
{
	return (int)((double)offset * size / downsampled);
}

// G'MIC-Qt's default preview timeout, in seconds (Settings::previewTimeout()), given to the filters
// in _preview_timeout for a press (kPress). G'MIC-Qt only gives it to the filter, which may stop
// itself then (e.g. the standard library's gui_split_preview, through apply_timeout), and applies
// the status of a preview that comes later; the plug-in's run after an edit stops a little after
// it (see pluginRunStatus)
static const int kPreviewTimeout = 16;

// The whole command line: the filter's command (main or preview), with the variables G'MIC-Qt
// defines, the output layer selection, Ignore Alpha, the Resize Mode, verbosity and seed. Sets the
// custom commands of the options: customCommands (the filter file, the filter's #@gui lines, the
// hot fixes for G'MIC bugs, the Ignore Alpha helpers and _openfx_gmic_opaque_resized), which
// must outlive the G'MIC call, and are the same for every GmicRun. status: if not null, the
// status of a run of the preview command before this one (see pluginProcess), whose values the
// arguments get (setStatusValues), as G'MIC-Qt's Apply gets them from its preview (MainWindow.cpp).
// GmicRun::kPreviewState and kPress: the preview command sees the same images and variables as
// with kPreview, but nothing runs after it, so that the status is the filter's own, as in G'MIC-Qt,
// which runs nothing else (the commands that merge, keep, restore the alpha of or resize the
// results could change it: gui_merge_layers sets it).
static
std::string
fullCommand(const SequenceData* sequenceDataP, const GlobalData* globalDataP, GmicInstanceData* instanceDataP, unsigned int nofImages, GmicRun run, string& customCommands,
            const std::vector<std::string>* status = nullptr)
{
	// the filter file, if the filters come from one (a user file or G'MIC's update file; after the
	// built-in stdlib, which G'MIC loads first: its definitions replace the built-in ones, as in
	// G'MIC-Qt), the filter's #@gui lines, and the hot fixes for G'MIC bugs (gmic_hotfixes.gmic,
	// after the file: those that still fit its definitions, see gmicGetHotfixes), on every run
	const PluginGlobalData& data = pluginGlobalData();
	// (a newline after the user's file ends its last line, if the file doesn't, so that the next
	// definition starts on a line of its own; a '\' at the end of the file's last command line
	// still continues it into the next definition, as in G'MIC-Qt, since G'MIC skips the blank and
	// comment lines in between. The filter's #@gui lines are comments for G'MIC, which the file
	// already holds)
	static const string kNoLines;
	const string& filterLines = data.filterFile ? kNoLines : data.filters[globalDataP->pluginIndex].guiLines;
	customCommands.clear();
	// (and the few helper commands added below)
	customCommands.reserve(data.userCommands.size() + filterLines.size() + data.hotfixes.size() + 4096);
	customCommands += data.userCommands;
	if (!data.userCommands.empty()) {
		customCommands += '\n';
	}
	customCommands += filterLines;
	customCommands += '\n';
	customCommands += data.hotfixes;
	customCommands += kOpaqueResizedCommand;
	customCommands += kUpscaleCommand;
	customCommands += kMergeLayersCommand;
	const bool isPreview = run != GmicRun::kMain;
	string cmd;
	if (status) {
		// the arguments get the values of the preview's status (a copy: the other values of the
		// render stay its own)
		SequenceData values = *sequenceDataP;
		setStatusValues(*status, globalDataP, &values);
		cmd = gmicCommand(&values, globalDataP, isPreview);
	} else {
		cmd = gmicCommand(sequenceDataP, globalDataP, isPreview);
	}

	// Ignore Alpha: the alpha channels of all the images are split off and stored, the command runs
	// on all the RGB images at once (multi-input filters see every layer, extra results are kept),
	// then the results of the same size get the alpha back (see kIgnoreAlphaCommands: results of
	// another size are opaque). The command stays at the top level, as with Ignore Alpha off and in
	// G'MIC-Qt: inside a custom command, $1, $*, $#... in text parameters would be substituted, and
	// apply_channels processed the images one by one, keeping a single result for each.
	const bool render = run == GmicRun::kMain || run == GmicRun::kPreview;
	if (sequenceDataP->floatValue[PARAM_NOALPHA][0] > 0.f) {
		customCommands += kIgnoreAlphaCommands;
		cmd = "-_openfx_gmic_alpha_split " + cmd + (render ? " -_openfx_gmic_alpha_restore" : "");
	}

	if (render && sequenceDataP->floatValue[PARAM_OUTPUT][0] == (float)kOutputLayerMerged) {
		// gui_merge_layers (G'MIC >= 2.9 renamed gimp_merge_layers to it), or Layer 0 if it fails
		// (see kMergeLayersCommand)
		cmd += " -_openfx_gmic_merge_layers";
	}

	// images[] has maxResults() entries (gmic_plugin_call() fails with more results): keep at most
	// that many, the first ones (Output Layer "Layer -k" is image [k], see pluginProcess). Some
	// filters return more by default, e.g. Fade Layers, Morph Layers, Tiles to Layers.
	// Output Layer "Frame": bounded by _openfx_gmic_frame_select, at the end (see pluginProcess)
	if (outputIsFrame(sequenceDataP, globalDataP)) {
		customCommands += kFrameSelectCommand;
	} else if (render) {
		cmd += " -if {$!>" + std::to_string(kMaxLayers) + "} -keep[0-" + std::to_string(kMaxLayers - 1) + "] -fi";
	}

	instanceDataP->options().custom_commands = customCommands.c_str();
	
	// Variables that G'MIC-Qt defines for the filters (GmicProcessor.cpp, HeadlessProcessor.cpp,
	// FilterThread.cpp), with the whole image as the preview area. Its size is the largest input
	// size, as G'MIC-Qt's LayersExtentProxy::getExtent(), downsampled with the inputs (below).
	// - On every run, as G'MIC-Qt (also the run of the preview command before the main command,
	//   GmicRun::kPreviewState, which also gets the same image names, see pluginProcess):
	//   - _host, G'MIC-Qt's host short name: the stdlib compares it with "cli" or "paintdotnet".
	//     Array [Random] [Jumble by Px]'s main command, through its preview command, then crops to
	//     the preview area ('$_host'!='$cli' is always true when _host is defined), i.e. the whole
	//     image here.
	//   - _input_layers: G'MIC-Qt's InputMode (GmicQt.h) that matches the inputs (issue #286, see
	//     inputLayersMode): 1 (Active: Source only), 2 (All: Source, then the layer inputs) or 3
	//     (ActiveAndBelow, for the filters that declare it).
	//   - _output_mode: G'MIC-Qt's OutputMode, 0 (InPlace, its default) for every Output Layer:
	//     with 1 (NewLayers), filters such as Bokeh, Lens Flare or Pixel Stretch return only their
	//     effect layer, for the host to composite over the input, which an OFX output doesn't do.
	//     (Results as separate layers are for multi-plane output, issue #207.)
	//   - _output_messages: G'MIC-Qt's OutputMessageMode for the Log Verbosity: 0 (Quiet) for Off,
	//     2 (VerboseConsole) for Level 1 and 2, 4 (VeryVerboseConsole) for Level 3.
	// - _preview_x0/y0/x1/y1, defined by G'MIC-Qt for the preview and when applying the filter:
	//   e.g. the preview command of Array [Random] [Jumble by Px], which its main command calls,
	//   crops to it.
	// - _randomized, 1 for the run for the status that follows a press of Randomize, else 0
	//   (SequenceData::randomized): G'MIC-Qt gives 1 to the preview that follows a press of its
	//   randomize button, and 0 to its other previews (MainWindow::onRandomizeParameters(),
	//   onPreviewUpdateRequested(), GmicProcessor::execute()). Its Apply doesn't define it: here
	//   every run does, with 0, so that a render's $_randomized never depends on a press.
	// - _preview_width/height and _preview_area_width/height only for a preview run: main
	//   commands use them to detect a preview (Speech Bubble draws its guides). For a preview,
	//   gui_preview_wh now returns the image size instead of 400x400 for small images.
	// At a render scale (only for the filters that accept one, see pluginSupportsRenderScale), the
	// inputs and so these sizes are at that scale, as in G'MIC-Qt's zoomed preview.
	// _persistent is not in the command line: each run starts with the node's (see pluginProcess),
	// and the filters whose main command needs it run their preview command first, which may set
	// it.
	// Resize Mode "Downsample 1/N" runs the filter on the inputs downsampled N times (issue #310):
	// each one's own size divided by N (scaledSize), and its pos(dx,dy) as well
	// (gmicInputName), so that it keeps its place relative to Source, as in G'MIC-Qt's zoomed
	// preview. An empty input stays empty.
	const int ds = downsampleFactorOf(sequenceDataP, globalDataP);
	string downsample; // the resize of each input
	const World& source = sequenceDataP->inWorld[0];
	int processedW = source.width, processedH = source.height; // Source's size, as the filter gets it
	int extentW = 0, extentH = 0;
	for (unsigned int i = 0; i < nofImages; ++i) {
		const World& in = sequenceDataP->inWorld[i];
		int w = in.width, h = in.height;
		if (ds > 1 && w > 0 && h > 0) {
			w = scaledSize(w, 1. / ds);
			h = scaledSize(h, 1. / ds);
			downsample += " -resize[" + std::to_string(i) + "] " + std::to_string(w) + "," + std::to_string(h);
		}
		if (i == 0) { // (pluginProcess scales the results' pos back with the same size)
			processedW = w;
			processedH = h;
		}
		extentW = std::max(extentW, w);
		extentH = std::max(extentH, h);
	}
	const string W = std::to_string(extentW), H = std::to_string(extentH);
	const int inputs = globalDataP->inputsParam;
	const int inputsChoice = inputs < 0 ? kInputsActive : (int)sequenceDataP->floatValue[inputs][0];
	string env = "_host=ofx _input_layers=" + std::to_string(inputLayersMode(effectDataOf(globalDataP), inputsChoice)) +
		" _output_mode=0" +
		" _output_messages=" + std::to_string(outputMessageMode(verbosityLevel(sequenceDataP->floatValue[PARAM_VERBOSITY][0]))) + " ";
	env += "_preview_x0=0 _preview_y0=0 _preview_x1=" + std::to_string(extentW - 1) + " _preview_y1=" + std::to_string(extentH - 1) + " ";
	env += string("_randomized=") + (sequenceDataP->randomized ? "1" : "0") + " ";
	env += "_matchpatch_grid=" + std::to_string((int)sequenceDataP->floatValue[PARAM_REPRODUCIBLE][0] ? kReproducibleGrid : 0) + " ";
	if (isPreview) {
		env += "_preview_width=" + W + " _preview_height=" + H +
			" _preview_area_width=" + W + " _preview_area_height=" + H + " ";
	}
	if (run == GmicRun::kPress) {
		env += "_preview_timeout=" + std::to_string(kPreviewTimeout) + " ";
	}
	cmd = env + cmd;

	{
		// Resize Mode: "Fixed (Inplace)" and "Dynamic" keep the result's size (issue #175): the
		// copy to the output crops or pads it (see pluginProcess). "Downsample 1/N" processes the
		// downsampled inputs, and scales each result back by N (issue #318, kUpscaleCommand), which
		// the copy then places as with Fixed. On a host without multi-resolution, whose output keeps
		// Source's size, the result is resized to it in every mode, as before. The gray or RGB results
		// whose size differs from the processed input get an opaque alpha (see kOpaqueResizedCommand).
		cmd = downsample + " " + cmd;
		if (render) {
			// (not for an opaque Source, whose output gets no input alpha: its results keep their
			// channels, so that a result without alpha makes the output opaque, see pluginResultIsOpaque)
			if (!source.opaque) {
				cmd += " -_openfx_gmic_opaque_resized " + std::to_string(processedW) + "," + std::to_string(processedH);
			}
			const string sourceSize = std::to_string(source.width) + "," + std::to_string(source.height);
			if (!hostSupportsMultiResolution()) {
				cmd += " -resize " + sourceSize;
			} else if (ds > 1) {
				cmd += " -_openfx_gmic_upscale " + sourceSize + "," + std::to_string(processedW) + "," + std::to_string(processedH);
			}
		}
	}
	const int verbosity = gmicVerbosity(verbosityLevel(sequenceDataP->floatValue[PARAM_VERBOSITY][0]));
	int seed = (int)sequenceDataP->floatValue[PARAM_SRAND][0];
	bool animated_seed = (int)sequenceDataP->floatValue[PARAM_ANIMSEED][0];
	if (animated_seed) {
		seed += (int)sequenceDataP->time;
	}

	cmd = "-v " + std::to_string(verbosity) + " -srand " + std::to_string(seed) + " " + cmd;

	return cmd;
}

// G'MIC's thread count for one render (issue #188), so that the renders running at once don't each
// start one OpenMP thread per CPU: N = max(the host's count, fair share), at most the number of
// hardware threads.
// - The host's count: its multithread suite (multiThreadNumCPUs; Natron: the threads that its
//   other renders leave free, or 1 when its multithreading is off).
// - The fair share: the hardware threads divided by the G'MIC renders running in this process
//   (RunningRender, this one included). It is a floor because the host's count can be too low:
//   the plug-in is instance-safe, so Natron runs one G'MIC render per node at a time
//   (EffectInstance::renderRoI's lock on the node's render instances), and its other frame
//   threads, waiting on that lock, count as busy: during sequence renders and playback, its
//   count is often 1.
// N is given to G'MIC by setting its variable _cpus at the start of the command: G'MIC
// (gmic::set_variable()) then calls omp_set_num_threads(N) in the interpreter's thread, the
// worker thread of gmicCallAbortable(), and the stdlib commands that split their work use
// $_cpus. With libgomp and libomp (OpenMP >= 3.0: the thread count is a per-thread setting),
// only this render's worker thread is affected (a new thread for each run; MSVC's vcomp doesn't
// document the scope, and the fallback without a worker thread sets the host's render thread).
// Limit: G'MIC's 'parallel' command (also used by the stdlib's apply_parallel commands) creates
// its interpreters with new gmic(*this), whose initialisation sets _cpus back to all the CPUs and
// calls omp_set_num_threads() on the interpreter's thread: after a filter's first 'parallel', the
// render uses all the CPUs again, as before this change.
// No prefix, so that G'MIC uses all the CPUs as before:
// - if the number of hardware threads is unknown (hardware_concurrency() is 0);
// - if OMP_NUM_THREADS is set: it stays a fixed thread count (G'MIC then ignores _cpus for
//   OpenMP, and $_cpus stays G'MIC's CPU count);
// - if the host's multithread suite call fails. Support's getNumCPUs() returns 1 then, which
//   can't be told apart from a host's 1, so the suite is called directly. (Support fetches the
//   suite as mandatory when the plug-in loads: it is never missing in practice.)
// Results with random numbers depend on the thread count (see the Global Random Seed hint), which
// may change from one render to the next: it is not part of the Output Layer "Frame" cache key.
static std::atomic<int> gRunningRenders(0); // the G'MIC renders running in this process

// Counts a G'MIC render in gRunningRenders for its lifetime.
class RunningRender
{
public:
	RunningRender() noexcept { gRunningRenders.fetch_add(1); }
	~RunningRender() { gRunningRenders.fetch_sub(1); }
	RunningRender(const RunningRender&) = delete;
	RunningRender& operator=(const RunningRender&) = delete;
	RunningRender(RunningRender&&) = delete;
	RunningRender& operator=(RunningRender&&) = delete;
};

// Call with a RunningRender for this render alive (see above).
static string gmicThreadsPrefix()
{
	static const bool ompEnv = std::getenv("OMP_NUM_THREADS") != NULL; // read once
	if (ompEnv) return string();
	static const OfxMultiThreadSuiteV1* const suite =
		static_cast<const OfxMultiThreadSuiteV1*>(OFX::fetchSuite(kOfxMultiThreadSuite, 1, true));
	unsigned int hostCount = 0;
	if (!suite || !suite->multiThreadNumCPUs || suite->multiThreadNumCPUs(&hostCount) != kOfxStatOK) {
		return string();
	}
	const unsigned int concurrency = std::thread::hardware_concurrency();
	if (concurrency == 0) return string(); // unknown: no fair share, and no upper bound
	// at most INT_MAX: G'MIC reads _cpus with %d
	const unsigned int hardware = std::min(concurrency, (unsigned int)std::numeric_limits<int>::max());
	const unsigned int renders = (unsigned int)std::max(1, gRunningRenders.load());
	const unsigned int fairShare = std::max(1u, hardware / renders);
	const unsigned int n = std::min(std::max(hostCount, fairShare), hardware);
	return "_cpus=" + std::to_string(n) + " ";
}

// Render abort (issue #46): G'MIC polls a flag (p_is_abort), in its interpreter and in CImg's
// OpenMP loops. The host's abort() must be called from the render thread (Natron reads
// thread-local render state), and G'MIC only returns when it is done. So run G'MIC in a worker
// thread, and poll abort() from the render thread while it runs: when the host aborts the render,
// set G'MIC's flag, and G'MIC stops at its next check.
struct GmicCallData
{
	GmicCall call;
	int result;
	std::exception_ptr exception; // an exception from G'MIC, rethrown in the render thread
	std::mutex mutex;
	std::condition_variable cond;
	bool done;
};

static void gmicCallRun(GmicCallData* d)
{
	int result = -1;
	try {
		result = gmic_plugin_call(d->call);
	} catch (...) {
		d->exception = std::current_exception();
	}
	std::lock_guard<std::mutex> lock(d->mutex);
	d->result = result;
	d->done = true;
	d->cond.notify_one();
}

#ifndef _WIN32
static void* gmicCallThread(void* arg)
{
	gmicCallRun((GmicCallData*)arg);
	return NULL;
}
#else
static DWORD WINAPI gmicCallThread(LPVOID arg)
{
	gmicCallRun((GmicCallData*)arg);
	return 0;
}
#endif

// Render progress (issue #177): G'MIC's progress index (p_progress) is set by the filters that
// use the 'progress' command, from 0 to 100; it is -1 (unknown) when G'MIC starts, and most
// filters never set it. The render thread passes it to the host's progress suite from its abort
// poll (see gmicCallAbortable): the host's progress calls, like abort(), come from the render
// thread. The host's progress starts at the first known value, so that filters without progress
// show none, and ends when the render's G'MIC runs are done (one HostProgress for them: a filter
// that runs its preview command first shows it in the first half), also on an exception. The
// progress is cosmetic: if a progress call throws, the render goes on without progress.
// The result of progressUpdate() (false: the user cancelled) is ignored, only abort() stops a
// render: Natron's progress panel returns false to a progressUpdate() from a render thread until
// its main thread has created the task that progressStart() asked for, which would abort the
// render at its first update.
// The run of a press or after an edit (HostProgress::Mode::kPress, issues #174, #173) is the
// exception: it runs in the
// instance changed action, on the host's main thread, where abort() is always false (Natron) and
// the host creates the task at once (Natron's ProgressPanel, as for openfx-misc's ImageStatistics).
// Its progress starts at once, every poll updates it (Natron then processes its events, Cancel
// included), and a false from progressUpdate() stops the run.
// the message id of the progress of a run for the status (HostProgress::Mode::kPress)
static const char* const kStatusProgressId = "eu.gmic.status";

// OFX_GMIC_TEST_CANCEL_POLLS=N (a test aid, N > 0): the run of a press or after an edit is
// cancelled at its Nth progress update, as if the user pressed the host's Cancel (hostDemo's never
// cancels); 0 (unset): never
static int testCancelPolls()
{
	static const int polls = [] {
		const char* const v = std::getenv("OFX_GMIC_TEST_CANCEL_POLLS");
		return v ? std::max(0, std::atoi(v)) : 0;
	}();
	return polls;
}

class HostProgress
{
public:
	enum class Mode
	{
		kRender, // a render's: from the first known value, the user's Cancel ignored
		kPress, // the run of a press or after an edit (pluginRunStatus): at once, the user's Cancel stops it
	};

	HostProgress(OFX::ImageEffect& effect, const string& message, Mode mode = Mode::kRender)
		: _effect(effect), _message(message), _mode(mode)
	{
		if (_mode == Mode::kPress) update(0.f);
	}
	~HostProgress() noexcept
	{
		if (!_started) return;
		try {
			_effect.progressEnd();
		} catch (...) {
		}
	}
	HostProgress(const HostProgress&) = delete;
	HostProgress& operator=(const HostProgress&) = delete;
	HostProgress(HostProgress&&) = delete;
	HostProgress& operator=(HostProgress&&) = delete;

	// The part of the host's progress that the next G'MIC runs take: G'MIC's 0 to 100 are then
	// start to start + size (0 to 1 by default, for a render that runs G'MIC once)
	void setRange(double start, double size) noexcept
	{
		_start = start;
		_size = size;
	}

	// gmicProgress: G'MIC's progress index, from 0 to 100, or negative (unknown). True if the
	// user cancelled the run of a press (Mode::kPress only; it stays true).
	bool update(float gmicProgress) noexcept
	{
		const bool press = _mode == Mode::kPress;
		if (_failed) return _cancelled;
		if (!(gmicProgress >= 0.f)) { // unknown (-1), or NaN
			if (!press) return false;
			gmicProgress = 0.f; // (a press updates on every poll: the value it had)
		}
		double t = _start + _size * (std::min(gmicProgress, 100.f) / 100.);
		if (press) t = std::max(t, _last); // (an unknown value: the last one)
		try {
			if (!_started) {
				// (an id for the run of a press or after an edit, which the tests look for)
				_effect.progressStart(_message, press ? kStatusProgressId : "");
				_started = true;
			}
			if (press || t != _last) {
				const bool goOn = _effect.progressUpdate(t);
				_last = t;
				if (press && (!goOn || (testCancelPolls() > 0 && ++_updates == testCancelPolls()))) _cancelled = true;
			}
		} catch (...) {
			_failed = true; // no more progress for this render (progressEnd() is still called if started)
		}
		return _cancelled;
	}
	// the user cancelled the run of a press (Mode::kPress only)
	bool cancelled() const noexcept { return _cancelled; }

private:
	OFX::ImageEffect& _effect;
	string _message;
	Mode _mode;
	bool _started = false;
	bool _failed = false;
	bool _cancelled = false; // (Mode::kPress)
	int _updates = 0; // (Mode::kPress, for testCancelPolls)
	double _last = -1.; // the last value given to the host
	double _start = 0.;
	double _size = 1.;
};

// The worker thread of a G'MIC run, with an 8 MiB stack (gmicCallAbortable, gmicCallTimed)
struct GmicWorker
{
#ifndef _WIN32
	pthread_t thread;
#else
	HANDLE thread = NULL;
#endif
#ifndef _WIN32
	using Entry = void* (*)(void*);
#else
	using Entry = LPTHREAD_START_ROUTINE;
#endif
	// starts the run of d on the thread; false if no thread could be started
	bool start(GmicCallData& d) { return start(gmicCallThread, &d); }
	// starts entry(arg) on the thread; false if no thread could be started
	bool start(Entry entry, void* arg)
	{
#ifndef _WIN32
		// a large stack, like G'MIC's own threads (the default size of a secondary thread is 512
		// KiB on macOS, and the interpreter recurses)
		bool started = false;
		pthread_attr_t attr;
		if (pthread_attr_init(&attr) == 0) {
			pthread_attr_setstacksize(&attr, (size_t)8 * 1024 * 1024);
			started = (pthread_create(&thread, &attr, entry, arg) == 0);
			pthread_attr_destroy(&attr);
		}
		return started;
#else
		// the same 8 MiB, reserved (committed on demand): std::thread can't set the stack size,
		// and its default is the host executable's reserve (1 MiB with MSVC's linker, 2 MiB with
		// MinGW's)
		thread = CreateThread(NULL, (SIZE_T)8 * 1024 * 1024, entry, arg, STACK_SIZE_PARAM_IS_A_RESERVATION, NULL);
		return thread != NULL;
#endif
	}
	void join()
	{
#ifndef _WIN32
		pthread_join(thread, NULL);
#else
		WaitForSingleObject(thread, INFINITE);
		CloseHandle(thread);
#endif
	}
};

// gmic_plugin_call(), aborted when the host aborts the render: then *aborted is set to true, and
// the result must be discarded. G'MIC's progress goes to the host's progress bar, through
// hostProgress (one for all the G'MIC runs of a render).
static int gmicCallAbortable(OFX::ImageEffect& effect, HostProgress& hostProgress, const GmicCall& call, bool* aborted)
{
	gmic_interface_options* const options = call.options;
	*aborted = false;
	if (effect.abort()) {
		*aborted = true;
		return -1;
	}
	// G'MIC's abort flag. It is a plain bool, read by G'MIC's threads while the render thread sets
	// it: that is upstream's design (the API takes a bool*, polled in G'MIC's loops), and gmic-qt
	// shares its flag across threads the same way. Note that CImg's OpenMP loops find the flag
	// through gmic::current_is_abort(), which looks up the interpreter by thread: a thread that is
	// not an interpreter's (e.g. an OpenMP worker evaluating the math abort()) gets a static flag
	// shared by the whole process, which stays set (upstream behavior, not patched here).
	bool isAbort = false;
	// G'MIC's progress index: a plain float, written by the main interpreter (its 'progress'
	// command), on the worker thread, while the render thread reads it: the same upstream design
	// as the abort flag (issue #136; gmic-qt's ProgressInfoWidget reads its FilterThread's float
	// the same way). A stale value only delays the progress bar. The interpreters of 'parallel'
	// are copies with their own private progress (gmic::gmic(const gmic&)): their progress is
	// never seen.
	float progress = -1.f;
	GmicCallData d;
	d.call = call;
	d.result = -1;
	d.done = false;
	options->p_is_abort = &isAbort;
	options->p_progress = &progress;

	GmicWorker worker;
	if (!worker.start(d)) {
		// no thread: run G'MIC here, without abort or progress
		options->p_is_abort = NULL;
		options->p_progress = NULL;
		return gmic_plugin_call(call);
	}

	// the worker uses d, isAbort, progress and the images: always join it before returning
	try {
		std::unique_lock<std::mutex> lock(d.mutex);
		while (!d.cond.wait_for(lock, std::chrono::milliseconds(50), [&d] { return d.done; })) {
			lock.unlock();
			if (!*aborted && (effect.abort() || hostProgress.update(progress))) {
				*aborted = true;
			}
			if (*aborted) {
				// set it on every poll: G'MIC resets the flag when its interpreter starts
				isAbort = true;
			}
			lock.lock();
		}
	} catch (...) {
		// waiting failed (e.g. std::system_error from the mutex): stop G'MIC, wait for it, and fail
		isAbort = true;
		worker.join();
		options->p_is_abort = NULL;
		options->p_progress = NULL;
		throw;
	}
	worker.join();
	options->p_is_abort = NULL;
	options->p_progress = NULL;
	if (!*aborted && effect.abort()) {
		*aborted = true;
	}
	if (*aborted) {
		return -1;
	}
	(void)hostProgress.update(progress); // G'MIC's final value (the worker is joined: no race)
	if (d.exception) {
		std::rethrow_exception(d.exception);
	}
	return d.result;
}

// Output Layer "Frame" (issue #65). Filters such as Fade Layers, Morph Layers (Inter-Frames),
// Tiles to Layers, Spline Spirograph (Number of Output Frames), 3D Conversion (Render Multiple
// Frames) or Multiscale Operator (Interpolated Motion) make N frames in one run, which G'MIC-Qt
// gives as N layers (an animation in GIMP). "Frame" outputs result [(t - start) mod N] at time t,
// where start is the first frame of Source's frame range (0 if there is none, or an infinite
// one): on a still input, the timeline plays the N results from the start of Source, then loops.
// The node's frame range stays Source's (N is only known after a run): with a one-frame Source,
// the host's range must be extended upstream (e.g. Natron's FrameRange node).
//
// Every render would run the filter to output one of its N results: the N results are kept, and
// the next frames are copied from them while the key is the same. The key is the whole G'MIC
// command line, which holds every parameter value at the render time (point positions in % of
// Source, the seed, also when animated with the frame), Preview/Draft Mode, Ignore Alpha, the
// Resize Mode, the verbosity and the image size, plus the size and a hash (four independent
// 64-bit lanes) of the pixels of every input image given to G'MIC (after the conversion to float
// and the unpremultiplication: whatever G'MIC sees, which covers the layer inputs, the frames of
// Source given by the layer times, and upstream changes). The render window only changes the
// output placement, done when copying; a render scale gives other input images, so another key.
// The cache is keyed by this content key and the node, not by instance: Natron renders through
// instance clones, which share the node (GmicInstanceData::node()), and a node's results may
// depend on its _persistent (see pluginProcess), so duplicated nodes don't share them; each
// instance refers to the key of its last Frame render, and an entry that no instance refers
// to any more is dropped (another key, another Output Layer, the instance destroyed). Nothing
// is invalidated explicitly: another key gives another entry. A filter whose key changes from
// frame to frame anyway (a varying input, an animated parameter, Animate Random Seed) runs on
// every frame, as before.
// Memory: the results stay in the buffers G'MIC returned (no copy), at most frameCacheBudget()
// bytes for all the entries (1/8 of the physical memory, 1 to 4 GiB, or OFX_GMIC_FRAME_CACHE_MB
// megabytes; 0 disables the cache); the least recently used entries are dropped to make room. A
// set of results larger than the budget, or of more than kMaxFrameResults images, is reduced by
// G'MIC to the one result needed (_openfx_gmic_frame_select), so that the memory held after a
// run stays bounded: the filter then runs on every frame. The host purging its caches drops all
// the entries. The host serialises the renders of an instance (kOfxImageEffectRenderInstanceSafe);
// the cache, shared by all instances, is behind a mutex, and its frames are reference counted,
// so that dropping an entry while another render copies one of its frames is safe.
// Single flight: a render that misses while another render (a clone, another thread) runs G'MIC
// for the same key waits for that run, then takes its result from the cache; if there is none
// (the run failed or was aborted, or its results were not kept), it runs G'MIC itself.
static unsigned long long physicalMemoryBytes(); // at the end of the file

// OFX_GMIC_FRAME_CACHE_MB: a decimal number >= 0, with '.' as decimal point whatever the locale
// and an optional exponent ("512", "0.5", "2e3"), surrounding whitespace allowed (parseDecimal).
// Anything else (a sign, "inf", "nan", hexadecimal, other characters, an overflow) gives the
// default budget.
static bool frameCacheParseMB(const char* env, double& mb)
{
	const std::optional<double> n = parseDecimal(env ? env : "", DecimalSyntax::UnsignedDecimal);
	if (!n) return false;
	mb = *n;
	return true;
}

static size_t computeFrameCacheBudget()
{
	const double GiB = 1024. * 1024. * 1024.;
	double bytes = 0.;
	const char* env = getenv("OFX_GMIC_FRAME_CACHE_MB");
	double mb = 0.;
	if (env && frameCacheParseMB(env, mb)) {
		bytes = mb * 1024. * 1024.;
	} else {
		if (env && *env) {
			gmicLog("openfx-gmic: OFX_GMIC_FRAME_CACHE_MB=\"%s\" is not a number of megabytes >= 0: using the default budget\n", env);
		}
		// leave room for the host's own cache (Natron's RAM cache)
		bytes = (double)physicalMemoryBytes() / 8.;
		bytes = std::min(std::max(bytes, 1. * GiB), 4. * GiB);
	}
	return (size_t)std::min(bytes, (double)(std::numeric_limits<size_t>::max() / 2));
}

static size_t frameCacheBudget()
{
	static const size_t budget = computeFrameCacheBudget();
	return budget;
}

// a G'MIC result, owned (freed with gmic_delete_external)
struct CachedFrame
{
	gmic_interface_image image;
	bool layout = false; // its run's results are a layout (runIsLayout)
	CachedFrame() { memset(&image, 0, sizeof(image)); }
	~CachedFrame() { if (image.data) gmic_delete_external((float*)image.data); }
private:
	CachedFrame(const CachedFrame&);
	CachedFrame& operator=(const CachedFrame&);
};

typedef std::vector<std::shared_ptr<const CachedFrame> > CachedFrames;

struct FrameCacheEntry
{
	CachedFrames frames;
	size_t bytes;
	unsigned long long lastUse;
	// the warning of the run that made the frames (a failed preview-first run), shown again for
	// the frames taken from the cache; empty for none
	std::string warning;
};

struct FrameCache
{
	std::mutex mutex;
	std::map<std::string, FrameCacheEntry> entries; // by key
	std::map<const void*, std::string> ownerKey; // the key each instance (GmicInstanceData) refers to
	std::set<std::string> running; // the keys G'MIC is running for (see frameCacheFind)
	std::condition_variable runDone; // a key left running
	std::set<std::string> uncacheable; // keys whose results were not kept (too large, empty): not waited for
	size_t bytes;
	unsigned long long clock;
	// the nodes' _persistent values (GmicPersistent), in the same budget: their size, their last
	// use (the same clock as the entries'), and the runs using them (see PersistentRun)
	struct PersistentEntry
	{
		size_t bytes = 0;
		unsigned long long lastUse = 0;
		int inUse = 0;
	};
	std::map<GmicPersistent*, PersistentEntry> persistent;
	size_t persistentBytes = 0;
	FrameCache() : bytes(0), clock(0) {}
};

// Never destroyed: instances may still be destroyed after the static objects at unload.
static FrameCache& frameCache()
{
	static FrameCache* cache = new FrameCache;
	return *cache;
}

static size_t imageBytes(const gmic_interface_image& im)
{
	return (size_t)im.width * im.height * im.depth * im.spectrum * sizeof(float);
}

// With the mutex locked. Moves the frames of an entry to dropped (freed by the caller after
// unlocking), then removes it: the total only changes once nothing can throw.
static void frameCacheDrop(FrameCache& c, std::map<std::string, FrameCacheEntry>::iterator it, std::vector<CachedFrames>& dropped)
{
	dropped.push_back(CachedFrames()); // may throw: nothing changed yet
	dropped.back().swap(it->second.frames);
	c.bytes -= it->second.bytes;
	c.entries.erase(it);
}

// With the mutex locked: drops the entry of key if no instance refers to it.
static void frameCacheDropIfUnused(FrameCache& c, const std::string& key, std::vector<CachedFrames>& dropped)
{
	for (std::map<const void*, std::string>::const_iterator o = c.ownerKey.begin(); o != c.ownerKey.end(); ++o) {
		if (o->second == key) return;
	}
	std::map<std::string, FrameCacheEntry>::iterator it = c.entries.find(key);
	if (it != c.entries.end()) frameCacheDrop(c, it, dropped);
}

// With the mutex locked: the instance now refers to key (its previous entry may be dropped).
static void frameCacheSetOwnerKey(FrameCache& c, const void* owner, const std::string& key, std::vector<CachedFrames>& dropped)
{
	std::map<const void*, std::string>::iterator o = c.ownerKey.find(owner);
	if (o != c.ownerKey.end() && o->second == key) return;
	std::string previous;
	if (o != c.ownerKey.end()) previous.swap(o->second);
	c.ownerKey[owner] = key;
	if (!previous.empty()) frameCacheDropIfUnused(c, previous, dropped);
}

// result [frame mod N] of the entry of key (frame: any integer; a sequence generator's [frame], see
// frameResult: NULL with *outside set if it has no such result), or NULL if there is none (then
// with the entry's warning in *warning); the instance now refers to key. If another render is running G'MIC for key, waits for it first,
// polling the host's abort (then sets *aborted). On NULL without abort, the caller runs G'MIC; if
// *claimed is set, other renders wait for it: it must call frameCacheRunDone(key) whatever happens.
static std::shared_ptr<const CachedFrame> frameCacheFind(const void* owner, const std::string& key, long long frame, bool sequence,
	const OFX::ImageEffect& effect, bool* claimed, bool* aborted, bool* outside, std::string* warning)
{
	std::vector<CachedFrames> dropped; // freed after unlocking
	FrameCache& c = frameCache();
	std::unique_lock<std::mutex> lock(c.mutex);
	frameCacheSetOwnerKey(c, owner, key, dropped);
	for (bool waited = false; ; waited = true) {
		std::map<std::string, FrameCacheEntry>::iterator it = c.entries.find(key);
		if (it != c.entries.end() && !it->second.frames.empty()) {
			it->second.lastUse = ++c.clock;
			*warning = it->second.warning;
			const std::optional<size_t> k = frameResult(frame, it->second.frames.size(), sequence);
			if (!k) {
				*outside = true;
				return std::shared_ptr<const CachedFrame>();
			}
			return it->second.frames[*k];
		}
		// not kept by the run waited for, or too large to keep anyway: run G'MIC (maybe alongside
		// another render)
		if (waited || c.uncacheable.count(key)) return std::shared_ptr<const CachedFrame>();
		if (c.running.insert(key).second) {
			*claimed = true;
			return std::shared_ptr<const CachedFrame>();
		}
		while (c.running.count(key)) {
			c.runDone.wait_for(lock, std::chrono::milliseconds(50));
			lock.unlock();
			const bool abort = effect.abort();
			lock.lock();
			if (abort) {
				*aborted = true;
				return std::shared_ptr<const CachedFrame>();
			}
		}
	}
}

// the G'MIC run claimed by frameCacheFind for key is over (its results are stored, if kept)
static void frameCacheRunDone(const std::string& key)
{
	FrameCache& c = frameCache();
	std::lock_guard<std::mutex> lock(c.mutex);
	c.running.erase(key);
	c.runDone.notify_all();
}

// the results for key can't be kept (too large, empty): the next renders don't wait for each
// other; true the first time for key (to log it). At most 64 keys are remembered.
static bool frameCacheUncacheable(const std::string& key)
{
	FrameCache& c = frameCache();
	std::lock_guard<std::mutex> lock(c.mutex);
	if (c.uncacheable.size() >= 64 && !c.uncacheable.count(key)) c.uncacheable.clear();
	return c.uncacheable.insert(key).second;
}

// the instance no longer refers to an entry (destroyed, or Output Layer is not Frame)
static void frameCacheRelease(const void* owner)
{
	std::vector<CachedFrames> dropped; // freed after unlocking
	FrameCache& c = frameCache();
	std::lock_guard<std::mutex> lock(c.mutex);
	std::map<const void*, std::string>::iterator o = c.ownerKey.find(owner);
	if (o == c.ownerKey.end()) return;
	std::string key;
	key.swap(o->second);
	c.ownerKey.erase(o);
	frameCacheDropIfUnused(c, key, dropped);
}

// the warning when the results of filterName are too large to keep (see frameCacheStore)
static std::string frameCacheTooLargeWarning(const std::string& filterName)
{
	return "G'MIC: " + filterName + ": the results are too large to keep (more than " + std::to_string(kMaxFrameResults) +
		", or more than " + std::to_string((frameCacheBudget() + 512 * 1024) / (1024 * 1024)) +
		" MB): Output Layer Frame runs the filter on every frame";
}

// the results for key can't be kept: warning is logged (once per key) and returned
static std::string frameCacheNotKept(const std::string& key, const std::string& warning)
{
	if (frameCacheUncacheable(key)) gmicLog("%s\n", warning.c_str());
	return warning;
}

// Are images[0..n-1] the one result that kFrameSelectCommand kept (Output Layer "Frame")?
static bool isFrameSelected(const gmic_interface_image* images, unsigned int n)
{
	return n == 1 && std::string_view(images[0].name).substr(0, kFrameSelectedName.size()) == kFrameSelectedName;
}

// Is it, for a sequence generator, the image that kFrameSelectCommand kept for a frame outside
// the results?
static bool isFrameOutside(const gmic_interface_image* images, unsigned int n)
{
	return n == 1 && std::string_view(images[0].name) == kFrameOutsideName;
}

// The memory budget, frameCacheBudget(), holds the results kept for Output Layer "Frame" and the
// nodes' _persistent values (GmicPersistent): a node's value is counted when a run replaces it, and
// uncounted when it is emptied (clear: Inputs changed, a fave picked, the host purging its caches)
// or when the node goes (its last instance destroyed, Natron's render clones too, which share it;
// the plug-in is unloaded only after its instances). The copies that a run makes (its start value,
// G'MIC's own) are freed with the run, also a failed or aborted one, and are not counted. Over the
// budget, the least recently used goes first, a kept result or a node's value alike (its last
// read or replacement): a value is then emptied as by clear(), so that a run that started with it
// can't put it back; a value that a run is using (from its start to its end, see PersistentRun),
// is never emptied. A value larger than the budget alone is not kept (the node gets none, with a log
// line and a warning on the node): the filter then starts empty at each run, as with
// OFX_GMIC_FRAME_CACHE_MB=0, which keeps none, silently.

// OFX_GMIC_TEST_PERSISTENT_LOG=1 (a test aid): logs the values counted after each change
static void persistentTestLog(size_t bytes, size_t nodes)
{
	static const bool on = [] {
		const char* v = getenv("OFX_GMIC_TEST_PERSISTENT_LOG");
		return v && std::string(v) == "1";
	}();
	// (tests/user_filters/functional/persistent.py's PERSISTENT_LOG: keep it the same)
	if (on) gmicLog("openfx-gmic: test: _persistent: %zu bytes in %zu nodes\n", bytes, nodes);
}

// With the mutex locked: the number of nodes with a value
static size_t persistentNodes(const FrameCache& c)
{
	size_t n = 0;
	for (const auto& e : c.persistent) n += e.second.bytes > 0;
	return n;
}

// With the mutex locked: drops the least recently used results and values (but keep's, and those
// in use) until need more bytes fit in the budget, or nothing is left to drop
static void frameCacheMakeRoom(FrameCache& c, size_t need, const GmicPersistent* keep, std::vector<CachedFrames>& dropped,
	std::vector<GmicPersistent::Value>& droppedValues)
{
	while (c.bytes + c.persistentBytes + need > frameCacheBudget()) {
		unsigned long long oldest = std::numeric_limits<unsigned long long>::max();
		std::map<std::string, FrameCacheEntry>::iterator lru = c.entries.end();
		for (auto it = c.entries.begin(); it != c.entries.end(); ++it) {
			if (it->second.lastUse < oldest) {
				oldest = it->second.lastUse;
				lru = it;
			}
		}
		FrameCache::PersistentEntry* value = nullptr;
		GmicPersistent* node = nullptr;
		for (auto& e : c.persistent) {
			if (e.first != keep && e.second.bytes > 0 && e.second.inUse == 0 && e.second.lastUse < oldest) {
				oldest = e.second.lastUse;
				value = &e.second;
				node = e.first;
			}
		}
		if (value) {
			droppedValues.push_back(node->take());
			c.persistentBytes -= value->bytes;
			value->bytes = 0;
		} else if (lru != c.entries.end()) {
			frameCacheDrop(c, lru, dropped);
		} else {
			return;
		}
	}
}

// node's value changed (set, clear): counts it, and makes room for it
static void persistentCount(GmicPersistent* node)
{
	std::vector<CachedFrames> dropped; // freed after unlocking
	std::vector<GmicPersistent::Value> droppedValues;
	FrameCache& c = frameCache();
	size_t bytes, nodes;
	{
		std::lock_guard<std::mutex> lock(c.mutex);
		FrameCache::PersistentEntry& e = c.persistent[node];
		const size_t size = node->size();
		c.persistentBytes = c.persistentBytes - e.bytes + size;
		e.bytes = size;
		e.lastUse = ++c.clock;
		frameCacheMakeRoom(c, 0, node, dropped, droppedValues);
		bytes = c.persistentBytes;
		nodes = persistentNodes(c);
	}
	persistentTestLog(bytes, nodes);
}

// a run starts (delta 1) or stops (-1) using node's value: one in use is never emptied (see above)
static void persistentUse(GmicPersistent* node, int delta)
{
	std::vector<CachedFrames> dropped; // freed after unlocking
	std::vector<GmicPersistent::Value> droppedValues;
	FrameCache& c = frameCache();
	size_t bytes, nodes;
	{
		std::lock_guard<std::mutex> lock(c.mutex);
		FrameCache::PersistentEntry& e = c.persistent[node];
		e.inUse += delta;
		e.lastUse = ++c.clock;
		// (values left over the budget while they were in use)
		if (e.inUse == 0) frameCacheMakeRoom(c, 0, nullptr, dropped, droppedValues);
		bytes = c.persistentBytes;
		nodes = persistentNodes(c);
	}
	if (!droppedValues.empty()) persistentTestLog(bytes, nodes);
}

GmicPersistent::~GmicPersistent()
{
	FrameCache& c = frameCache();
	size_t bytes, nodes;
	{
		std::lock_guard<std::mutex> lock(c.mutex);
		const auto it = c.persistent.find(this);
		if (it == c.persistent.end()) return;
		c.persistentBytes -= it->second.bytes;
		c.persistent.erase(it);
		bytes = c.persistentBytes;
		nodes = persistentNodes(c);
	}
	persistentTestLog(bytes, nodes);
}

GmicPersistent::Value GmicPersistent::get() const
{
	std::lock_guard<std::mutex> lock(_mutex);
	return _value;
}

bool GmicPersistent::set(const Value& start, Value value)
{
	// a value larger than the budget alone is not kept (it would empty everything else): the node
	// gets none, as after a reset but in the same generation (the run that left it keeps its own)
	const size_t budget = frameCacheBudget();
	const size_t size = value.bytes ? value.bytes->size() : 0;
	const bool tooLarge = size > budget;
	if (tooLarge) value = Value();
	{
		std::lock_guard<std::mutex> lock(_mutex);
		if (start.generation != _value.generation) return false;
		value.generation = _value.generation;
		_value.bytes.swap(value.bytes); // (the old value is freed after unlocking)
		_value.inputs.swap(value.inputs);
		_value.statusArguments.swap(value.statusArguments);
	}
	persistentCount(this);
	// (OFX_GMIC_FRAME_CACHE_MB=0 keeps none: no message)
	if (!tooLarge || budget == 0) return false;
	// (tests/user_filters/functional/persistent.py's PERSISTENT_TOO_LARGE: keep it the same)
	gmicLog("openfx-gmic: a _persistent value of %zu bytes is larger than the memory budget (OFX_GMIC_FRAME_CACHE_MB): not kept\n",
	        size);
	return true;
}

void GmicPersistent::clear()
{
	take(); // (the old value is freed here, unlocked)
	persistentCount(this);
}

GmicPersistent::Value GmicPersistent::take()
{
	std::lock_guard<std::mutex> lock(_mutex);
	Value old = std::move(_value);
	_value = Value();
	_value.generation = old.generation + 1;
	return old;
}

size_t GmicPersistent::size() const
{
	std::lock_guard<std::mutex> lock(_mutex);
	return _value.bytes ? _value.bytes->size() : 0;
}

// keeps the results images[0..nofImages-1] under key, for the instance, with the run's warning
// (FrameCacheEntry::warning): their buffers now belong to the cache, and their data pointers are
// set to NULL. Results that are not usable or don't fit
// in the budget are left to the caller. Returns a warning for the user if they are not kept (a
// result is empty, or they are larger than the budget), else an empty string.
static bool runIsLayout(const gmic_interface_image* images, unsigned int n); // (below)

static std::string frameCacheStore(const void* owner, const std::string& key, gmic_interface_image* images, unsigned int nofImages, const std::string& filterName,
                                   const std::string& runWarning)
{
	size_t bytes = 0;
	for (unsigned int i = 0; i < nofImages; ++i) {
		if (!images[i].data || images[i].spectrum == 0) {
			return frameCacheNotKept(key, "G'MIC: " + filterName + ": result " + std::to_string(i) +
				" is empty, the results are not kept (Output Layer Frame runs the filter on every frame)");
		}
		bytes += imageBytes(images[i]);
	}
	if (nofImages == 0) return std::string();
	if (bytes > frameCacheBudget()) return frameCacheNotKept(key, frameCacheTooLargeWarning(filterName));
	FrameCacheEntry entry;
	entry.bytes = bytes;
	entry.lastUse = 0;
	entry.warning = runWarning; // (before the results are moved: may throw)
	entry.frames.reserve(nofImages);
	const bool layout = runIsLayout(images, nofImages);
	for (unsigned int i = 0; i < nofImages; ++i) {
		std::shared_ptr<CachedFrame> f = std::make_shared<CachedFrame>();
		entry.frames.push_back(f);
		f->layout = layout;
		f->image = images[i]; // owned from here (nothing throws until the end)
		images[i].data = NULL;
	}
	std::vector<CachedFrames> dropped; // freed after unlocking
	std::vector<GmicPersistent::Value> droppedValues;
	FrameCache& c = frameCache();
	std::unique_lock<std::mutex> lock(c.mutex);
	frameCacheSetOwnerKey(c, owner, key, dropped);
	std::map<std::string, FrameCacheEntry>::iterator it = c.entries.find(key);
	if (it != c.entries.end()) frameCacheDrop(c, it, dropped); // stored meanwhile by another instance
	// make room: drop the least recently used entries and values
	frameCacheMakeRoom(c, bytes, nullptr, dropped, droppedValues);
	FrameCacheEntry& stored = c.entries[key]; // may throw: the total is updated after
	stored.frames.swap(entry.frames);
	stored.bytes = bytes;
	stored.lastUse = ++c.clock;
	stored.warning.swap(entry.warning);
	c.bytes += bytes;
	if (!droppedValues.empty()) {
		const size_t persistentBytes = c.persistentBytes, nodes = persistentNodes(c);
		lock.unlock();
		persistentTestLog(persistentBytes, nodes);
	}
	return std::string();
}

// a hash of a buffer, appended to key in hex: four independent 64-bit lanes (xxHash64 rounds),
// each over every fourth 64-bit word
static void appendHash(std::string& key, const void* data, size_t size)
{
	static const unsigned long long P1 = 11400714785074694791ULL, P2 = 14029467366897019727ULL;
	unsigned long long acc[4] = { P1 + P2, P2, 0, 0 - P1 };
	const unsigned char* p = (const unsigned char*)data;
	size_t i = 0;
	for (; i + 32 <= size; i += 32) {
		for (int l = 0; l < 4; ++l) {
			unsigned long long w;
			memcpy(&w, p + i + 8 * l, 8);
			acc[l] += w * P2;
			acc[l] = (acc[l] << 31) | (acc[l] >> 33);
			acc[l] *= P1;
		}
	}
	for (; i < size; ++i) {
		acc[i & 3] = (acc[i & 3] ^ p[i]) * P1;
	}
	char buf[96];
	snprintf(buf, sizeof(buf), "%016llx%016llx%016llx%016llx", acc[0], acc[1], acc[2], acc[3]);
	key += buf;
}

// the number of channels that G'MIC gets of an input: RGB, or RGBA (see gmicInputImages)
static unsigned int inputSpectrum(const World& in)
{
	return in.opaque ? 3 : 4;
}

static string gmicInputName(const SequenceData* sequenceDataP, const GlobalData* globalDataP, unsigned int i); // (below)

// A newline, then the line of input i in the keys of the results and of the probes (frameCacheKey,
// probeKey): its G'MIC name (with its pos(dx,dy), see gmicInputName), size and number of channels
static string inputKeyLine(const SequenceData* sequenceDataP, const GlobalData* globalDataP, unsigned int i)
{
	const World& w = sequenceDataP->inWorld[i];
	return "\n" + gmicInputName(sequenceDataP, globalDataP, i) + " " + std::to_string(w.width) + "x" + std::to_string(w.height) + "x" +
		std::to_string(inputSpectrum(w));
}

// the key of the results: the plug-in, the command line and the input images (see above), each
// with its name, which has its pos(dx,dy) from Source (issue #319: a layer moved without a change
// of its pixels gives other results, as in probeKey)
static std::string frameCacheKey(const GlobalData* globalDataP, const std::string& cmd, const SequenceData* sequenceDataP, unsigned int nofImages)
{
	std::string key = std::to_string(globalDataP->pluginIndex) + "\n" + cmd;
	for (unsigned int i = 0; i < nofImages; ++i) {
		const World& w = sequenceDataP->inWorld[i];
		key += inputKeyLine(sequenceDataP, globalDataP, i) + ":";
		appendHash(key, w.data, (size_t)w.width * (size_t)w.height * inputSpectrum(w) * sizeof(float));
	}
	return key;
}

static vector<int> changedArguments(const SequenceData& before, const SequenceData& after,
	const GlobalData* globalDataP); // (below)

// The node's _persistent (GmicPersistent) as one render or run for the status sees it. It starts
// with the node's value if that was left by a run on the same inputs (the same key of their sizes,
// positions and pixels, as frameCacheKey's; computed only when there is a value to compare or to
// keep), and if the parameters have the values that the statuses of the runs that left it set
// (G'MIC-Qt sets them after each run, MainWindow::onPreviewImageAvailable(),
// onFullImageProcessingDone(); a render can't, and a filter's preview may read a value that it set
// with its state, e.g. Array [Random] [Jumble by Px]), else empty. done() gives it what a
// successful run left, with the run's status (also for the next run of the same render, value()),
// and replaces the node's value, unless the node's was emptied since. Null node: a run with no
// _persistent of a node, which starts empty.
class PersistentRun
{
public:
	PersistentRun(GmicPersistent* node, const SequenceData* sequenceDataP, const GlobalData* globalDataP, unsigned int nofImages)
		: _node(node), _sequenceDataP(sequenceDataP), _globalDataP(globalDataP), _nofImages(nofImages)
	{
		if (!_node) return;
		persistentUse(_node, 1); // (before reading it: never emptied while in use)
		_using = true;
		try {
			_start = _node->get();
		} catch (...) {
			finish();
			throw;
		}
		if (!_start.bytes || _start.bytes->empty() || _start.inputs != inputsKey()) return;
		for (const auto& arg : _start.statusArguments) {
			if (gmicArgument(_sequenceDataP, _globalDataP, arg.first) != arg.second) return;
		}
		_value = _start.bytes;
	}
	~PersistentRun()
	{
		try {
			finish();
		} catch (...) { // (C++ Core Guidelines C.36: not out of a destructor; the count is then off)
		}
	}
	// the last run left a value larger than the budget alone, which was not kept (for a warning on
	// the node)
	bool tooLarge() const { return _tooLarge; }
	// the runs are over: the value is no longer in use (see tooLarge() for the result). Called by
	// the destructor too.
	bool finish()
	{
		if (_using) {
			_using = false;
			persistentUse(_node, -1);
		}
		return _tooLarge;
	}
	PersistentRun(const PersistentRun&) = delete;
	PersistentRun& operator=(const PersistentRun&) = delete;
	// _persistent at the start of the next run (null: empty)
	const std::shared_ptr<const string>& value() const { return _value; }
	// after a successful run, not aborted: what it left in _persistent, and its status (GmicRunState)
	void done(string&& left, const vector<string>& status)
	{
		_value = left.empty() ? nullptr : std::make_shared<const string>(std::move(left));
		// the G'MIC arguments that the status sets, as G'MIC-Qt's parameters would have them
		if (!status.empty() && status.size() == gmicArguments(_globalDataP).size()) {
			if (!_params) _params = *_sequenceDataP;
			const SequenceData before = *_params;
			if (setStatusValues(status, _globalDataP, &*_params)) {
				for (const int i : changedArguments(before, *_params, _globalDataP)) {
					const auto same = [i](const std::pair<int, string>& a) { return a.first == i; };
					_statusArguments.erase(std::remove_if(_statusArguments.begin(), _statusArguments.end(), same), _statusArguments.end());
					_statusArguments.emplace_back(i, gmicArgument(&*_params, _globalDataP, i));
				}
			}
		}
		if (!_node) return;
		GmicPersistent::Value value;
		value.bytes = _value;
		if (_value) {
			value.inputs = inputsKey();
			value.statusArguments = _statusArguments;
		}
		_tooLarge = _node->set(_start, std::move(value)); // (the last run's)
	}

private:
	const string& inputsKey()
	{
		if (!_inputs) _inputs = frameCacheKey(_globalDataP, string(), _sequenceDataP, _nofImages);
		return *_inputs;
	}
	GmicPersistent* const _node;
	const SequenceData* const _sequenceDataP;
	const GlobalData* const _globalDataP;
	const unsigned int _nofImages;
	GmicPersistent::Value _start;
	std::shared_ptr<const string> _value;
	std::optional<string> _inputs;
	bool _using = false; // (see finish)
	bool _tooLarge = false; // (see finish)
	std::optional<SequenceData> _params; // the parameters with the values that the statuses set
	vector<std::pair<int, string>> _statusArguments; // those values (index in GlobalData::param, argument)
};

// the host purges its caches (kOfxActionPurgeCaches): drop all the entries (Natron renders
// through clones, so the instance purged is not the one that refers to the entries), and empty
// the node's _persistent (see gmic_plugin.h)
static void geometryCachePurge(); // (below)

void pluginPurgeCaches(GmicInstanceData& instanceData)
{
	if (instanceData.persistent()) instanceData.persistent()->clear();
	std::vector<CachedFrames> dropped; // freed after unlocking
	FrameCache& c = frameCache();
	std::lock_guard<std::mutex> lock(c.mutex);
	while (!c.entries.empty()) frameCacheDrop(c, c.entries.begin(), dropped);
	geometryCachePurge();
}

// Output Layer changed (any reason): not Frame, the instance's entry may be dropped now
void pluginOutputLayerChanged(GmicInstanceData& instanceData, int outputLayer)
{
	if (outputLayer != kOutputLayerFrame) {
		frameCacheRelease(&instanceData);
	}
}

// the frame number of Output Layer "Frame": the render time minus the first frame of Source (of
// the sequence, for a sequence generator), rounded to the nearest frame
static long long frameNumberOf(const SequenceData* sequenceDataP)
{
	return (long long)std::floor(sequenceDataP->frameTime - sequenceDataP->frameRangeStart + 0.5);
}

// The result that a render outputs, among nofImages > 0 results. Output Layer: 0 is Merged (a
// single image), k > 0 is "Layer -(k-1)", i.e. image [k-1], counted from the top of the stack like
// the inputs (Source = [0] = "Layer 0", the active layer in G'MIC-Qt, then the "Layer -1" input =
// [1]...). Past the last result: the last one. Frame: image [frame mod N] (see frameNumberOf;
// for a sequence generator, [frame], and [0] outside, as probeGeometry, see frameResult), or [0] if
// G'MIC kept only the one needed (selected, see kFrameSelectCommand).
static unsigned int resultIndexOf(const SequenceData* sequenceDataP, const GlobalData* globalDataP, unsigned int nofImages,
	long long frame, bool selected)
{
	int idx = (int)sequenceDataP->floatValue[PARAM_OUTPUT][0] - 1;
	if (outputIsFrame(sequenceDataP, globalDataP)) {
		const std::optional<size_t> k = frameResult(frame, nofImages, outputIsSequence(sequenceDataP, globalDataP));
		idx = (selected || !k) ? 0 : (int)*k;
	}
	if (idx < 0) idx = 0;
	if ((unsigned)idx >= nofImages) idx = (int)nofImages - 1;
	return (unsigned int)idx;
}

// The pos(x,y) of a G'MIC image name, read as G'MIC-Qt's GIMP host does (get_output_layer_props
// in host_gimp.cpp: integers, any one character between them); 0,0 if it has none. (G'MIC reads it
// the same way in kFrameSelectCommand: keep them alike, see POS_NAMES in
// tests/user_filters/functional/result_size.py.)
struct ImagePos
{
	int x = 0;
	int y = 0;
};
static ImagePos imagePosOf(const char* name)
{
	ImagePos pos;
	const char* const start = strstr(name, "pos(");
	if (!start) return pos;
	const char* p = start + 4;
	char* end = nullptr;
	const long x = strtol(p, &end, 10);
	if (end != p && *end && *end != ')') {
		p = end + 1;
		const long y = strtol(p, &end, 10);
		// (bounded, so that the region of definition stays far from the int range; an overflow
		// gives LONG_MIN or LONG_MAX, out of these bounds: no labs, undefined for LONG_MIN)
		if (end != p && *end == ')' && x >= -kMaxPos && x <= kMaxPos && y >= -kMaxPos && y <= kMaxPos) {
			pos.x = (int)x;
			pos.y = (int)y;
		}
	}
	return pos;
}

// Is a run's result a layout (issue #238): does any of images[0..n-1] have a non-zero pos(x,y)
// (tiles, speech bubbles, layers at an input's offset)? Its results are then placed from Source's
// top-left corner, as G'MIC-Qt places layers; otherwise none of them has a position of its own
// (no pos, G'MIC's default pos(0,0) of gui_set_layer_name..., an input's name or a "+" copy of it).
static bool runIsLayout(const gmic_interface_image* images, unsigned int n)
{
	// the one result that kFrameSelectCommand kept: the layout flag of all the results, in its name
	if (isFrameSelected(images, n)) {
		return std::string_view(images[0].name).substr(kFrameSelectedName.size(), kFrameSelectedLayout.size()) == kFrameSelectedLayout;
	}
	for (unsigned int i = 0; i < n; i++) {
		const ImagePos pos = imagePosOf(images[i].name);
		if (pos.x != 0 || pos.y != 0) return true;
	}
	return false;
}

// The geometry of a result of a run (runIsLayout: layout): its size, and in a layout the pos(x,y)
// of its name; otherwise at Source's bottom-left corner, the origin of OFX images (atSourceBottom)
static ResultGeometry resultGeometryOf(const gmic_interface_image& image, bool layout)
{
	ResultGeometry g;
	g.width = (int)image.width;
	g.height = (int)image.height;
	g.atSourceBottom = !layout;
	if (layout) {
		const ImagePos pos = imagePosOf(image.name);
		g.x = pos.x;
		g.y = pos.y;
	}
	return g;
}

static string gmicImageName(const string& clipName); // (below)

bool pluginKeepsResultSize()
{
	return hostSupportsMultiResolution();
}

// G'MIC's name of input image i: gmicImageName, with pos(dx,dy), the offset of its top-left corner
// from Source's (x to the right, y down), as G'MIC-Qt's GIMP host names each layer with its
// offset (host_gimp.cpp). Source and the inputs at its corner are pos(0,0).
static string gmicInputName(const SequenceData* sequenceDataP, const GlobalData* globalDataP, unsigned int i)
{
	const World& in = sequenceDataP->inWorld[i];
	const World& source = sequenceDataP->inWorld[0];
	string name = gmicImageName(in.name);
	int dx = in.origin_x - source.origin_x;
	int dy = (source.origin_y + source.height) - (in.origin_y + in.height);
	const int ds = downsampleFactorOf(sequenceDataP, globalDataP);
	if (ds > 1) { // (issue #310, see fullCommand)
		dx = scaledOffset(dx, 1. / ds);
		dy = scaledOffset(dy, 1. / ds);
	}
	if (dx != 0 || dy != 0) {
		name.replace(0, std::string("pos(0,0)").size(), "pos(" + std::to_string(dx) + "," + std::to_string(dy) + ")");
	}
	return name;
}

// the names of the input images[0..nofImages-1] of a run (see gmicInputName)
static void nameInputImages(const SequenceData* sequenceDataP, const GlobalData* globalDataP, unsigned int nofImages,
                            gmic_interface_image* images)
{
	for (unsigned int i = 0; i < nofImages; i++) {
		const string name = gmicInputName(sequenceDataP, globalDataP, i);
		strncpy(images[i].name, name.c_str(), sizeof(images[i].name) - 1);
		images[i].name[sizeof(images[i].name) - 1] = '\0';
	}
}

// The time budget of a prediction, in seconds: all its G'MIC runs (probes and the preview runs of
// preview-first filters), a safety limit (most probes run on small images, in a fraction of a
// second); past it, G'MIC is stopped, and the output keeps Source's region of definition (logged).
// Automatic (issue #228): kPredictionTimeLimit in an interactive host, whose GUI waits for the
// region of definition (in Natron, its main thread); kBackgroundPredictionTimeLimit in a host
// that renders in the background (kOfxImageEffectHostPropIsBackground: NatronRenderer, natron -b),
// which has no GUI to block, so that slow filters (e.g. Nonscape - Woods, about 3 minutes a
// probe) are usually not cropped, while a filter that never ends on the probe images doesn't hang
// the render. The node's Size Prediction Limit, if not 0, replaces the interactive limit, and in a
// background host raises the automatic one (a limit set for the GUI never shortens final renders).
static const double kPredictionTimeLimit = 10.;
static const double kBackgroundPredictionTimeLimit = 1800.;
using Deadline = std::chrono::steady_clock::time_point;

static bool hostIsBackground()
{
	const OFX::ImageEffectHostDescription* const host = OFX::getImageEffectHostDescription();
	return host && host->hostIsBackground;
}

// the time limit of a prediction with these values, in seconds, from the node's Size Prediction
// Limit (not animated, so the same at every time; 0 is automatic): see kPredictionTimeLimit
static double predictionTimeLimit(const SequenceData& sequenceData, const GlobalData& globalData)
{
	const GlobalData* const globalDataP = &globalData;
	const float limit = sequenceData.floatValue[PARAM_PREDICTION_LIMIT][0];
	const double set = limit > 0.f ? (double)limit : 0.;
	if (hostIsBackground()) return std::max(set, kBackgroundPredictionTimeLimit);
	return set > 0. ? set : kPredictionTimeLimit;
}

// One prediction (see pluginResultGeometry): its deadline, and whether a run failed for a reason
// that may not happen again (C++ Core Guidelines F.17: in-out, through every probe): a timeout, out
// of memory or another exception, unlike G'MIC's own errors. A prediction with such a failure is
// not kept.
struct PredictionRun
{
	double limit = kPredictionTimeLimit; // seconds (see predictionTimeLimit)
	Deadline deadline;
	bool transient = false;
	bool timedOut = false;
	bool capped = false; // timed out because an earlier run of the plug-in was still going (abandonedRunGoing)
};

// How long a probe's caller waits past its deadline: for G'MIC to stop (gmicCallTimed), or for
// another caller's probe of the same key (geometryCacheFind). G'MIC stops at its next check of
// the abort flag, which some commands make only after a long step (seconds, or minutes on a loaded
// host). Past it, the caller goes on as on a timeout, so that the host's thread (its main thread,
// for a region of definition) is never held much longer than the prediction's limit.
static const std::chrono::seconds kStopGrace(2);

// A run of gmicCallTimed, shared by the caller and its worker thread (C++ Core Guidelines CP.24,
// CP.32: a thread that may outlive its caller's frame uses only what it shares the ownership of):
// its state, G'MIC's abort flag, and owner, which owns what the run's GmicCall points to (images,
// options, command lines), so that a run whose caller stopped waiting finishes with them
struct TimedCall
{
	GmicCallData d;
	// G'MIC's abort flag, written by the caller and read by G'MIC's threads: a plain bool, since
	// G'MIC's API takes a bool* (C++ Core Guidelines CP.2: the same upstream design as in
	// gmicCallAbortable, which gmic-qt shares; a stale value only delays the stop by one of G'MIC's
	// checks)
	bool isAbort = false;
	// G'MIC's progress index, written by G'MIC and read by the caller (the same upstream design as
	// isAbort, see gmicCallAbortable): only with a HostProgress (see gmicCallTimed)
	float progress = -1.f;
	std::shared_ptr<const void> owner;
	const void* plugin = nullptr; // the plug-in that the run is for (only compared: abandonedRunGoing)
};

#ifndef _WIN32
static void* gmicTimedCallThread(void* arg)
#else
static DWORD WINAPI gmicTimedCallThread(LPVOID arg)
#endif
{
	// (the worker's share of the run, released when the run is done)
	const std::unique_ptr<std::shared_ptr<TimedCall>> t(static_cast<std::shared_ptr<TimedCall>*>(arg));
	gmicCallRun(&(*t)->d);
	return 0;
}

// The runs of gmicCallTimed whose callers stopped waiting: each stops at G'MIC's next check of its
// abort flag: probes, and runs for the status after an edit (pluginRunStatus). While one of a
// plug-in's runs goes on, the plug-in's next probes and runs after an edit don't start
// (abandonedRunGoing): on a host that G'MIC's runs already overload, a drag would otherwise start
// one more run at each step, each holding the host for the whole limit. Each of them joins those
// that are done, and sets the flag of the others again (G'MIC resets it when its interpreter
// starts); the binary's last unload joins them all (pluginJoinAbandonedRuns), before the host
// unloads the binary whose code they run. Never destroyed: at exit, the runs' data would be freed
// after the static data that it uses. (A list: its entries move out with splice, which doesn't
// throw.)
using AbandonedRunList = std::list<std::pair<GmicWorker, std::shared_ptr<TimedCall>>>;
struct AbandonedRuns
{
	std::mutex mutex;
	AbandonedRunList runs;
};

static AbandonedRuns& abandonedRuns()
{
	static AbandonedRuns* const runs = new AbandonedRuns;
	return *runs;
}

// joins the abandoned runs that are done (their threads are returning), or all of them if all,
// setting the abort flag of the others: outside the registry's lock (C++ Core Guidelines CP.43),
// which the probes of other threads take. With all, sets each run's flag again every 50 ms until
// it is done (G'MIC resets the flag when its interpreter starts).
static void joinAbandonedRuns(bool all) noexcept
{
	AbandonedRunList ended;
	{
		AbandonedRuns& a = abandonedRuns();
		std::lock_guard<std::mutex> lock(a.mutex);
		for (auto it = a.runs.begin(); it != a.runs.end();) {
			bool done;
			{
				std::lock_guard<std::mutex> runLock(it->second->d.mutex);
				done = it->second->d.done;
				if (!done) it->second->isAbort = true;
			}
			const auto next = std::next(it);
			if (done || all) ended.splice(ended.end(), a.runs, it);
			it = next;
		}
	}
	for (auto& r : ended) {
		TimedCall& t = *r.second;
		try {
			std::unique_lock<std::mutex> lock(t.d.mutex);
			while (!t.d.cond.wait_for(lock, std::chrono::milliseconds(50), [&t] { return t.d.done; })) {
				t.isAbort = true;
			}
		} catch (...) {
			// (waiting failed, e.g. std::system_error from the mutex: the join waits)
		}
		r.first.join();
	}
	// (ended frees the runs' data here, owner included, outside the lock)
}

// true if a run of plugin whose caller stopped waiting is still going (after joining those that
// are done)
static bool abandonedRunGoing(const void* plugin) noexcept
{
	joinAbandonedRuns(false);
	AbandonedRuns& a = abandonedRuns();
	std::lock_guard<std::mutex> lock(a.mutex);
	return std::any_of(a.runs.begin(), a.runs.end(), [plugin](const AbandonedRunList::value_type& r) { return r.second->plugin == plugin; });
}

void pluginJoinAbandonedRuns() noexcept
{
	joinAbandonedRuns(true);
}

// the worker of t runs on, unjoined (see AbandonedRuns); if it can't be registered (out of
// memory), waits for it
static void abandonRun(GmicWorker worker, std::shared_ptr<TimedCall> t) noexcept
{
	try {
		AbandonedRuns& a = abandonedRuns();
		std::lock_guard<std::mutex> lock(a.mutex);
		a.runs.emplace_back(worker, std::move(t));
		return;
	} catch (...) {
	}
	worker.join();
}

// gmic_plugin_call() on a worker thread (GmicWorker), as a render's runs: stopped at deadline, then
// *timedOut is true (G'MIC's result, which it returns, is then incomplete: discard it). It returns
// at most kStopGrace after the deadline: if G'MIC has not stopped by then, it returns -1 with
// *timedOut, and the run finishes in the background, which must not touch the caller's frame:
// owner must own all that call points to (the images, *call.options, the command line...), which
// the caller then leaves alone; filter is the filter that the run is for (abandonedRunGoing, and
// the log line of a run left in the background). With hostProgress (the runs for the status,
// HostProgress::Mode::kPress), every poll updates the host's progress, and the user's Cancel stops
// the run as the deadline does (then hostProgress->cancelled(), and *timedOut stays false): it also
// returns at most kStopGrace after the Cancel. Deadline::max(): no deadline, only the Cancel.
// Throws std::system_error if no thread can be started (the caller's thread would have no bound).
static int gmicCallTimed(const GmicCall& call, Deadline deadline, bool* timedOut, std::shared_ptr<const void> owner,
	const EffectData& filter, HostProgress* hostProgress = nullptr)
{
	*timedOut = false;
	if (std::chrono::steady_clock::now() >= deadline) {
		*timedOut = true;
		return -1;
	}
	gmic_interface_options* const options = call.options;
	const auto t = std::make_shared<TimedCall>();
	t->d.call = call;
	t->d.result = -1;
	t->d.done = false;
	t->owner = std::move(owner);
	t->plugin = &filter;
	options->p_is_abort = &t->isAbort;
	options->p_progress = hostProgress ? &t->progress : NULL;
	GmicWorker worker;
	auto workerShare = std::make_unique<std::shared_ptr<TimedCall>>(t);
	if (!worker.start(gmicTimedCallThread, workerShare.get())) {
		options->p_is_abort = NULL;
		options->p_progress = NULL;
		throw std::system_error(std::make_error_code(std::errc::resource_unavailable_try_again), "no thread could be started");
	}
	workerShare.release(); // (the worker's now: gmicTimedCallThread)
	bool done = false;
	// when the run is asked to stop: its deadline, or the user's Cancel (also one before the run)
	Deadline stop = (hostProgress && hostProgress->cancelled()) ? std::chrono::steady_clock::now() : deadline;
	try {
		std::unique_lock<std::mutex> lock(t->d.mutex);
		while (!t->d.cond.wait_for(lock, std::chrono::milliseconds(50), [&t] { return t->d.done; })) {
			if (hostProgress && !hostProgress->cancelled()) {
				// (the host's code, which may process its events: not under the run's lock, C++ Core
				// Guidelines CP.22)
				lock.unlock();
				const bool cancelled = hostProgress->update(t->progress);
				lock.lock();
				if (cancelled) stop = std::min(stop, std::chrono::steady_clock::now());
				if (t->d.done) break;
			}
			const auto now = std::chrono::steady_clock::now();
			if (now >= stop) {
				if (now >= deadline) *timedOut = true;
				t->isAbort = true; // (on every poll: G'MIC resets the flag when its interpreter starts)
				if (now >= stop + kStopGrace) break;
			}
		}
		done = t->d.done;
	} catch (...) {
		t->isAbort = true;
		worker.join();
		options->p_is_abort = NULL;
		options->p_progress = NULL;
		throw;
	}
	if (!done) {
		// (options->p_is_abort and p_progress stay set: the worker may not have read them yet)
		abandonRun(worker, t);
		gmicLog("G'MIC: %s: a stopped run has not ended %d s later: it goes on in the background\n", filter.name.c_str(),
		        (int)kStopGrace.count());
		return -1;
	}
	worker.join();
	options->p_is_abort = NULL;
	options->p_progress = NULL;
	if (t->d.exception) std::rethrow_exception(t->d.exception);
	return t->d.result;
}

// The result images of a run, freed on destruction (C++ Core Guidelines R.1), except the inputs'
// buffers, which a result may share
struct GmicResultImages
{
	std::vector<gmic_interface_image> images;
	unsigned int nofImages = 0;
	std::vector<const void*> inputs;
	explicit GmicResultImages(size_t maxImages) : images(maxImages) {}
	GmicResultImages(const GmicResultImages&) = delete;
	GmicResultImages& operator=(const GmicResultImages&) = delete;
	~GmicResultImages()
	{
		for (unsigned int i = 0; i < nofImages; i++) {
			if (images[i].data && std::find(inputs.begin(), inputs.end(), images[i].data) == inputs.end()) {
				gmic_delete_external((float*)images[i].data);
			}
		}
	}
};

// What a probe found: the geometry of every result, in order (empty: G'MIC failed, gave no result,
// or the probe failed), and whether Output Layer "Frame" kept only the one of its frame
// (kFrameSelectCommand, as a render with too many or too large results)
struct ProbeResult
{
	std::vector<ResultGeometry> results;
	bool selected = false;
	bool outside = false; // selected, a sequence generator's frame outside the results (isFrameOutside)
	bool anyAlpha = false; // a result has an alpha channel (2 or 4 channels, see pluginResultIsOpaque)
};

// The probes' results, by command line and input sizes, shared by all instances and their render
// clones, behind a mutex. At most kMaxGeometries entries, the least recently used dropped first.
// Single flight: a lookup of a key whose probe is running waits for it.
static const size_t kMaxGeometries = 1024;
struct GeometryEntry
{
	bool done = false; // false while its probe runs
	ProbeResult result;
	std::list<const string*>::iterator lru; // (done only) its place in GeometryCache::lru
};
struct GeometryCache
{
	std::mutex mutex;
	std::condition_variable cond; // a probe is done
	std::map<string, GeometryEntry> entries;
	std::list<const string*> lru; // the keys of the done entries, least recently used first
};

static GeometryCache& geometryCache()
{
	static GeometryCache cache;
	return cache;
}

// What geometryCacheFind found
enum class GeometryFind
{
	kDone, // the done entry
	kClaimed, // no entry: a new running one, which the caller must finish with geometryCacheStore
	kBusy, // an entry whose probe was still running at the end of the wait
};

// the done entry of key (in result), after waiting for its running probe until until; or, if there
// is none, a new running entry
static GeometryFind geometryCacheFind(const string& key, ProbeResult& result, Deadline until)
{
	GeometryCache& c = geometryCache();
	std::unique_lock<std::mutex> lock(c.mutex);
	for (;;) {
		const auto it = c.entries.find(key);
		if (it == c.entries.end()) {
			c.entries.emplace(key, GeometryEntry());
			return GeometryFind::kClaimed;
		}
		if (it->second.done) {
			c.lru.splice(c.lru.end(), c.lru, it->second.lru);
			result = it->second.result;
			return GeometryFind::kDone;
		}
		if (std::chrono::steady_clock::now() >= until) return GeometryFind::kBusy;
		c.cond.wait_until(lock, until);
	}
}

// the done entry of key (and true), now the most recently used, without waiting for a running
// probe or adding an entry; false if there is none
static bool geometryCachePeek(const string& key, ProbeResult& result)
{
	GeometryCache& c = geometryCache();
	std::lock_guard<std::mutex> lock(c.mutex);
	const auto it = c.entries.find(key);
	if (it == c.entries.end() || !it->second.done) return false;
	c.lru.splice(c.lru.end(), c.lru, it->second.lru);
	result = it->second.result;
	return true;
}

// finishes the running entry of key: keeps result if keep, else drops the entry (a timeout, out of
// memory: the next lookup probes again)
static void geometryCacheStore(const string& key, const ProbeResult& result, bool keep) noexcept
{
	GeometryCache& c = geometryCache();
	{
		std::lock_guard<std::mutex> lock(c.mutex);
		const auto it = c.entries.find(key);
		if (it != c.entries.end() && !it->second.done) {
			if (!keep) {
				c.entries.erase(it);
			} else {
				try {
					it->second.result = result;
					it->second.lru = c.lru.insert(c.lru.end(), &it->first);
					it->second.done = true;
				} catch (...) {
					c.entries.erase(it); // (out of memory: the next lookup probes again)
				}
			}
			while (c.lru.size() > kMaxGeometries) {
				const auto oldest = c.entries.find(*c.lru.front());
				c.lru.pop_front();
				if (oldest != c.entries.end()) c.entries.erase(oldest); // (by iterator: the key is in the node)
			}
		}
	}
	c.cond.notify_all();
}

// the done entry of key, if any, without waiting or probing; it becomes the most recently used
static bool geometryCacheLookup(const string& key, ProbeResult& result)
{
	GeometryCache& c = geometryCache();
	std::lock_guard<std::mutex> lock(c.mutex);
	const auto it = c.entries.find(key);
	if (it == c.entries.end() || !it->second.done) return false;
	c.lru.splice(c.lru.end(), c.lru, it->second.lru);
	result = it->second.result;
	return true;
}

// a done entry for key, unless one with a result is there (it becomes the most recently used) or
// one is running; an entry without a result is replaced (the predictions, see pluginResultGeometry,
// and the geometries that renders measured, see rememberRenderedGeometry)
static void geometryCachePut(const string& key, const ProbeResult& result) noexcept
{
	try {
		{
			GeometryCache& c = geometryCache();
			std::lock_guard<std::mutex> lock(c.mutex);
			const auto it = c.entries.find(key);
			if (it != c.entries.end()) {
				if (!it->second.done) return;
				if (!it->second.result.results.empty()) {
					c.lru.splice(c.lru.end(), c.lru, it->second.lru);
					return;
				}
				c.lru.erase(it->second.lru);
				c.entries.erase(it);
			}
			c.entries.emplace(key, GeometryEntry());
		}
		geometryCacheStore(key, result, true);
	} catch (...) {
	}
}

// kOfxActionPurgeCaches: the probes' results go too (not the running entries)
static void geometryCachePurge()
{
	GeometryCache& c = geometryCache();
	std::lock_guard<std::mutex> lock(c.mutex);
	while (!c.lru.empty()) {
		const auto it = c.entries.find(*c.lru.front());
		c.lru.pop_front();
		if (it != c.entries.end()) c.entries.erase(it);
	}
}

// What the G'MIC runs of a probe use (see gmicCallTimed: a run that doesn't stop in time keeps it
// until it is done): the images, the inputs' buffers, the options (its own: a render of the same
// instance may run at the same time; after customCommands, which they point into), the command
// lines, and what the preview command left. Not the copies of the folder parameters
// (ScratchFolders), removed when the probe returns: a run that is still going then fails to read
// or write them, with a G'MIC error that nobody reads (on Windows, a file that it has open there
// keeps the temporary folder, whose removal fails, logged).
struct ProbeData
{
	std::vector<std::vector<float>> buffers;
	GmicResultImages out;
	string customCommands;
	GmicInstanceData instance;
	string previewCmd;
	string cmd;
	GmicRunState state;
	ProbeData(unsigned int nofImages, size_t maxImages) : buffers(nofImages), out(maxImages) {}
};

// One probe (see pluginResultGeometry): the filter's command line cmd (without the thread count),
// then suffix, on opaque gradient images of the inputs' sizes, as the render runs it (the preview
// command first if the filter needs its state). key: its entry in the cache. Returns at most
// kStopGrace after run's deadline, also when another caller's probe of key is running.
static ProbeResult probeRun(SequenceData& probe, const GlobalData* globalDataP, unsigned int nofImages, const string& key,
	const string& suffix, PredictionRun& run)
{
	ProbeResult result;
	const EffectData& effectData = effectDataOf(globalDataP);
	switch (geometryCacheFind(key, result, run.deadline + kStopGrace)) {
	case GeometryFind::kDone:
		return result;
	case GeometryFind::kBusy:
		run.transient = run.timedOut = true;
		gmicLog("G'MIC: %s: another run that measures the result's size was still going at the end of this one's limit "
		        "(%g s): the output keeps Source's size\n", effectData.name.c_str(), run.limit);
		return result;
	case GeometryFind::kClaimed:
		break;
	}
	// the entry is running: finish it on every path, so that the lookups waiting for it go on.
	// Only G'MIC's own results are kept, errors included; not a timeout, out of memory or another
	// exception, so that one slow run doesn't keep Source's size for the key
	struct Store {
		const string& key;
		ProbeResult& result;
		bool keep = false;
		~Store() { geometryCacheStore(key, result, keep); }
	} store{ key, result };
	if (run.timedOut || std::chrono::steady_clock::now() >= run.deadline) {
		// this prediction is out of time (e.g. the fallback at full size after its timed-out probe,
		// whose run may still go on): a plain timeout, never capped by its own run
		if (!run.timedOut) {
			gmicLog("G'MIC: %s: measuring the result's size took more than %g s: stopped, the output keeps Source's size\n",
			        effectData.name.c_str(), run.limit);
		}
		run.transient = run.timedOut = true;
		return result;
	}
	if (abandonedRunGoing(&effectData)) {
		run.transient = run.timedOut = run.capped = true;
		gmicLog("G'MIC: %s: an earlier run of the filter, which was stopped, is still running: the output keeps Source's size\n",
		        effectData.name.c_str());
		return result;
	}
	SequenceData* const sequenceDataP = &probe;
	// (after the key, made with the user's folders: the probe's own)
	const ScratchFolders scratch(probe, globalDataP);
	if (scratch.tooLarge()) {
		// (once per key: a lookup that finds it returns above)
		gmicLog("G'MIC: %s: a folder parameter has more than %zu files or %u MB: the run that measures the result "
		        "gets an empty copy of it\n", effectData.name.c_str(), kScratchCopyFiles, (unsigned)(kScratchCopyBytes >> 20));
	}
	try {
		// opaque, not uniform: filters that crop a uniform border (autocrop) or the transparent
		// parts would find no or a smaller image on blank or transparent inputs
		const auto data = std::make_shared<ProbeData>(nofImages, (size_t)maxResultsOf(sequenceDataP, globalDataP));
		GmicResultImages& out = data->out;
		gmic_interface_image* const images = out.images.data();
		for (unsigned int i = 0; i < nofImages; i++) {
			World& in = sequenceDataP->inWorld[i];
			const size_t plane = (size_t)in.width * (size_t)in.height;
			data->buffers[i].resize(plane * 4);
			float* const p = data->buffers[i].data();
			for (int y = 0; y < in.height; y++) {
				for (int x = 0; x < in.width; x++) {
					const size_t k = (size_t)y * (size_t)in.width + (size_t)x;
					p[k] = 255.f * (float)x / (float)std::max(1, in.width - 1);
					p[plane + k] = 255.f * (float)y / (float)std::max(1, in.height - 1);
					p[2 * plane + k] = 255.f * (float)((x + y) % 64) / 63.f;
					p[3 * plane + k] = 255.f;
				}
			}
			in.data = p;
			out.inputs.push_back(p);
			images[i].width = in.width;
			images[i].height = in.height;
			images[i].data = p;
			images[i].spectrum = inputSpectrum(in);
			images[i].depth = 1;
			images[i].format = E_FORMAT_FLOAT;
			images[i].is_interleaved = false;
		}
		nameInputImages(sequenceDataP, globalDataP, nofImages, images);
		// (both runs: in, the number of inputs; out, of results, freed with data)
		out.nofImages = nofImages;
		GmicInstanceData& instance = data->instance;
		instance.options().no_inplace_processing = true;
		const bool preview = effectData.previewOnly || sequenceDataP->floatValue[PARAM_PREVIEW][0] > 0;
		const bool previewFirst = !preview && effectData.previewFirst;
		const string threads = gmicThreadsPrefix();
		bool previewDone = false;
		bool timedOut = false;
		const auto runDone = [&](int status) {
			if (timedOut) {
				run.transient = run.timedOut = true;
				gmicLog("G'MIC: %s: measuring the result's size took more than %g s: stopped, the output keeps Source's size\n",
				        effectData.name.c_str(), run.limit);
			}
			return status == 0 && !timedOut;
		};
		if (previewFirst) {
			// as pluginProcess: the preview command first, for the _persistent and the status that
			// the main command may need (they may change the result's size)
			data->previewCmd = threads + fullCommand(sequenceDataP, globalDataP, &instance, nofImages, GmicRun::kPreviewState, data->customCommands);
			GmicCall call;
			call.cmd = data->previewCmd.c_str();
			call.nofImages = &out.nofImages;
			call.images = images;
			call.maxImages = (unsigned int)out.images.size();
			call.options = &instance.options();
			call.stateOut = &data->state;
			call.results = GmicResults::kDiscard;
			previewDone = runDone(gmicCallTimed(call, run.deadline, &timedOut, data, effectData));
			if (timedOut) return result; // (data is the run's, if it goes on)
		}
		data->cmd = threads + fullCommand(sequenceDataP, globalDataP, &instance, nofImages, preview ? GmicRun::kPreview : GmicRun::kMain,
			data->customCommands, previewDone ? &data->state.status : nullptr) + suffix;
		GmicCall call;
		call.cmd = data->cmd.c_str();
		call.nofImages = &out.nofImages;
		call.images = images;
		call.maxImages = (unsigned int)out.images.size();
		call.options = &instance.options();
		if (previewDone) call.persistentIn = std::make_shared<const string>(std::move(data->state.persistent));
		const int status = gmicCallTimed(call, run.deadline, &timedOut, data, effectData);
		// (timedOut: data is the run's, if it goes on; else, with status 0, the results, freed with
		// data, also if discarded)
		if (!runDone(status)) {
			if (!timedOut) {
				store.keep = true; // (G'MIC's own error: the same on the next lookup)
				gmicLog("G'MIC: %s: the run that measures the result's size failed (%s)\n",
				        effectData.name.c_str(), instance.options().error_message_buffer);
			}
			return result;
		}
		const unsigned int n = out.nofImages;
		result.selected = outputIsFrame(sequenceDataP, globalDataP) && isFrameSelected(images, n);
		result.outside = result.selected && isFrameOutside(images, n);
		const bool layout = runIsLayout(images, n);
		for (unsigned int i = 0; i < n; i++) {
			result.results.push_back(images[i].data ? resultGeometryOf(images[i], layout) : ResultGeometry());
			result.anyAlpha = result.anyAlpha || images[i].spectrum == 2 || images[i].spectrum == 4;
		}
		store.keep = true;
		if (n == 0) {
			gmicLog("G'MIC: %s: the run that measures the result's size gave no image\n", effectData.name.c_str());
		}
	} catch (const std::bad_alloc&) {
		result = ProbeResult();
		run.transient = true;
		gmicLog("G'MIC: %s: not enough memory for a run that measures the result's size\n", effectData.name.c_str());
	} catch (const std::exception& e) {
		result = ProbeResult();
		run.transient = true;
		gmicLog("G'MIC: %s: the run that measures the result's size failed (%s)\n", effectData.name.c_str(), e.what());
	} catch (...) {
		result = ProbeResult();
		run.transient = true;
		gmicLog("G'MIC: %s: the run that measures the result's size failed\n", effectData.name.c_str());
	}
	return result;
}

// The key of a probe of these inputs: the command line of the render (without the thread count, and
// without the status of a preview run, which only depends on what the key holds), and the inputs'
// sizes, offsets and channel counts, and the files of the folder() parameters, which the probes
// read (folderFingerprints). Not the frame (Output Layer "Frame"): one run gives every frame's
// result, unless G'MIC kept only one (selected), as in the render.
static string probeKey(SequenceData& probe, const GlobalData* globalDataP, unsigned int nofImages)
{
	SequenceData* const sequenceDataP = &probe;
	GmicInstanceData instance;
	string customCommands;
	const bool preview = effectDataOf(globalDataP).previewOnly || sequenceDataP->floatValue[PARAM_PREVIEW][0] > 0;
	string key = fullCommand(sequenceDataP, globalDataP, &instance, nofImages, preview ? GmicRun::kPreview : GmicRun::kMain, customCommands);
	instance.options().custom_commands = NULL;
	for (unsigned int i = 0; i < nofImages; i++) {
		key += inputKeyLine(sequenceDataP, globalDataP, i);
	}
	return key + folderFingerprints(sequenceDataP, globalDataP);
}

// The geometry of the result that a render of probe's inputs (their sizes and offsets) outputs,
// from one probe of them (probeRun, cached); empty if it failed or gave no or an empty result.
// count: the number of results (0 if it failed).
static std::optional<ResultGeometry> probeGeometry(SequenceData& probe, const GlobalData* globalDataP, unsigned int nofImages,
	unsigned int& count, PredictionRun& run)
{
	SequenceData* const sequenceDataP = &probe;
	const EffectData& effectData = effectDataOf(globalDataP);
	count = 0;
	string key = probeKey(probe, globalDataP, nofImages);
	const long long frame = frameNumberOf(sequenceDataP);
	const bool frameMode = outputIsFrame(sequenceDataP, globalDataP);
	const string budget = "," + std::to_string(kMaxFrameResults) + "," + std::to_string((unsigned long long)frameCacheBudget()) +
		(outputIsSequence(sequenceDataP, globalDataP) ? ",1" : ",0");
	ProbeResult r = probeRun(probe, globalDataP, nofImages, key, frameMode ? " -_openfx_gmic_frame_select 0" + budget : string(), run);
	if (frameMode && r.selected) {
		// too many or too large results: the render runs the filter for each frame, so does this
		const ProbeResult first = r; // frame 0's
		key += "\nframe " + std::to_string(frame);
		r = probeRun(probe, globalDataP, nofImages, key, " -_openfx_gmic_frame_select " + std::to_string(frame) + budget, run);
		// a sequence generator's frame past its results (transparent black): frame 0's geometry, as
		// resultIndexOf gives when all are kept
		if (r.outside) r = first;
	}
	if (r.results.empty()) return std::nullopt;
	count = (unsigned int)r.results.size();
	const ResultGeometry& g = r.results[resultIndexOf(sequenceDataP, globalDataP, count, frame, r.selected)];
	if (g.width <= 0 || g.height <= 0) {
		gmicLog("G'MIC: %s: the run that measures the result's size gave an empty image\n", effectData.name.c_str());
		return std::nullopt;
	}
	return g;
}

// The probes' sizes: Source's long side, in pixels (maintainer's decision on #175: small probes and
// an affine fit, instead of a run at full size). Large enough that the filters' usual fixed borders
// and outlines (a few to some 20 pixels) leave most of the image; multiples of 16, so that the
// common percentages (50%, 25%, 12.5%, 150%...) of the long side are whole numbers. Two sizes give
// the fit; the third one checks it, since a line goes through any two points: a size that isn't
// an affine function of the input's (e.g. one that depends on W*H) fails it. They keep Source's
// proportions, so that sizes in percent of max(w,h) or min(w,h) (e.g. Frame [Regular]) stay
// affine functions of the width and of the height.
static const int kProbeSizes[3] = { 64, 80, 96 };
// The refinement's thin probes (see resultGeometry): Source's real width x kThinSize, and
// kThinSize x its real height
static const int kThinSize = 48;
// about the pixels of the three small probes (64x48 + 80x60 + 96x72 for a 4:3 Source)
static const double kSmallProbesPixels = 15000.;
// The check probe: Source's long side at kCheckSize pixels, its proportions kept (about 2% of
// 1920x1080's pixels). Every prediction must give it (exactly, or within a pixel for a joint
// fit), or the size is measured at full size: the small and thin probes never have both a large
// width and a large height, so a weak product such as W*H/1024 fits them within a pixel, and only
// shows at a probe where both are large.
static const int kCheckSize = 256;
// The first small probe slower than this, in seconds (a sixth of the GUI's budget,
// kPredictionTimeLimit): a slow filter, whose time at the real size is extrapolated from the first
// two small probes, linearly in pixels. If that is less than the other four probes would cost
// (about kRemainingProbes times the second one), as for a filter whose time doesn't depend on the
// image's size (a generator), the size is measured at full size, without them (issue #228). A
// filter that is slow per pixel keeps the small probes: at full size, it would cost a full render.
// The probes are only 1296 pixels apart (64 and 80 pixels wide, 16:9), and the extrapolation
// multiplies the difference of their times by about 1600 for an HD Source: the second probe's
// time is first reduced by kTimingNoise times the first one's, so that a generator whose times
// jitter by up to about 20% still gives about its first probe's time. A filter that is linear in
// pixels (the second probe about 1.56 times the first) still extrapolates to about a full render.
// The trade-off: a filter with up to about 40% of its time per pixel at the first probe takes the
// shortcut too, which costs at most one more render at full size, and only matters in a background
// host (in an interactive one, the six probes of such a filter run past the limit as well).
static const double kSlowProbeTime = kPredictionTimeLimit / 6.;
static const double kRemainingProbes = 4.;
static const double kTimingNoise = 1.25;

// A fit Y = a*X + b of a size or an offset against Source's width or height (see fitAxis)
struct AxisFit
{
	double a = 0.;
	double b = 0.;
	bool snapped = false; // a = p/q with q a power of 2 up to 16, b an integer: exact
	int at(int x) const { return (int)std::lround(a * x + b); }
};

// The fit of Y against X over the probes, if it is affine. a is first tried as p/q, q = 1, 2, 4, 8
// or 16 (2, 3/2, 1/4...), with an integer b, within half a pixel of every probe (the rounding of a
// size in percent): sizes in percent of the image plus fixed borders are then exact (snapped).
// Only powers of 2: with other denominators, an irrational slope (a rotation's) can pass for a
// fraction over sizes 32 pixels apart (e.g. 15/13). Else the least-squares fit, within 1 pixel of
// every probe, not snapped: its slope is only known to about 1/32, which the refinement corrects.
// Empty if no fit is close enough: not an affine function.
static std::optional<AxisFit> fitAxis(const int* X, const int* Y) // (the 3 small probes)
{
	const double mx = (X[0] + X[1] + X[2]) / 3., my = (Y[0] + Y[1] + Y[2]) / 3.;
	double sxx = 0., sxy = 0.;
	for (int k = 0; k < 3; k++) {
		sxx += (X[k] - mx) * (X[k] - mx);
		sxy += (X[k] - mx) * (Y[k] - my);
	}
	if (!(sxx > 0.)) return std::nullopt;
	const double slope = sxy / sxx;
	const auto fits = [&](double a, double b, double tolerance) {
		for (int k = 0; k < 3; k++) {
			if (std::fabs(a * X[k] + b - Y[k]) > tolerance + 1e-9) return false;
		}
		return true;
	};
	AxisFit f;
	for (int q = 1; q <= 16; q *= 2) {
		f.a = std::round(slope * q) / q;
		f.b = std::round(my - f.a * mx);
		if (fits(f.a, f.b, 0.5)) {
			f.snapped = true;
			return f;
		}
	}
	f.a = slope;
	f.b = my - slope * mx;
	if (fits(f.a, f.b, 1.)) return f;
	return std::nullopt;
}

// A fit Y = a*W + c*H + b (see fitPlane)
struct PlaneFit
{
	double a = 0., c = 0., b = 0.;
	double value(int w, int h) const { return a * w + c * h + b; }
	int at(int w, int h) const { return (int)std::lround(value(w, h)); }
};

// The least-squares fit Y = a*W + c*H + b over n probes of sizes (W[k], H[k]), if it is within 1
// pixel of every probe
static std::optional<PlaneFit> fitPlane(const int* W, const int* H, const int* Y, int n)
{
	// the normal equations, solved by Cramer's rule (3x3)
	double m[3][3] = {}, v[3] = {};
	for (int k = 0; k < n; k++) {
		const double r[3] = { (double)W[k], (double)H[k], 1. };
		for (int i = 0; i < 3; i++) {
			for (int j = 0; j < 3; j++) m[i][j] += r[i] * r[j];
			v[i] += r[i] * Y[k];
		}
	}
	const auto det = [](const double (&a)[3][3]) {
		return a[0][0] * (a[1][1] * a[2][2] - a[1][2] * a[2][1]) - a[0][1] * (a[1][0] * a[2][2] - a[1][2] * a[2][0]) +
			a[0][2] * (a[1][0] * a[2][1] - a[1][1] * a[2][0]);
	};
	const double d = det(m);
	if (!(std::fabs(d) > 1e-9)) return std::nullopt;
	double x[3];
	for (int i = 0; i < 3; i++) {
		double mi[3][3];
		for (int r = 0; r < 3; r++) {
			for (int c = 0; c < 3; c++) mi[r][c] = c == i ? v[r] : m[r][c];
		}
		x[i] = det(mi) / d;
	}
	PlaneFit f;
	f.a = x[0];
	f.c = x[1];
	f.b = x[2];
	for (int k = 0; k < n; k++) {
		if (std::fabs(f.value(W[k], H[k]) - Y[k]) > 1. + 1e-9) return std::nullopt;
	}
	return f;
}

// the values of sequenceData with its first nofImages inputs scaled by (sx, sy), for a probe
static SequenceData scaledProbe(const SequenceData& sequenceData, unsigned int nofImages, double sx, double sy)
{
	SequenceData probe = sequenceData;
	for (unsigned int i = 0; i < nofImages; i++) {
		World& in = probe.inWorld[i];
		in.origin_x = (int)std::lround(in.origin_x * sx);
		in.origin_y = (int)std::lround(in.origin_y * sy);
		in.width = std::max(1, (int)std::lround(in.width * sx));
		in.height = std::max(1, (int)std::lround(in.height * sy));
	}
	return probe;
}

// A Source no larger than the probes would be (the small ones, about 15k pixels, the thin ones and
// the check probe): resultGeometry makes one probe at its own size, exact. (Over a small Source,
// the thin probes span too little to keep the joint fit within a pixel: e.g. rotations of 160x120
// by 12.5 degrees, 2 off.)
static bool probesAtOwnSize(const World& source)
{
	const int longSide = std::max(source.width, source.height);
	const double checkPixels = (double)kCheckSize * std::max(1., std::round((double)kCheckSize * std::min(source.width, source.height) / longSide));
	return longSide <= kCheckSize ||
		(double)source.width * source.height <= (double)kThinSize * (source.width + source.height) + kSmallProbesPixels + checkPixels;
}

// one probe of the inputs scaled by (sx, sy) (Source's size at the probe: W, H), its result's
// geometry in g; false if it failed
static bool probeScaled(const SequenceData& sequenceData, const GlobalData* globalDataP, unsigned int nofImages, double sx, double sy,
	int& W, int& H, ResultGeometry& g, unsigned int& count, PredictionRun& run)
{
	SequenceData probe = scaledProbe(sequenceData, nofImages, sx, sy);
	W = probe.inWorld[0].width;
	H = probe.inWorld[0].height;
	const std::optional<ResultGeometry> r = probeGeometry(probe, globalDataP, nofImages, count, run);
	if (!r) return false;
	g = *r;
	return true;
}

// The number of inputs that the plug-in's measuring runs get (the size prediction, the result's
// alpha, the sequence's length): Source and the layer inputs after it, up to the first one that is
// not connected or is empty
static unsigned int probedInputs(const SequenceData& sequenceData, const GlobalData* globalDataP)
{
	unsigned int n = 0;
	for (int i = 0; i < globalDataP->nofInputs && i < kMaxLayers; i++) {
		const World& in = sequenceData.inWorld[i];
		if (!sequenceData.inputConnected[i] || in.width <= 0 || in.height <= 0) break;
		n++;
	}
	return n;
}

// The geometry at the real size (maintainer's decisions on #175):
// 1. three small probes keeping Source's proportions (kProbeSizes), and two thin probes that span
//    the real size, Source's real width x kThinSize and kThinSize x its real height (about 160k
//    pixels in all for 1920x1080), always;
// 2. for each of the result's width, height and pos() offsets: a fit against Source's width or
//    height over the small probes (fitAxis). An exact fraction that also gives both thin probes'
//    values exactly is exact (sizes in percent such as 2x, 50%, 150%, fixed borders): no margin.
//    (Over sizes 32 pixels apart, a slope that is no such fraction may pass for one: 10% for
//    1/8, a rotation's for 19/16; the thin probes, at the real size, catch it.) Otherwise a joint
//    fit against (W, H) over the five probes (fitPlane), within a pixel at the real size, with a
//    1-pixel transparent margin (ResultGeometry), so that a result 1 pixel off still fits
//    the output, without a warning (e.g. rotations, 10%);
// 3. any failure (a probe that fails, a fit that isn't affine, as a size in rounded percent of
//    max(w,h) over the thin probes or one that depends on W*H, a different number of results in
//    Output Layer "Frame", a Source so thin that its small probes are 1 pixel wide, or a filter
//    whose two first small probes are both slow, see kSlowProbeTime): one probe at the real size,
//    exact (the cost of a render on a gradient).
// Everything within run's limit (see predictionTimeLimit); past it, empty (Source's region of
// definition).
static std::optional<ResultGeometry> resultGeometry(const SequenceData& sequenceData, const GlobalData& globalData, PredictionRun& run)
{
	const GlobalData* const globalDataP = &globalData;
	const EffectData& effectData = effectDataOf(globalDataP);
	if (effectData.command.empty()) return std::nullopt; // passes Source through
	const unsigned int nofImages = probedInputs(sequenceData, globalDataP);
	if (nofImages == 0) return std::nullopt;
	const World& source = sequenceData.inWorld[0];
	const int longSide = std::max(source.width, source.height);
	// the fallback: one probe at the real size
	const auto fullSize = [&](const char* why) -> std::optional<ResultGeometry> {
		int fw = 0, fh = 0;
		unsigned int n = 0;
		ResultGeometry full;
		if (!probeScaled(sequenceData, globalDataP, nofImages, 1., 1., fw, fh, full, n, run)) {
			gmicLog("G'MIC: %s: the result's size could not be measured: the output keeps Source's size\n", effectData.name.c_str());
			return std::nullopt;
		}
		if (why) {
			gmicLog("openfx-gmic: %s: the result's size, %dx%d, confirmed at full size (%s)\n", effectData.name.c_str(),
			        full.width, full.height, why);
		}
		return full;
	};
	if (probesAtOwnSize(source)) return fullSize(nullptr);
	// [0..2]: the small probes, [3..4]: the thin ones, [5]: the check probe
	const int kN = 6;
	int W[kN], H[kN], w[kN], h[kN], x[kN], y[kN];
	bool atSourceBottom[kN];
	unsigned int counts[kN];
	std::chrono::duration<double> probeTime[2] = {}; // the two first small probes'
	for (int k = 0; k < kN; k++) {
		const auto start = std::chrono::steady_clock::now();
		// (not "small": a macro of the Windows headers, rpcndr.h)
		const double scale = (double)(k == 5 ? kCheckSize : kProbeSizes[std::min(k, 2)]) / longSide;
		const bool thin = k == 3 || k == 4;
		const double sx = !thin ? scale : (k == 3 ? 1. : (double)kThinSize / source.width);
		const double sy = !thin ? scale : (k == 3 ? (double)kThinSize / source.height : 1.);
		ResultGeometry g;
		if (!probeScaled(sequenceData, globalDataP, nofImages, sx, sy, W[k], H[k], g, counts[k], run)) {
			return fullSize("a probe failed");
		}
		w[k] = g.width;
		h[k] = g.height;
		x[k] = g.x;
		y[k] = g.y;
		atSourceBottom[k] = g.atSourceBottom;
		// a slow filter whose time hardly depends on the image's size (a generator): its six probes
		// would cost about six renders, one more at the real size costs about one
		if (k < 2) probeTime[k] = std::chrono::steady_clock::now() - start;
		if (k == 1 && probeTime[0].count() > kSlowProbeTime) {
			const double p0 = (double)W[0] * H[0], p1 = (double)W[1] * H[1];
			const double perPixel = p1 > p0 ? std::max(0., probeTime[1].count() - kTimingNoise * probeTime[0].count()) / (p1 - p0) : 0.;
			const double full = probeTime[0].count() + perPixel * ((double)source.width * source.height - p0);
			if (full < kRemainingProbes * probeTime[1].count()) {
				return fullSize("slow probes, cheaper at full size than the other probes");
			}
		}
	}
	if (!std::all_of(atSourceBottom, atSourceBottom + kN, [&](bool b) { return b == atSourceBottom[0]; })) {
		return fullSize("a position of its own at some sizes only");
	}
	// Output Layer "Frame": the same number of results, so that the frame picks the same one
	if (outputIsFrame(&sequenceData, globalDataP)) {
		for (int k = 1; k < kN; k++) {
			if (counts[k] != counts[0]) return fullSize("another number of results");
		}
	}
	// one value: exact if an exact fraction gives the thin and check probes too, else the joint fit
	// over the small and thin probes, if it gives the check probe within a pixel
	ResultGeometry g;
	g.atSourceBottom = atSourceBottom[0];
	bool refined = false;
	const auto predict = [&](const int* X, const int* Y, int real, int& value, bool& margin) {
		const std::optional<AxisFit> f = fitAxis(X, Y);
		if (f && f->snapped && f->at(X[3]) == Y[3] && f->at(X[4]) == Y[4] && f->at(X[5]) == Y[5]) {
			value = f->at(real);
			margin = false;
			return true;
		}
		const std::optional<PlaneFit> p = fitPlane(W, H, Y, 5);
		if (!p || std::fabs(p->value(W[5], H[5]) - Y[5]) > 1. + 1e-9) return false;
		value = p->at(source.width, source.height);
		margin = true;
		refined = true;
		return true;
	};
	bool mw = false, mh = false, mx = false, my = false;
	if (!predict(W, w, source.width, g.width, mw) || !predict(H, h, source.height, g.height, mh) ||
		!predict(W, x, source.width, g.x, mx) || !predict(H, y, source.height, g.y, my)) {
		return fullSize("not an affine function of the input's size");
	}
	// a margin on each side that a value 1 pixel off could leave short: a size, the side away from
	// the result's corner (the bottom, or the top if atSourceBottom); an offset, both sides
	g.marginRight = (mw ? 1 : 0) + (mx ? 1 : 0);
	g.marginLeft = mx ? 1 : 0;
	g.marginBottom = (mh && !g.atSourceBottom ? 1 : 0) + (my ? 1 : 0);
	g.marginTop = (mh && g.atSourceBottom ? 1 : 0) + (my ? 1 : 0);
	if (g.width <= 0 || g.height <= 0 || g.width > kMaxPos || g.height > kMaxPos) return fullSize("an implausible size");
	if (refined) {
		gmicLog("openfx-gmic: %s: the result's size, %dx%d, refined with thin probes (a 1-pixel margin)\n", effectData.name.c_str(),
		        g.width, g.height);
	}
	g.x = std::max(-(int)kMaxPos, std::min((int)kMaxPos, g.x));
	g.y = std::max(-(int)kMaxPos, std::min((int)kMaxPos, g.y));
	return g;
}

// the key of the prediction for these inputs, in the same cache as the probes
static string predictionKey(const SequenceData& sequenceData, const GlobalData* globalDataP, unsigned int& nofImages)
{
	nofImages = probedInputs(sequenceData, globalDataP);
	if (nofImages == 0 || effectDataOf(globalDataP).command.empty()) return string();
	SequenceData probe = sequenceData;
	// (the frame only for Output Layer "Frame", which picks a result by frame: elsewhere, a playback
	// would add an entry per frame)
	const string frame = outputIsFrame(&probe, globalDataP) ? std::to_string(frameNumberOf(&probe)) : string();
	return "prediction\n" + frame + '\n' + probeKey(probe, globalDataP, nofImages);
}

// The predictions that ran out of time, by key and time limit, for kTimeoutMemory seconds: their
// region of definition is Source's without trying again, so that a slow filter doesn't block the
// host for its limit on every query (in Natron, its main thread). Another key (an edit) or another
// limit tries.
// Also, without expiry, the keys of the timeouts that no render has measured yet (unmeasured: a
// slow filter's render may end long after kTimeoutMemory; see RenderPrediction). Each holds at
// most kMaxTimeouts keys, the oldest dropped first; capped: those of unmeasured whose prediction
// didn't run because an earlier run of the plug-in was still going (PredictionRun::capped).
static const double kTimeoutMemory = 30.;
static const size_t kMaxTimeouts = 64;
struct TimeoutMemory
{
	std::mutex mutex;
	std::map<string, Deadline> until; // retryKey -> when it may be tried again
	std::list<string> unmeasured; // oldest first
	std::set<string> capped;
};

static TimeoutMemory& timeoutMemory()
{
	static TimeoutMemory memory;
	return memory;
}

// the key of a prediction with this time limit in TimeoutMemory::until
static string retryKey(const string& key, double limit)
{
	return key + "\nlimit " + std::to_string(limit);
}

// is key's prediction with this time limit still to be skipped (it ran out of time less than
// kTimeoutMemory ago)?
static bool timedOutRecently(const string& key, double limit)
{
	TimeoutMemory& m = timeoutMemory();
	std::lock_guard<std::mutex> lock(m.mutex);
	const auto it = m.until.find(retryKey(key, limit));
	if (it == m.until.end()) return false;
	if (std::chrono::steady_clock::now() < it->second) return true;
	m.until.erase(it);
	return false;
}

static void rememberTimeout(const string& key, double limit, bool capped) noexcept
{
	try {
		const string retry = retryKey(key, limit);
		TimeoutMemory& m = timeoutMemory();
		std::lock_guard<std::mutex> lock(m.mutex);
		const Deadline now = std::chrono::steady_clock::now();
		for (auto it = m.until.begin(); it != m.until.end();) it = it->second <= now ? m.until.erase(it) : std::next(it);
		if (m.until.size() >= kMaxTimeouts) m.until.erase(m.until.begin());
		m.until[retry] = now + std::chrono::duration_cast<std::chrono::steady_clock::duration>(std::chrono::duration<double>(kTimeoutMemory));
		m.unmeasured.remove(key);
		m.capped.erase(key);
		if (m.unmeasured.size() >= kMaxTimeouts) {
			m.capped.erase(m.unmeasured.front());
			m.unmeasured.pop_front();
		}
		m.unmeasured.push_back(key);
		if (capped) m.capped.insert(key);
	} catch (...) {
	}
}

// has key's prediction run out of time, with no render that measured its result since?
static bool timedOutUnmeasured(const string& key)
{
	TimeoutMemory& m = timeoutMemory();
	std::lock_guard<std::mutex> lock(m.mutex);
	return std::find(m.unmeasured.begin(), m.unmeasured.end(), key) != m.unmeasured.end();
}

// did key's unmeasured timeout come from PredictionRun::capped?
static bool timedOutCapped(const string& key)
{
	TimeoutMemory& m = timeoutMemory();
	std::lock_guard<std::mutex> lock(m.mutex);
	return m.capped.count(key) != 0;
}

// key's prediction has a result now (predicted, or measured by a render)
static void forgetUnmeasured(const string& key) noexcept
{
	try {
		TimeoutMemory& m = timeoutMemory();
		std::lock_guard<std::mutex> lock(m.mutex);
		m.unmeasured.remove(key);
		m.capped.erase(key);
	} catch (...) {
	}
}

std::optional<ResultGeometry> pluginResultGeometry(const SequenceData& sequenceData, const GlobalData& globalData)
{
	if (!hostSupportsMultiResolution()) return std::nullopt;
	try {
		unsigned int nofImages = 0;
		const string key = predictionKey(sequenceData, &globalData, nofImages);
		if (key.empty()) return std::nullopt;
		ProbeResult cached;
		if (geometryCacheLookup(key, cached)) {
			if (cached.results.empty()) return std::nullopt;
			return cached.results[0];
		}
		const double limit = predictionTimeLimit(sequenceData, globalData);
		if (timedOutRecently(key, limit)) {
			gmicLog("openfx-gmic: %s: the result's size timed out less than %g s ago: the output keeps Source's size\n",
			        effectDataOf(&globalData).name.c_str(), kTimeoutMemory);
			return std::nullopt;
		}
		PredictionRun run;
		run.limit = limit;
		run.deadline = std::chrono::steady_clock::now() + std::chrono::duration_cast<std::chrono::steady_clock::duration>(
			std::chrono::duration<double>(limit));
		const std::optional<ResultGeometry> g = resultGeometry(sequenceData, globalData, run);
		// kept, unless a run failed for a reason that may not happen again (a timeout, out of
		// memory, an exception: Source's size, tried again later; a timeout after kTimeoutMemory)
		if (run.timedOut) rememberTimeout(key, limit, run.capped);
		if (!run.transient) {
			ProbeResult r;
			if (g) r.results.push_back(*g);
			geometryCachePut(key, r);
			if (g) forgetUnmeasured(key);
		}
		return g;
	} catch (const std::bad_alloc&) {
		gmicLog("G'MIC: %s: not enough memory to measure the result's size: the output keeps Source's size\n",
		        effectDataOf(&globalData).name.c_str());
	} catch (...) {
		gmicLog("G'MIC: %s: the result's size could not be measured: the output keeps Source's size\n",
		        effectDataOf(&globalData).name.c_str());
	}
	return std::nullopt;
}

// (see gmic_plugin.h) One run of the filter, as the render runs it (with Ignore Alpha, Output
// Layer...), on opaque gradient probes of the inputs, with each input's channels (World::opaque),
// kept for its key (with the probes' cache) and within the Size Prediction Limit. A result with 2
// or 4 channels, among all those of the run, has an alpha; a result of another size or place than
// Source leaves the output's other pixels transparent.
std::optional<bool> pluginResultIsOpaque(const SequenceData& sequenceData, const GlobalData& globalData)
{
	const GlobalData* const globalDataP = &globalData;
	const EffectData& effectData = effectDataOf(globalDataP);
	if (effectData.command.empty() || effectData.sequence) return std::nullopt;
	try {
		const unsigned int nofImages = probedInputs(sequenceData, globalDataP);
		if (nofImages == 0) return std::nullopt;
		// the images of the size prediction's first probe (resultGeometry), and outside Output Layer
		// "Frame" its key and command line too, so that one run serves both
		const World& source = sequenceData.inWorld[0];
		const double scale = probesAtOwnSize(source) ? 1. : (double)kProbeSizes[0] / std::max(source.width, source.height);
		SequenceData probe = scaledProbe(sequenceData, nofImages, scale, scale);
		const string key = (outputIsFrame(&probe, globalDataP) ? "channels\n" : "") + probeKey(probe, globalDataP, nofImages);
		const double limit = predictionTimeLimit(sequenceData, globalData);
		// a timeout is remembered as the size prediction's (its first probe is this run, or with
		// Output Layer "Frame" the same with a selection after it): neither runs again until
		// kTimeoutMemory has passed, and the render measures the result's size (issue #228)
		unsigned int predicted = 0;
		const string timeoutKey = predictionKey(sequenceData, globalDataP, predicted);
		if (timedOutRecently(timeoutKey, limit)) return std::nullopt;
		PredictionRun run;
		run.limit = limit;
		run.deadline = std::chrono::steady_clock::now() + std::chrono::duration_cast<std::chrono::steady_clock::duration>(
			std::chrono::duration<double>(limit));
		const ProbeResult r = probeRun(probe, globalDataP, nofImages, key, string(), run);
		if (run.timedOut) rememberTimeout(timeoutKey, limit, run.capped);
		if (r.results.empty()) return std::nullopt;
		// (and every result at Source's place and size: a smaller or moved one, or a margin, leaves
		// parts of the output transparent, as on a host's layer around a smaller result)
		const World& probed = probe.inWorld[0];
		for (const ResultGeometry& g : r.results) {
			if (g.x != 0 || g.y != 0 || g.width != probed.width || g.height != probed.height) return false;
		}
		return !r.anyAlpha;
	} catch (const std::bad_alloc&) {
		gmicLog("G'MIC: %s: not enough memory to find whether the result has an alpha channel\n", effectData.name.c_str());
	} catch (...) {
		gmicLog("G'MIC: %s: could not find whether the result has an alpha channel\n", effectData.name.c_str());
	}
	return std::nullopt;
}

bool pluginIsSequence(const GlobalData& globalData)
{
	return effectDataOf(&globalData).sequence;
}

// The length of a sequence (issue #255): one run of the filter on probes of the inputs at the
// first small probe's size (kProbeSizes; the inputs' own if smaller), then _openfx_gmic_frame_count,
// which replaces its N results by one image N + 1 pixels wide (no result: 1). Its key is the
// probe's with "length", in the probes' cache.
std::optional<unsigned int> pluginSequenceLength(const SequenceData& sequenceData, const GlobalData& globalData, LengthRun lengthRun)
{
	const GlobalData* const globalDataP = &globalData;
	const EffectData& effectData = effectDataOf(globalDataP);
	if (!outputIsSequence(&sequenceData, globalDataP) || effectData.command.empty()) return std::nullopt;
	try {
		const unsigned int nofImages = probedInputs(sequenceData, globalDataP);
		if (nofImages == 0) return std::nullopt;
		const World& source = sequenceData.inWorld[0];
		const double scale = std::min(1., (double)kProbeSizes[0] / std::max(source.width, source.height));
		SequenceData probe = scaledProbe(sequenceData, nofImages, scale, scale);
		const string key = "length\n" + probeKey(probe, globalDataP, nofImages);
		// (the image of _openfx_gmic_frame_count)
		const auto lengthOf = [](const ProbeResult& r) -> std::optional<unsigned int> {
			if (r.results.size() != 1 || r.results[0].width <= 1) return std::nullopt;
			return (unsigned int)(r.results[0].width - 1);
		};
		if (lengthRun == LengthRun::LookUp) {
			ProbeResult r;
			return geometryCachePeek(key, r) ? lengthOf(r) : std::nullopt;
		}
		const double limit = predictionTimeLimit(sequenceData, globalData);
		if (timedOutRecently(key, limit)) {
			gmicLog("openfx-gmic: %s: the sequence's length timed out less than %g s ago: the frame range is Source's\n",
			        effectData.name.c_str(), kTimeoutMemory);
			return std::nullopt;
		}
		PredictionRun run;
		run.limit = limit;
		run.deadline = std::chrono::steady_clock::now() + std::chrono::duration_cast<std::chrono::steady_clock::duration>(
			std::chrono::duration<double>(limit));
		const ProbeResult r = probeRun(probe, globalDataP, nofImages, key, " -_openfx_gmic_frame_count", run);
		if (run.timedOut) rememberTimeout(key, limit, run.capped);
		return lengthOf(r);
	} catch (const std::bad_alloc&) {
		gmicLog("G'MIC: %s: not enough memory to measure the sequence's length: the frame range is Source's\n", effectData.name.c_str());
	} catch (...) {
		gmicLog("G'MIC: %s: the sequence's length could not be measured: the frame range is Source's\n", effectData.name.c_str());
	}
	return std::nullopt;
}

// What a render knows of the prediction of its values and input sizes (pluginResultGeometry)
struct RenderPrediction
{
	string key; // the prediction's key (empty: none, e.g. a filter that passes Source through)
	std::optional<ResultGeometry> geometry; // the prediction, if it is in the cache
	// no geometry because the prediction failed in G'MIC (its entry has no result) or ran out of
	// time (timedOutUnmeasured), not because it left the cache (a purge, the LRU): the region of
	// definition was then Source's (issue #228)
	bool failed = false;
	bool timedOut = false; // failed, because the prediction ran out of time
	bool capped = false; // timedOut, because an earlier run of the plug-in was still going
};

// the render's RenderPrediction (never a new prediction)
static RenderPrediction renderPrediction(const SequenceData& sequenceData, const GlobalData& globalData) noexcept
{
	RenderPrediction p;
	try {
		unsigned int nofImages = 0;
		p.key = predictionKey(sequenceData, &globalData, nofImages);
		if (p.key.empty()) return p;
		ProbeResult cached;
		if (geometryCacheLookup(p.key, cached)) {
			if (!cached.results.empty()) p.geometry = cached.results[0];
			else p.failed = true;
		} else {
			p.timedOut = timedOutUnmeasured(p.key);
			p.capped = p.timedOut && timedOutCapped(p.key);
			p.failed = p.timedOut;
		}
	} catch (...) {
		p = RenderPrediction();
	}
	return p;
}

// Issue #228: a render's result geometry g, kept as the prediction of p's values and input sizes if
// that prediction failed or ran out of time (a filter that fails on the probe's gradient, or a
// slow generator such as Nonscape - Woods): the next queries of the region of definition with
// them get it (the other frames, unless the values change with the frame)
static void rememberRenderedGeometry(const RenderPrediction& p, const ResultGeometry& g) noexcept
{
	if (!p.failed) return;
	try {
		ProbeResult r;
		r.results.push_back(g);
		geometryCachePut(p.key, r);
		forgetUnmeasured(p.key);
	} catch (...) {
	}
}

bool pluginPassesSourceThrough(const GlobalData& globalData)
{
	return effectDataOf(&globalData).command.empty();
}

// G'MIC-Qt lets the user zoom the preview of a filter whose preview factor ends with "+", and gives
// it the image downscaled to the zoom (GmicProcessor.cpp: CroppedImageListProxy::get with the zoom
// factor, and _preview_x1/y1, _preview_width/height from the zoomed extent). A render at a render
// scale is that: the host gives the inputs at that scale, and fullCommand() makes the preview area
// (_preview_x0/y0/x1/y1, and _preview_width/height for a preview) the size of these inputs. The
// other factors tell that the preview is only right at its own zoom ("(N)"; G'MIC-Qt shows a
// warning at another zoom), or that it needs the whole full-size image, which it zooms itself
// ("(N)*", e.g. Difference of Gaussians or Halftone [Generic], whose sizes are in pixels); without
// a factor, nothing is known of the filter at another scale. "+" is the author's claim: a "+"
// filter with sizes in pixels (Ascii Art, Painting, Local Contrast...) looks different at a
// render scale, as in G'MIC-Qt's zoomed preview.
bool pluginSupportsRenderScale(const GlobalData& globalData)
{
	return effectDataOf(&globalData).previewFactor == EffectData::PreviewFactor::Accurate;
}

// The G'MIC name of an input image, as G'MIC-Qt names its layers (host_none.cpp, and the GIMP
// host): "pos(0,0),name(<clip name>)", with the parentheses of the name replaced by the control
// characters 21 and 22, as G'MIC-Qt's hosts do. The filters read it with gui_layer_name and
// gui_layer_pos.
static string gmicImageName(const string& clipName)
{
	string name = clipName;
	std::replace(name.begin(), name.end(), '(', '\x15');
	std::replace(name.begin(), name.end(), ')', '\x16');
	return "pos(0,0),name(" + name + ")";
}

// The call of a run of the preview command for the state that it leaves (GmicRun::kPreviewState,
// kPress): its results are discarded (the inputs, images[] too, stay unchanged), its state goes
// to *state, and _persistent starts as persistentIn (null: empty)
static GmicCall previewStateCall(const string& cmd, unsigned int* nofImages, gmic_interface_image* images, unsigned int maxImages,
	gmic_interface_options* options, GmicRunState* state, std::shared_ptr<const string> persistentIn);
// (the call keeps a pointer into cmd: not from a temporary, C++ Core Guidelines ES.65)
static GmicCall previewStateCall(string&& cmd, unsigned int* nofImages, gmic_interface_image* images, unsigned int maxImages,
	gmic_interface_options* options, GmicRunState* state, std::shared_ptr<const string> persistentIn) = delete;
static GmicCall previewStateCall(const string& cmd, unsigned int* nofImages, gmic_interface_image* images, unsigned int maxImages,
	gmic_interface_options* options, GmicRunState* state, std::shared_ptr<const string> persistentIn)
{
	GmicCall call;
	call.persistentIn = std::move(persistentIn);
	call.cmd = cmd.c_str();
	call.nofImages = nofImages;
	call.images = images;
	call.maxImages = maxImages;
	call.options = options;
	call.stateOut = state;
	call.results = GmicResults::kDiscard;
	return call;
}

// The input images of a G'MIC run: those of sequenceData, up to the first one that is missing,
// into images[] (at least globalData's nofInputs entries), each with its RGB and alpha planes, or
// its RGB planes only if the host says that it is opaque (World::opaque), as G'MIC-Qt gives a
// layer without alpha. Returns their number.
static unsigned int gmicInputImages(const SequenceData* sequenceDataP, const GlobalData* globalDataP, gmic_interface_image* images)
{
	unsigned int nofImages = 0;
	for (int i = 0; i < globalDataP->nofInputs; i++) {
		if (!sequenceDataP->inWorld[i].data || !sequenceDataP->inputConnected[i]) break;
		nofImages++;
	}
	for (unsigned int i = 0; i < nofImages; i++) {
		images[i].width = sequenceDataP->inWorld[i].width;
		images[i].height = sequenceDataP->inWorld[i].height;
		images[i].data = sequenceDataP->inWorld[i].data;
		images[i].spectrum = inputSpectrum(sequenceDataP->inWorld[i]);
		images[i].depth = 1;
		images[i].format = E_FORMAT_FLOAT;
		images[i].is_interleaved = false;
		const string name = gmicImageName(sequenceDataP->inWorld[i].name);
		strncpy(images[i].name, name.c_str(), sizeof(images[i].name) - 1);
		images[i].name[sizeof(images[i].name) - 1] = '\0';
	}
	return nofImages;
}

// the output of a render, transparent black (a sequence generator's frame outside its results)
static void clearOutput(SequenceData& sequenceData)
{
	World& out = sequenceData.outWorld;
	if (out.data) memset(out.data, 0, (size_t)out.width * (size_t)out.height * 4 * sizeof(float));
	sequenceData.resultHasAlpha = true;
}

// first and second on two lines, first on top; just the other one if either is empty
static string joinedLines(const string& first, const string& second)
{
	if (first.empty()) return second;
	return second.empty() ? first : first + "\n" + second;
}

// After a render that succeeded: its warning, after the host's (SequenceData::hostWarning), on the
// node (showRenderWarning), or no message
static void showWarnings(OFX::ImageEffect& effect, const SequenceData& sequenceData, const string& filterName, const string& warning)
{
	const string& host = sequenceData.hostWarning;
	const string all = joinedLines(host, warning);
	if (all.empty()) {
		effect.clearPersistentMessage();
	} else {
		showRenderWarning(effect, filterName, sequenceData.frameTime, all);
	}
}

bool pluginProcess(SequenceData& sequenceData, const GlobalData& globalData, GmicInstanceData& instanceData, OFX::ImageEffect& effect)
{
	// (the names used by the PARAM_* macros)
	SequenceData* const sequenceDataP = &sequenceData;
	const GlobalData* const globalDataP = &globalData;
	GmicInstanceData* const instanceDataP = &instanceData;
	bool ok = true;
	sequenceDataP->resultHasAlpha = true;

	instanceDataP->options().no_inplace_processing = true; // the input buffers are not overwritten

	const EffectData& effectData = effectDataOf(globalDataP);
	const bool frameMode = outputIsFrame(sequenceDataP, globalDataP);
	// a sequence generator's sequence (issue #255): its frames are its results [frame], from the
	// first frame of the sequence; before it, transparent black without running the filter (after
	// it: once the number of results is known, from the kept results or the run)
	const bool sequence = outputIsSequence(sequenceDataP, globalDataP);
	if (sequence && frameNumberOf(sequenceDataP) < 0) {
		clearOutput(sequenceData);
		effect.clearPersistentMessage();
		return ok;
	}
	// the inputs, then the results (more of them with Output Layer "Frame", see fullCommand)
	std::vector<gmic_interface_image> imageBuffer((size_t)maxResultsOf(sequenceDataP, globalDataP));
	gmic_interface_image* const images = &imageBuffer[0];
	const unsigned int maxImages = (unsigned int)imageBuffer.size();
	unsigned int nofImages = gmicInputImages(sequenceDataP, globalDataP, images);
	if (nofImages == 0) {
		// no input image (main input not connected): output transparent black, not uninitialized memory
		clearOutput(sequenceData);
		showWarnings(effect, sequenceData, effectData.name, string());
		return ok;
	}

	// a filter with no command never gets here: render() copies Source (pluginPassesSourceThrough)
	assert(!effectData.command.empty());
	// the prediction of the region of definition for these values (a lookup), before the run: a
	// filter that writes into its folder() changes the prediction's key (folderFingerprints)
	const bool dynamicRender = resizeModeOf(sequenceDataP, globalDataP) == kResizeModeDynamic && hostSupportsMultiResolution();
	const RenderPrediction prediction = dynamicRender ? renderPrediction(*sequenceDataP, *globalDataP) : RenderPrediction();
	const bool preview = (effectData.previewOnly || sequenceDataP->floatValue[PARAM_PREVIEW][0] > 0);
	// G'MIC-Qt's Apply follows a run of the preview command, whose _persistent and status the main
	// command gets (FilterThread.cpp, MainWindow.cpp in GreycLab/gmic-qt): the filters whose main
	// command may need them (EffectData::previewFirst) run their preview command first, on the
	// same inputs and with the same variables as with Preview/Draft Mode, its results discarded
	// (GmicRun::kPreviewState: nothing runs after it); then the main command, with the
	// _persistent that the preview left, and the arguments that its status gives (fullCommand).
	// If the preview command fails, the main command runs without the status, as G'MIC-Qt's Apply
	// after a failed preview. _persistent is the node's (GmicPersistent), as G'MIC-Qt keeps it
	// between its runs of a filter: the first run starts with the value that the node's last
	// successful run on the same inputs left (PersistentRun), and each successful run, not
	// aborted, replaces it.
	const bool previewFirst = !preview && effectData.previewFirst;
	// the names of the inputs: layer inputs elsewhere than Source (multi-resolution) are at their
	// pos(dx,dy) from it (see gmicInputName)
	nameInputImages(sequenceDataP, globalDataP, nofImages, images);
	// the custom commands, set in the options by fullCommand(): must stay valid until the G'MIC calls return
	string customCommands;
	// customCommands goes out of scope: reset the pointer on return, also when G'MIC throws
	struct ResetCustomCommands {
		gmic_interface_options& options;
		explicit ResetCustomCommands(gmic_interface_options& o) : options(o) {}
		~ResetCustomCommands() { options.custom_commands = NULL; }
	} resetCustomCommands(instanceDataP->options());
	string cmd = fullCommand(sequenceDataP, globalDataP, instanceDataP, nofImages, preview ? GmicRun::kPreview : GmicRun::kMain, customCommands);
	PersistentRun persistent(instanceDataP->persistent(), sequenceDataP, globalDataP, nofImages);
	bool aborted = false;
	int result = 0;
	string errmsg;
	string warning; // shown on the node after a successful render (showRenderWarning)
	// the preview command run first failed, or the runs' _persistent was too large to keep (shown
	// with warning; kept with Output Layer "Frame" results, and shown again for the frames taken
	// from them)
	string previewWarning;
	// the result doesn't fit the output (Resize Mode Dynamic, see the copy below)
	string geometryWarning;
	// Output Layer "Merged": G'MIC couldn't merge the results, Layer 0 is output (see
	// kMergeLayersCommand)
	string mergeWarning;
	// Output Layer "Frame": the results kept from a previous render, if the key is the same
	const long long frame = frameNumberOf(sequenceDataP);
	string cacheKey;
	std::shared_ptr<const CachedFrame> cachedFrame;
	// this render runs G'MIC for cacheKey while other renders wait: release the key on any return
	struct RunClaim {
		const string& key;
		bool claimed;
		explicit RunClaim(const string& k) : key(k), claimed(false) {}
		~RunClaim() { if (claimed) frameCacheRunDone(key); }
	} claim(cacheKey);
	const bool useCache = frameMode && frameCacheBudget() > 0; // OFX_GMIC_FRAME_CACHE_MB=0: no cache
	if (useCache) {
		cacheKey = frameCacheKey(globalDataP, cmd, sequenceDataP, nofImages);
		// the results of a node's runs may depend on its _persistent: they are that node's (and its
		// render clones'), whatever _persistent it starts with
		if (instanceDataP->node()) {
			char node[32];
			std::snprintf(node, sizeof(node), "\n%p", instanceDataP->node());
			cacheKey += node;
		}
		bool outside = false;
		cachedFrame = frameCacheFind(instanceDataP, cacheKey, frame, sequence, effect, &claim.claimed, &aborted, &outside, &previewWarning);
		if (outside) {
			// past the end of the kept sequence
			clearOutput(sequenceData);
			effect.clearPersistentMessage();
			return ok;
		}
	} else {
		frameCacheRelease(instanceDataP);
	}
	const bool runGmic = !cachedFrame && !aborted;
	// Frame: at most the results that can be kept (see kFrameSelectCommand), after the key
	const string frameSelect = frameMode ? " -_openfx_gmic_frame_select " + std::to_string(frame) + "," +
		std::to_string(kMaxFrameResults) + "," + std::to_string((unsigned long long)frameCacheBudget()) + (sequence ? ",1" : ",0") : string();
	if (runGmic) {
		// counted until the G'MIC runs (the preview command first, if any, and the main command)
		// are done, on every path; the thread count is added after the cache key was made (see
		// gmicThreadsPrefix), and is the same for both runs. The runs left in the background that
		// have ended are joined first (which doesn't wait for the others), so that their count
		// (StatusRunData) no longer lowers this render's share.
		joinAbandonedRuns(false);
		const RunningRender running;
		const string threads = gmicThreadsPrefix();
		// one progress for the render: the preview run takes the first half of it
		HostProgress hostProgress(effect, effectData.name);
		GmicRunState state; // what the preview run left (nothing if it failed)
		string previewError; // the preview run's error, if it failed
		bool previewDone = false;
		if (previewFirst) {
			// (its results are discarded; the user's folders, as in G'MIC-Qt, see ScratchFolders)
			{
				const string previewCmd = threads + fullCommand(sequenceDataP, globalDataP, instanceDataP, nofImages, GmicRun::kPreviewState, customCommands);
				hostProgress.setRange(0., 0.5);
				const GmicCall call = previewStateCall(previewCmd, &nofImages, images, maxImages, &instanceDataP->options(), &state, persistent.value());
				result = gmicCallAbortable(effect, hostProgress, call, &aborted);
			}
			previewDone = result == 0;
			if (previewDone && !aborted) persistent.done(std::move(state.persistent), state.status);
			if (!previewDone && !aborted) {
				previewError = instanceDataP->options().error_message_buffer;
				// (render_plugins.py fails a render whose log has kPreviewFirstFailed)
				gmicLog("G'MIC: %s: the preview command, %s (%s): the main command runs without its state\n",
						effectData.name.c_str(), kPreviewFirstFailed, previewError.c_str());
			}
			hostProgress.setRange(0.5, 0.5);
		}
		if (!aborted) {
			// the main command, with the preview's status (the cache key is made without it: the
			// status only depends on what the key holds)
			if (previewFirst) {
				cmd = fullCommand(sequenceDataP, globalDataP, instanceDataP, nofImages, GmicRun::kMain, customCommands,
				                  previewDone ? &state.status : nullptr);
			}
			cmd = threads + cmd + frameSelect;
			GmicCall call;
			call.cmd = cmd.c_str();
			call.nofImages = &nofImages;
			call.images = images;
			call.maxImages = maxImages;
			call.options = &instanceDataP->options();
			call.persistentIn = persistent.value();
			GmicRunState mainState;
			call.stateOut = &mainState;
			string status;
			call.statusOut = &status;
			result = gmicCallAbortable(effect, hostProgress, call, &aborted);
			errmsg = string(instanceDataP->options().error_message_buffer);
			if (result == 0 && !aborted) persistent.done(std::move(mainState.persistent), mainState.status);
			if (result == 0 && status.compare(0, strlen(kMergeFailedStatus), kMergeFailedStatus) == 0) {
				// G'MIC's message without its "*** Error in <commands> *** " prefix
				string reason = status.substr(strlen(kMergeFailedStatus));
				const size_t stars = reason.rfind("*** ");
				if (stars != string::npos) reason.erase(0, stars + 4);
				if (!reason.empty() && reason.back() == '.') reason.pop_back();
				mergeWarning = "Output Layer Merged: G'MIC couldn't merge the results (gui_merge_layers: " + reason +
					"), so Layer 0 is shown instead.";
			}
			if (previewFirst && !previewDone && !aborted) {
				if (result != 0) {
					errmsg += " (the preview command, run first, failed too: " + previewError + ")";
				} else {
					previewWarning = "The preview command, which G'MIC-Qt runs before the main command, failed (" +
						previewError + "): the main command ran without the state it may need from it.";
				}
			}
		}
	}

	// the runs are over: their _persistent was too large to keep (shown as previewWarning, which the
	// results kept for Output Layer "Frame" keep too). (The value stays in use until the end, after
	// the results are kept: storing them never empties it.)
	if (persistent.tooLarge()) {
		const string tooLarge = "The filter's _persistent variable is larger than the memory budget (OFX_GMIC_FRAME_CACHE_MB): "
			"it is not kept, and the next render starts without it.";
		previewWarning = joinedLines(previewWarning, tooLarge);
	}

	// Only the host tells whether the render was aborted: G'MIC's 'quit' command also sets its
	// abort flag, and then G'MIC's result (the images at that point) is used as usual.
	if (aborted) {
		// The host aborted the render: the result is incomplete, and there is no error to report.
		// Fail the render (kOfxStatFailed), so that no host uses or caches the output buffer.
		// Natron checks whether the render was aborted before looking at the status, so this is
		// not reported as a failure there.
		ok = false;
	} else if (result == 0) {
		// Output Layer: 0 is Merged (a single image), k > 0 is "Layer -(k-1)", i.e. image [k-1],
		// counted from the top of the stack like the inputs (Source = [0] = "Layer 0", the active
		// layer in G'MIC-Qt, then the "Layer -1" input = [1]...). Past the last result: the last one.
		// Frame: image [frame mod N] (see frameNumberOf), maybe from the kept results.
		const gmic_interface_image* res = NULL;
		if (cachedFrame) res = &cachedFrame->image;
		// the result selected by G'MIC: too many or too large to keep
		const bool selected = frameMode && isFrameSelected(images, nofImages);
		if (selected && !isFrameOutside(images, nofImages) && verbosityLevel(sequenceDataP->floatValue[PARAM_VERBOSITY][0]) > 0) {
			// (tests/user_filters/harness.py's FRAME_SELECTED_NOTE: keep them the same)
			gmicLog("G'MIC: %s: frame %lld: too many or too large results, G'MIC kept only this frame's result\n",
			        effectData.name.c_str(), frame);
		}
		// a sequence generator's frame past the end of its results: transparent black
		const bool outside = !res && sequence && nofImages > 0 &&
			(selected ? isFrameOutside(images, nofImages) : !frameResult(frame, nofImages, true));
		if (!res && nofImages > 0 && !outside) {
			res = &images[resultIndexOf(sequenceDataP, globalDataP, nofImages, frame, selected)];
		}

		if (outside) {
			clearOutput(sequenceData);
		} else if (!res || res->spectrum == 0 || !res->data) {
			result = -1;
			errmsg = "The image produced by G'MIC is empty.";
		} else if (res->spectrum > 4) {
			// fail rather than drop the extra channels, as G'MIC-Qt (GmicProcessor.cpp,
			// checkImageSpectrumAtMost4). Only the result that is output is checked (G'MIC-Qt
			// outputs them all), never the discarded results of the preview command run first.
			// Frame: each frame checks its own result, also one taken from the kept results.
			result = -1;
			errmsg = "The image produced by G'MIC has " + std::to_string(res->spectrum) + " channels (should be at most 4).";
		} else {
			// Planar output R,G,B,A from 1 (G), 2 (GA), 3 (RGB) or 4 (RGBA) channels. The G'MIC
			// result is anchored at the first input's rectangle, the output has its own rectangle
			// (both in pixels, rows top-down in the planar buffers): copy the overlap, clear the rest.
			const World& out = sequenceDataP->outWorld;
			const int dw = out.width, dh = out.height;
			const int sw = (int)res->width, sh = (int)res->height;
			// Every Resize Mode (on a host with multi-resolution) places the result alike, as the
			// region of definition of Dynamic (pluginResultGeometry): in a layout (runIsLayout), moved
			// by the pos(x,y) of its name (G'MIC's y goes down) from the first input's top-left
			// corner, otherwise at its bottom-left corner; Fixed and Downsample, whose output is
			// Source's rectangle, then crop or pad it, so that switching modes never moves the
			// content. Downsample's result, scaled back to Source's resolution (kUpscaleCommand),
			// has its pos scaled back as well (issue #318). A result resized to Source's size (a host
			// without multi-resolution) has Source's rectangle.
			const int resizeMode = resizeModeOf(sequenceDataP, globalDataP);
			const bool multiRes = hostSupportsMultiResolution();
			const bool dynamic = resizeMode == kResizeModeDynamic && multiRes;
			const World& source = sequenceDataP->inWorld[0];
			const ResultGeometry at = [&] {
				if (!multiRes) {
					ResultGeometry g;
					g.width = sw;
					g.height = sh;
					return g;
				}
				ResultGeometry g = resultGeometryOf(*res, cachedFrame ? cachedFrame->layout : runIsLayout(images, nofImages));
				const int ds = downsampleFactorOf(sequenceDataP, globalDataP);
				if (ds > 1) {
					// (Source's downsampled size, as fullCommand computes it for kUpscaleCommand)
					g.x = upscaledOffset(g.x, source.width, scaledSize(source.width, 1. / ds));
					g.y = upscaledOffset(g.y, source.height, scaledSize(source.height, 1. / ds));
				}
				return g;
			}();
			const int sx1 = source.origin_x + at.x;
			const int sy1 = at.bottom(source.origin_y, source.origin_y + source.height);
			const int dx1 = out.origin_x, dy1 = out.origin_y;
			// a result with a depth (a volume, or a stack of slices) shows its first slice, in its
			// own colours, as in G'MIC-Qt (host_gimp.cpp: "The distance between two channels
			// includes the depth, even if only the first slice is transferred")
			const size_t dplane = (size_t)dw * (size_t)dh, splane = (size_t)sw * (size_t)sh * std::max(1u, res->depth);
			float* const dst = out.data;
			const float* const src = (const float*)res->data;
			const unsigned int spectrum = res->spectrum;
			sequenceDataP->resultHasAlpha = (spectrum == 2 || spectrum == 4);
			// source plane for each output channel, or NULL for opaque alpha
			const float* plane[4];
			for (int c = 0; c < 3; ++c) plane[c] = src + (spectrum >= 3 ? splane * c : 0);
			plane[3] = (spectrum == 2) ? src + splane : (spectrum == 4 ? src + splane * 3 : nullptr);
			const bool same = (sw == dw && sh == dh && sx1 == dx1 && sy1 == dy1);
			if (!same) {
				memset(dst, 0, dplane * 4 * sizeof(float));
			}
			// (a refined prediction with a margin: a result within the output fits, see
			// ResultGeometry; looked up in the cache, never predicted again)
			const bool inside = sx1 >= dx1 && sy1 >= dy1 && sx1 + sw <= dx1 + dw && sy1 + sh <= dy1 + dh;
			const RenderPrediction predicted = !same && dynamic ? prediction : RenderPrediction();
			const bool withinMargin = inside && predicted.geometry && predicted.geometry->hasMargin();
			if (!same && dynamic && !withinMargin) {
				// the output doesn't have the size that the region of definition declared (a size that
				// depends on the pixels, which pluginResultGeometry's probes can't predict, a size rule
				// that isn't affine, a prediction some pixels off, or
				// a host that gives another output): cropped or padded, never resized
				const string where = at.atSourceBottom ? string("Source's bottom-left corner")
					: std::to_string(at.x) + "," + std::to_string(at.y) + " from Source's top-left corner";
				geometryWarning = "The result (" + std::to_string(sw) + "x" + std::to_string(sh) + " at " + where +
					") doesn't match the output (" + std::to_string(dw) + "x" + std::to_string(dh) + "): it is cropped or padded.";
				if (predicted.failed) {
					// the prediction failed or ran out of time (see the log), and the output kept
					// Source's region of definition: the next queries with these values and input
					// sizes get this result's geometry (issue #228). Not after an eviction from the
					// cache: the region of definition was predicted, and may suit other frames better.
					// (Output Layer "Frame": a key per frame. Natron keeps the region of definition of
					// each frame until an edit.)
					rememberRenderedGeometry(predicted, at);
					geometryWarning += frameMode
						? " Its size could not be predicted (see the log): in Natron, this frame stays cropped or padded until the next edit."
						: " Its size could not be predicted (see the log): the other frames with the same settings get it, but in Natron this "
						  "frame stays cropped or padded until the next edit.";
					if (predicted.capped) {
						// (more time doesn't help: the earlier run must end first)
						geometryWarning += " An earlier run of this filter, which was stopped, was still running.";
					} else if (predicted.timedOut) {
						// (not after a failed probe: more time doesn't help there)
						geometryWarning += " It took too long: raise Size Prediction Limit (Advanced Options) to measure it.";
					}
				}
			}
			// overlap, in pixel coordinates (y up)
			const int x1 = std::max(sx1, dx1), x2 = std::min(sx1 + sw, dx1 + dw);
			const int y1 = std::max(sy1, dy1), y2 = std::min(sy1 + sh, dy1 + dh);
			for (int c = 0; c < 4; ++c) {
				if (same) {
					if (plane[c]) memcpy(dst + dplane * c, plane[c], dplane * sizeof(float));
					else std::fill(dst + dplane * c, dst + dplane * (c + 1), 255.f);
					continue;
				}
				for (int y = y1; y < y2; ++y) {
					float* drow = dst + dplane * c + (size_t)(dh - 1 - (y - dy1)) * dw + (x1 - dx1);
					if (plane[c]) {
						const float* srow = plane[c] + (size_t)(sh - 1 - (y - sy1)) * sw + (x1 - sx1);
						memcpy(drow, srow, (size_t)std::max(0, x2 - x1) * sizeof(float));
					} else {
						std::fill(drow, drow + std::max(0, x2 - x1), 255.f);
					}
				}
			}
		}
		// Frame: keep the results for the next frames (their buffers then belong to the cache)
		if (result == 0 && useCache && runGmic && !selected) {
			// out of memory: the results not moved to the cache are freed below, as without cache
			try {
				warning = frameCacheStore(instanceDataP, cacheKey, images, nofImages, effectData.name, previewWarning);
			} catch (const std::bad_alloc&) {
			}
		} else if (result == 0 && useCache && selected) {
			warning = frameCacheNotKept(cacheKey, frameCacheTooLargeWarning(effectData.name));
		}
		if (claim.claimed) { claim.claimed = false; frameCacheRunDone(cacheKey); } // the waiting renders go on
	}
	// (each one before the lines so far: the merge's first, then the geometry's, the preview's)
	warning = joinedLines(previewWarning, warning);
	warning = joinedLines(geometryWarning, warning);
	warning = joinedLines(mergeWarning, warning);
	if (result == 0 && sequenceDataP->outputOpaque && sequenceDataP->resultHasAlpha) {
		// (the host kept an opaque output from other values: see getClipPreferences)
		const string opaqueWarning = "The output is declared opaque, but the result has an alpha channel, which is ignored.";
		warning = joinedLines(opaqueWarning, warning);
	}
	if (result != 0 && !aborted) {
		// persistent message on the node, instead of a modal message on every render
		showRenderError(effect, errmsg, "G'MIC Error");
		ok = false;
	}
	else if (!aborted) {
		showWarnings(effect, sequenceData, effectData.name, warning);
	}

	for (unsigned int i = 0; i < nofImages; i++) {
		if (!images[i].data) continue; // kept by the cache
		bool found = false;
		for (int j = 0; j < globalDataP->nofInputs; j++) {
			if (images[i].data == sequenceDataP->inWorld[j].data) {
				found = true;
				break;
			}
		}
		if (!found) gmic_delete_external((float*)images[i].data);
	}
	return ok;
}

// G'MIC-Qt's preview image, which a press or an edit runs on (pluginRunStatus): the inputs scaled down so
// that the largest one fits in this many pixels
static const int kPressPreviewSize = 512;

// The planar RGBA image in, not empty, scaled down to w x h pixels (at most its size): each pixel
// is the mean of the pixels of in that it covers
static std::vector<float> downscalePlanar(const World& in, int w, int h)
{
	assert(in.width > 0 && in.height > 0);
	const size_t inPlane = (size_t)in.width * (size_t)in.height, plane = (size_t)w * (size_t)h;
	std::vector<float> out(plane * 4);
	for (int y = 0; y < h; ++y) {
		const int y0 = (int)((long long)y * in.height / h), y1 = std::max(y0 + 1, (int)((long long)(y + 1) * in.height / h));
		for (int x = 0; x < w; ++x) {
			const int x0 = (int)((long long)x * in.width / w), x1 = std::max(x0 + 1, (int)((long long)(x + 1) * in.width / w));
			const float n = (float)((y1 - y0) * (x1 - x0));
			for (int c = 0; c < 4; ++c) {
				const float* const src = in.data + inPlane * c;
				float sum = 0.f;
				for (int sy = y0; sy < y1; ++sy) {
					for (int sx = x0; sx < x1; ++sx) sum += src[(size_t)sy * in.width + sx];
				}
				out[plane * c + (size_t)y * w + x] = sum / n;
			}
		}
	}
	return out;
}

// The filter parameters whose G'MIC argument differs in after and before (see
// GmicStatusRun::changed): what G'MIC would get. The values themselves may differ without that: a
// status often gives the values that the run got back, whose text has 8 significant digits.
static vector<int> changedArguments(const SequenceData& before, const SequenceData& after, const GlobalData* globalDataP)
{
	vector<int> changed;
	for (const int i : gmicArguments(globalDataP)) {
		if (globalDataP->param[i].paramType == ParamType::Button) continue;
		if (isRemovablePoint(globalDataP, i)) {
			const float* const b = before.floatValue[i].data();
			const float* const a = after.floatValue[i].data();
			if (floatToString(a[0]) != floatToString(b[0]) || floatToString(a[1]) != floatToString(b[1])) changed.push_back(i);
			if (after.floatValue[i + 1][0] != before.floatValue[i + 1][0]) changed.push_back(i + 1);
		} else if (gmicArgument(&after, globalDataP, i) != gmicArgument(&before, globalDataP, i)) {
			changed.push_back(i);
		}
	}
	return changed;
}

// G'MIC-Qt's FilterParametersWidget::setVisibilityStates() (see GmicStatusRun::visibility), for
// the visibility states of a status (GmicRunState::visibilities). G'MIC-Qt's parameters are the
// filter's own, without the removable points' checkboxes, which only the plug-in has: those stay
// visible with their point, and are skipped here. A state goes to the parameter that passes the
// value (G'MIC-Qt's actual parameters, see isGmicArgument), its initial state (the parsed
// visibility) if unspecified; a parameter that propagates gives it to the notes, links and
// separators right before (Up) or after (Down) it, in order (a later one wins); the others get
// their initial state, Visible.
static vector<std::pair<int, DisplayStatus>> statusDisplay(const vector<std::optional<EffectParameter::Visibility>>& states,
	const GlobalData* globalDataP)
{
	using Visibility = EffectParameter::Visibility;
	vector<std::pair<int, DisplayStatus>> display;
	const EffectData& effectData = effectDataOf(globalDataP);
	if (!effectData.dynamicVisibility) return display;
	// G'MIC-Qt's parameters: indices in effectData.param (and globalDataP->param, minus 1)
	vector<int> params;
	for (int j = 0; j < globalDataP->nofFilterParams; ++j) {
		if (effectData.param[j].paramType != "pointenabled") params.push_back(j);
	}
	vector<bool> actual(params.size(), false); // per params entry: a G'MIC argument
	size_t nofActual = 0;
	for (size_t n = 0; n < params.size(); ++n) {
		actual[n] = isGmicArgument(globalDataP, params[n] + 1);
		if (actual[n]) ++nofActual;
	}
	if (!states.empty() && states.size() != nofActual) {
		gmicLog("openfx-gmic: %s: the status gives %zu visibilities, for %zu parameters: ignored\n",
			effectData.name.c_str(), states.size(), nofActual);
		return display;
	}
	// the state of each parameter: a G'MIC argument's from the status (its initial state if
	// unspecified), Visible for the others until a neighbour gives them one
	vector<Visibility> state(params.size(), Visibility::Visible);
	for (size_t n = 0, k = 0; n < params.size(); ++n) {
		if (!actual[n]) continue;
		const std::optional<Visibility> s = states.empty() ? std::nullopt : states[k++];
		state[n] = s.value_or(effectData.param[params[n]].visibility);
	}
	for (size_t n = 0; n < params.size(); ++n) {
		if (!actual[n]) continue;
		const EffectParameter::Propagation propagation = effectData.param[params[n]].propagation;
		if (propagation == EffectParameter::Propagation::Up) {
			for (size_t m = n; m > 0 && !actual[m - 1]; --m) state[m - 1] = state[n];
		} else if (propagation == EffectParameter::Propagation::Down) {
			for (size_t m = n + 1; m < params.size() && !actual[m]; ++m) state[m] = state[n];
		}
	}
	for (size_t n = 0; n < params.size(); ++n) {
		const int i = params[n] + 1;
		if (!globalDataP->param[i].followsStatus) continue;
		display.emplace_back(i, state[n] == Visibility::Hidden ? DisplayStatus::Hidden :
		                        state[n] == Visibility::Disabled ? DisplayStatus::Disabled : DisplayStatus::Normal);
	}
	return display;
}

// What the G'MIC run of pluginRunStatus uses (see gmicCallTimed: a run that doesn't stop in time,
// after its deadline or a Cancel, keeps it until it is done): the images, its own copies of the
// inputs, the options (its own: a render of the same instance may run at the same time; after
// customCommands, which they point into), the command line, the state that it leaves, and its
// count in gRunningRenders (for the thread count of the renders that start meanwhile), until it is
// joined: when it ends, by the next render, probe or edit, or at the last unload
struct StatusRunData
{
	RunningRender running; // (first: counted before gmicThreadsPrefix)
	std::vector<gmic_interface_image> images;
	unsigned int nofImages = 0;
	std::vector<std::vector<float>> buffers;
	string customCommands;
	GmicInstanceData instance;
	string cmd;
	GmicRunState state;
};

GmicStatusRun pluginRunStatus(SequenceData& sequenceData, const GlobalData& globalData, GmicPersistent* persistent, OFX::ImageEffect& effect,
	bool press)
{
	// (the names used by the PARAM_* macros)
	SequenceData* const sequenceDataP = &sequenceData;
	const GlobalData* const globalDataP = &globalData;
	GmicStatusRun run;
	const EffectData& effectData = effectDataOf(globalDataP);
	// G'MIC-Qt makes no preview run for a filter whose preview command is "_none_"
	// (MainWindow::onPreviewUpdateRequested(), isNoPreviewFilter()), nor for a page without command
	if (effectData.command.empty()) return run;
	if (effectData.noPreview) {
		run.warning = "the filter has no preview command (\"_none_\"), which a press runs: nothing done.";
		return run;
	}
	// after an edit: no run while one of the filter's runs goes on in the background (see
	// abandonedRunGoing). A press, which the user asks for, always runs.
	if (!press && abandonedRunGoing(&effectData)) {
		run.timedOut = true;
		gmicLog("G'MIC: %s: an earlier run of the filter, which was stopped, is still running: no run for the status "
		        "after this edit, the parameters keep their values\n", effectData.name.c_str());
		return run;
	}
	const auto data = std::make_shared<StatusRunData>();
	std::vector<gmic_interface_image>& images = data->images;
	images.resize((size_t)std::max(1, globalDataP->nofInputs));
	unsigned int& nofImages = data->nofImages;
	nofImages = gmicInputImages(sequenceDataP, globalDataP, images.data());
	if (nofImages == 0) return run; // no Source image
	// G'MIC-Qt's preview image: the inputs, all scaled by the same factor so that the largest one
	// fits in kPressPreviewSize pixels (fullCommand then gives its size in _preview_width...), each
	// one's offset from Source as well (issue #313), as G'MIC-Qt scales them (scaledSize,
	// scaledOffset), and names them with it (GmicProcessor::updateImageNames). The status values
	// that depend on the image size may differ slightly from a full-size run's. Not for a filter
	// whose preview is of the full image ("*", PreviewFactor::FullImage): G'MIC-Qt previews it on
	// the inputs at full size (GmicProcessor::execute(), previewFromFullImage).
	SequenceData proxy = sequenceData;
	std::vector<std::vector<float>>& proxyBuffers = data->buffers;
	proxyBuffers.resize(nofImages);
	{
		int extent = 0;
		for (unsigned int i = 0; i < nofImages; ++i) {
			extent = std::max(extent, std::max(sequenceData.inWorld[i].width, sequenceData.inWorld[i].height));
		}
		// Resize Mode "Downsample 1/N" divides the size again (fullCommand): at most
		// kPressPreviewSize in all
		const int ds = downsampleFactorOf(&sequenceData, globalDataP);
		const bool fullImage = effectData.previewFactor == EffectData::PreviewFactor::FullImage;
		if (extent > kPressPreviewSize * ds && !fullImage) {
			const double factor = (double)kPressPreviewSize * ds / extent;
			const World& source = sequenceData.inWorld[0];
			const int sourceTop = source.origin_y + scaledSize(source.height, factor);
			for (unsigned int i = 0; i < nofImages; ++i) {
				World& w = proxy.inWorld[i];
				// the offset of its top-left corner from Source's, as gmicInputName measures it
				const int dx = w.origin_x - source.origin_x;
				const int dy = (source.origin_y + source.height) - (w.origin_y + w.height);
				// an empty input stays empty, as in a render (fullCommand; issue #321: scaledSize
				// gives at least 1 pixel, which downscalePlanar would read past its data)
				const bool empty = w.width <= 0 || w.height <= 0;
				const int pw = empty ? 0 : scaledSize(w.width, factor), ph = empty ? 0 : scaledSize(w.height, factor);
				if (!empty) {
					proxyBuffers[i] = downscalePlanar(w, pw, ph);
					w.data = proxyBuffers[i].data();
				}
				w.width = pw;
				w.height = ph;
				w.origin_x = source.origin_x + scaledOffset(dx, factor);
				w.origin_y = sourceTop - scaledOffset(dy, factor) - ph;
			}
		}
		// the run's own copies of the inputs that are not scaled down (images of at most
		// kPressPreviewSize pixels, or a full-image preview's): those are the host's images, valid
		// only during the action, which a run left in the background outlives (see StatusRunData).
		// G'MIC copies its inputs too, but on the worker thread, which may not have done so when
		// the caller stops waiting.
		for (unsigned int i = 0; i < nofImages; ++i) {
			World& w = proxy.inWorld[i];
			if (!proxyBuffers[i].empty() || w.width <= 0 || w.height <= 0) continue;
			proxyBuffers[i].assign(w.data, w.data + (size_t)w.width * (size_t)w.height * 4);
			w.data = proxyBuffers[i].data();
		}
		nofImages = gmicInputImages(&proxy, globalDataP, images.data());
	}
	// (issue #313) the layers' names with their pos(dx,dy), as for a render (pluginProcess)
	nameInputImages(&proxy, globalDataP, nofImages, images.data());
	// (keyed by the images that the run gets: a preview image that is scaled down is not a render's
	// input, and what the run leaves may depend on its size)
	PersistentRun persistentRun(persistent, &proxy, globalDataP, nofImages);
	// options of its own (and so an error message of its own): a render of the instance may run at
	// the same time (the host calls the instance changed action from its main thread)
	GmicInstanceData& instanceData = data->instance;
	instanceData.options().no_inplace_processing = true;
	// (the custom commands, set in the options by fullCommand())
	string& customCommands = data->customCommands;
	GmicRunState& state = data->state;
	{
		// (after an edit or a press: the user's folders, as in G'MIC-Qt, see ScratchFolders; data's
		// RunningRender is counted)
		data->cmd = gmicThreadsPrefix() +
			fullCommand(&proxy, globalDataP, &instanceData, nofImages, GmicRun::kPress, customCommands);
		// (the user's Cancel stops the run: see HostProgress)
		HostProgress hostProgress(effect, effectData.name, HostProgress::Mode::kPress);
		const GmicCall call = previewStateCall(data->cmd, &nofImages, images.data(), (unsigned int)images.size(), &instanceData.options(),
		                                       &state, persistentRun.value());
		// On the host's main thread, which is never held more than kStopGrace after the user's Cancel
		// (then the run finishes in the background, see gmicCallTimed), as G'MIC-Qt, which never
		// waits for an aborted run. A press, which the user asks for, has no deadline, as G'MIC-Qt's
		// Apply. A run after an edit, at every edit (a drag's steps included), is stopped kStopGrace
		// after the _preview_timeout that the filter gets, so that a filter that stops itself then
		// keeps its status; a run that timed out may have been stopped half-way, and its status is
		// discarded.
		const Deadline deadline = press ? Deadline::max() :
			std::chrono::steady_clock::now() + std::chrono::seconds(kPreviewTimeout) + kStopGrace;
		// (a Cancel at the progress's start: no run)
		if (hostProgress.cancelled()) {
			run.cancelled = true;
			return run;
		}
		bool timedOut = false;
		int result = -1;
		try {
			result = gmicCallTimed(call, deadline, &timedOut, data, effectData, &hostProgress);
		} catch (const std::system_error& e) {
			run.error = e.what();
			gmicLog("G'MIC: %s: the run for the status failed (%s)\n", effectData.name.c_str(), e.what());
			return run;
		}
		if (hostProgress.cancelled()) {
			run.cancelled = true;
			return run;
		}
		if (timedOut) {
			run.timedOut = true;
			gmicLog("G'MIC: %s: the run for the status after an edit took more than %d s: stopped, the parameters keep "
			        "their values\n", effectData.name.c_str(), kPreviewTimeout + (int)kStopGrace.count());
			return run;
		}
		if (result != 0) {
			run.error = instanceData.options().error_message_buffer;
			gmicLog("G'MIC: %s: the preview command failed (%s)\n", effectData.name.c_str(), run.error.c_str());
			return run;
		}
		// (as a preview run in G'MIC-Qt: GmicProcessor::onPreviewThreadFinished())
		persistentRun.done(std::move(state.persistent), state.status);
	}
	run.visibility = statusDisplay(state.visibilities, globalDataP);
	const SequenceData before = sequenceData;
	const size_t nofArguments = gmicArguments(globalDataP).size();
	if (!state.status.empty() && state.status.size() != nofArguments) {
		run.warning = "the filter's preview gives " + std::to_string(state.status.size()) + " values, for " +
			std::to_string(nofArguments) + " parameters: nothing changed.";
	}
	if (!setStatusValues(state.status, globalDataP, sequenceDataP, &run.exact)) return run;
	run.changed = changedArguments(before, sequenceData, globalDataP);
	return run;
}

// A fave's name as G'MIC-Qt's Faves folder shows it, rich text as a filter's name
// (FilterTreeItemDelegate), without a leading '!' (FilterTreeAbstractItem, which marks the item as
// a warning, as the parser drops it from a filter's name): its plain text (strXmlToText), on one
// line: its control characters (U+0000 to U+001F, U+007F to U+009F) and line and paragraph
// separators (U+2028, U+2029) are blanks, then each run of blanks one space, none at its ends
// (strCollapsedBlanks)
static string faveLineName(const string& name)
{
	const bool warning = !name.empty() && name[0] == '!';
	const string text = strXmlToText(std::string_view(name).substr(warning ? 1 : 0));
	const auto byte = [&text](size_t k) { return k < text.size() ? (unsigned char)text[k] : 0u; };
	string line;
	line.reserve(text.size());
	size_t k = 0;
	while (k < text.size()) {
		// (the length of the character in UTF-8, if it becomes a blank)
		size_t blank = 0;
		if (byte(k) < 0x20 || byte(k) == 0x7f) {
			blank = 1;
		} else if (byte(k) == 0xc2 && byte(k + 1) >= 0x80 && byte(k + 1) <= 0x9f) {
			blank = 2;
		} else if (byte(k) == 0xe2 && byte(k + 1) == 0x80 && (byte(k + 2) == 0xa8 || byte(k + 2) == 0xa9)) {
			blank = 3;
		}
		if (blank > 0) {
			line += ' ';
			k += blank;
		} else {
			line += text[k++];
		}
	}
	return strCollapsedBlanks(line);
}

// A name with a " (n)" suffix (any number of blanks, then n in parentheses, at its end)
struct NumberedName {
	string base; // the name without the suffix
	int number; // n, 0 if it is not an int (as QString::toInt())
};

// name's numbered form, if it has one
static std::optional<NumberedName> numberedName(const string& name)
{
	if (name.empty() || name.back() != ')') return std::nullopt;
	const size_t close = name.size() - 1;
	size_t open = close;
	while (open > 0 && std::isdigit((unsigned char)name[open - 1])) --open;
	if (open == close || open == 0 || name[open - 1] != '(') return std::nullopt;
	long long n = 0;
	for (size_t k = open; k < close && n <= std::numeric_limits<int>::max(); ++k) {
		n = n * 10 + (name[k] - '0');
	}
	size_t base = open - 1;
	while (base > 0 && name[base - 1] == ' ') --base;
	return NumberedName{ name.substr(0, base), n <= std::numeric_limits<int>::max() ? (int)n : 0 };
}

// name, or another name if one of taken has it, as G'MIC-Qt's FavesModel::uniqueName() makes it:
// its base name (without a " (n)" suffix) with " (n)", n one more than the largest n of the taken
// names of that base name (2 if only the base name itself is taken)
static string uniqueFaveName(const string& name, const vector<string>& taken)
{
	const std::optional<NumberedName> own = numberedName(name);
	const string base = own ? own->base : name;
	bool unique = true;
	long long nMax = -1; // (not an int: nMax + 1 below)
	for (const string& t : taken) {
		if (t == name) unique = false;
		if (const std::optional<NumberedName> numbered = numberedName(t)) {
			if (numbered->base == base) nMax = std::max(nMax, (long long)numbered->number);
		} else if (t == base && nMax == -1) {
			nMax = 1;
		}
	}
	if (unique || nMax == -1) return name;
	return base + " (" + std::to_string(nMax + 1) + ")";
}

// The names of faves as the Fave parameter's options, which follow its first one, kFaveNone: each
// on one line (faveLineName), and, as G'MIC-Qt shows each fave as an item of its own, an option of
// its own. A fave keeps its name if no option has it, the names that faveLineName leaves as they
// are first, then in the order of the names; the others get G'MIC-Qt's numbered name
// (uniqueFaveName): a fave named "-" is "- (2)", or "- (3)" if another fave is named "- (2)". A
// name that is only markup or blanks is an empty option, as G'MIC-Qt shows an empty item
static vector<string> faveOptions(const vector<Fave>& faves)
{
	const size_t n = faves.size();
	vector<string> lines(n);
	for (size_t i = 0; i < n; ++i) {
		lines[i] = faveLineName(faves[i].name);
	}
	vector<size_t> order(n);
	std::iota(order.begin(), order.end(), size_t{ 0 });
	std::stable_sort(order.begin(), order.end(), [&lines](size_t a, size_t b) { return lines[a] < lines[b]; });
	vector<string> taken{ kFaveNone };
	vector<string> options(n);
	vector<bool> named(n, false);
	for (const bool asIs : { true, false }) {
		for (const size_t i : order) {
			const bool unchanged = lines[i] == faves[i].name;
			const bool free = std::find(taken.begin(), taken.end(), lines[i]) == taken.end();
			if (unchanged != asIs || !free) continue;
			options[i] = lines[i];
			named[i] = true;
			taken.push_back(lines[i]);
		}
	}
	for (const size_t i : order) {
		if (named[i]) continue;
		options[i] = uniqueFaveName(lines[i], taken);
		taken.push_back(options[i]);
	}
	return options;
}

// The faves of faves (and their filters, faveFilters, see PluginGlobalData) that are the plug-in's
// filter's, as G'MIC-Qt lists them: one per name, command and preview command (G'MIC-Qt keys its
// faves by a hash of them: the last one wins), sorted by name, ignoring ASCII case (its Faves
// folder); without those that don't have one value per G'MIC argument (logged: G'MIC-Qt warns,
// and keeps the parameters' default values, FilterParametersWidget::build()). Each name is then
// its option in the Fave parameter (faveOptions), by which they are sorted.
static vector<Fave> filterFaves(const vector<Fave>& faves, const vector<int>& faveFilters, const GlobalData* globalDataP,
	FaveMessages messages)
{
	vector<Fave> result;
	const size_t nofArguments = gmicArguments(globalDataP).size();
	for (size_t k = 0; k < faves.size() && k < faveFilters.size(); ++k) {
		if (faveFilters[k] != globalDataP->pluginIndex) continue;
		const Fave& fave = faves[k];
		if (fave.values.size() != nofArguments) {
			if (messages == FaveMessages::kLogged) {
				gmicLog("openfx-gmic: %s: the fave \"%s\" of %s has %zu values, for %zu parameters: ignored\n", kFavesFile,
				        fave.name.c_str(), effectDataOf(globalDataP).name.c_str(), fave.values.size(), nofArguments);
			}
			continue;
		}
		const auto same = std::find_if(result.begin(), result.end(), [&fave](const Fave& f) {
			return f.name == fave.name && f.command == fave.command && f.previewCommand == fave.previewCommand;
		});
		if (same != result.end()) {
			*same = fave;
		} else {
			result.push_back(fave);
		}
	}
	const vector<string> options = faveOptions(result);
	for (size_t i = 0; i < result.size(); ++i) {
		result[i].name = options[i];
	}
	std::stable_sort(result.begin(), result.end(), [](const Fave& a, const Fave& b) {
		const string la = strLowercase(a.name), lb = strLowercase(b.name);
		return la != lb ? la < lb : a.name < b.name;
	});
	return result;
}

std::vector<Fave> pluginReadFaves(const GlobalData& globalData)
{
	const vector<Fave> faves = readFaves(gmicFolder(), FaveMessages::kQuiet);
	return filterFaves(faves, faveFilters(faves, pluginGlobalData().filters, FaveMessages::kQuiet), &globalData,
	                   FaveMessages::kQuiet);
}

vector<int> pluginRandomize(const GlobalData& globalData, SequenceData& sequenceData)
{
	// seeded on each press from the system's entropy, as G'MIC-Qt's QRandomGenerator::global(), and
	// not shared: no mutable static or thread-local state (thread-local storage keeps macOS from
	// unloading the binary, see tests/regression's plugin_unload)
	std::mt19937 generator{ std::random_device{}() };
	const auto randomInt = [&generator](int lowest, int highest) {
		return std::uniform_int_distribution<int>(lowest, highest)(generator);
	};
	// (G'MIC-Qt's randomReal(), in [lowest, highest), also for lowest > highest)
	const auto randomReal = [&generator](double lowest, double highest) {
		return lowest + std::uniform_real_distribution<double>(0., 1.)(generator) * (highest - lowest);
	};
	const SequenceData before = sequenceData;
	for (int i = 1; i <= globalData.nofFilterParams; ++i) {
		const Parameter& param = globalData.param[i];
		if (!param.random) continue;
		float* const value = sequenceData.floatValue[i].data();
		switch (param.paramType) {
		case ParamType::Float:
			value[0] = (float)randomReal(param.minValue, param.maxValue);
			break;
		case ParamType::Int:
			if (param.minValue <= param.maxValue) value[0] = (float)randomInt((int)param.minValue, (int)param.maxValue);
			break;
		case ParamType::Select: { // (the options that the host has, see describeInContext)
			const int count = std::min((int)param.maxValue + 1, (int)strSplit(param.text, '|').size());
			if (count > 0) value[0] = (float)randomInt(0, count - 1);
		} break;
		case ParamType::Bool:
			value[0] = (float)randomInt(0, 1);
			break;
		case ParamType::Color:
			for (int c = 0; c < 3; ++c) value[c] = (float)randomInt(0, 255) / kGmicValueScale;
			if (param.flags == kParamFlagsColorRGBA) value[3] = (float)randomInt(164, 255) / kGmicValueScale;
			break;
		case ParamType::Point:
			value[0] = (float)randomReal(0., 100.);
			value[1] = (float)randomReal(0., 100.);
			break;
		case ParamType::Text: {
			static const string kCharset = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz01234567890      ";
			string text(randomInt(5, 30), ' ');
			for (char& c : text) c = kCharset[randomInt(0, (int)kCharset.size() - 1)];
			sequenceData.textValue[i] = text;
		} break;
		default:
			break;
		}
	}
	vector<int> changed;
	for (int i = 1; i <= globalData.nofFilterParams; ++i) {
		if (sequenceData.floatValue[i] != before.floatValue[i] || sequenceData.textValue[i] != before.textValue[i]) {
			changed.push_back(i);
		}
	}
	return changed;
}

GmicStatusRun pluginApplyFave(const Fave& fave, const GlobalData& globalData, SequenceData& sequenceData)
{
	const GlobalData* const globalDataP = &globalData;
	GmicStatusRun run;
	const SequenceData before = sequenceData;
	if (!setStatusValues(fave.values, globalDataP, &sequenceData, &run.exact, false)) return run;
	run.changed = changedArguments(before, sequenceData, globalDataP);
	// G'MIC-Qt's VisibilityState per value: -1 unspecified, else ParamVisibility's (an invalid one
	// is unspecified, FilterParametersWidget::setVisibilityStates())
	vector<std::optional<EffectParameter::Visibility>> states;
	for (const int v : fave.visibilities) {
		states.push_back(v >= 0 && v <= 2 ? std::optional<EffectParameter::Visibility>((EffectParameter::Visibility)v) : std::nullopt);
	}
	if (states.size() != fave.values.size()) {
		// (as G'MIC-Qt's build(): the initial states)
		if (!states.empty()) {
			gmicLog("openfx-gmic: %s: the fave \"%s\" has %zu visibilities, for %zu parameters: the initial ones are used\n", kFavesFile,
			        fave.name.c_str(), states.size(), fave.values.size());
		}
		states.clear();
	}
	run.visibility = statusDisplay(states, globalDataP);
	return run;
}

int getNofPlugins()
{
	return (int)pluginGlobalData().filters.size();
}

PluginInfo getPluginInfo(int pluginIndex)
{
	PluginInfo pluginInfo;
	const EffectData& effectData = pluginGlobalData().filters[pluginIndex].data;
	pluginInfo.name = effectData.name;
	pluginInfo.identifier = effectData.uniqueId;
	pluginInfo.category = effectData.category;
	// (the description is made by pluginSetup)
	// The version of every plug-in is G'MIC's major.minor (4.1 for G'MIC 4.1.1, gmic_version 411):
	// the version that a host saves with a node names the G'MIC that made it. Only a new G'MIC major
	// is a new OFX major, which a host reports (Natron loads a node saved with another major using
	// the installed one, and lists it in its error log); a new G'MIC minor, even one that changes a
	// filter's parameters, is an OFX minor, which hosts load silently. So a change of the plug-in's
	// own that breaks saved projects either waits for a new G'MIC major or keeps the old behaviour
	// by default.
	pluginInfo.major_version = gmicVersion() / 100;
	pluginInfo.minor_version = gmicVersion() / 10 % 10;
	return pluginInfo;
}

// the physical memory (frameCacheBudget), 0 if unknown
#if defined(_WIN32)
// (windows.h: included at the top)
#elif defined(__APPLE__)
#include <sys/types.h>
#include <sys/sysctl.h>
#else
#include <unistd.h>
#endif
static unsigned long long physicalMemoryBytes()
{
#if defined(_WIN32)
	MEMORYSTATUSEX status;
	status.dwLength = sizeof(status);
	return GlobalMemoryStatusEx(&status) ? (unsigned long long)status.ullTotalPhys : 0ULL;
#elif defined(__APPLE__)
	unsigned long long mem = 0;
	size_t len = sizeof(mem);
	return sysctlbyname("hw.memsize", &mem, &len, NULL, 0) == 0 ? mem : 0ULL;
#else
	const long pages = sysconf(_SC_PHYS_PAGES), pageSize = sysconf(_SC_PAGESIZE);
	return (pages > 0 && pageSize > 0) ? (unsigned long long)pages * (unsigned long long)pageSize : 0ULL;
#endif
}
