// Parser test (ctest, tests/functional): the rules of gmic_parser.cpp that read the command
// definitions (previewFirst, the hidden filters), on cases that the G'MIC stdlib doesn't have, so
// that a change to these rules can't go unnoticed; and the value() placeholder rule in a locale
// with a decimal comma (fr_FR or de_DE, "skipped" if the system has none); the name, command and
// preview command of a filter as G'MIC-Qt reads them, the reader of G'MIC-Qt's faves file
// (gmic_faves.cpp, #185), the unescaping of texts (textUnescaped, #254), the labels and choice
// options that the host shows, the parameters that G'MIC-Qt randomizes ("~"), the color()
// defaults and strSplitKeepEmpty. Exits 1 if a case fails. Built with gmic_parser.cpp,
// gmic_faves.cpp, gmic_string.cpp and gmic_log.cpp, and run by ctest
// (tests/functional/CMakeLists.txt).
#include <clocale>
#include <cstdio>
#include <string>
#include <vector>

#include "gmic_faves.h"
#include "gmic_parser.h"
#include "gmic_string.h"

namespace {

// One filter per case, each with a parameter; the command definitions after them
const char* const kFilters =
	"#@gui Test Swallow : fx_ta, fx_ta\n"
	"#@gui : A = float(1,0,2)\n"
	"#@gui Test Persist : fx_tb, fx_tb\n"
	"#@gui : B = float(1,0,2)\n"
	"#@gui Test Out Arg : fx_tc, fx_tc\n"
	"#@gui : C = float(1,0,2)\n"
	"#@gui Test Callee Arg : fx_td, fx_td\n"
	"#@gui : D = float(1,0,2)\n"
	"#@gui Test Callee : fx_te, fx_te\n"
	"#@gui : E = float(1,0,2)\n"
	"#@gui Test Continued : fx_tf, fx_tf\n"
	"#@gui : F = float(1,0,2)\n"
	"#@gui Test Joined : fx_tg, fx_tg\n"
	"#@gui : G = float(1,0,2)\n"
	"#@gui Test Cli In Continued : fx_tj, fx_tj\n"
	"#@gui : J = float(1,0,2)\n"
	"#@gui Test Split Def : fx_tk, fx_tk\n"
	"#@gui : K = float(1,0,2)\n"
	"#@gui Test Split Def B : fx_tl, fx_tl\n"
	"#@gui : L = float(1,0,2)\n"
	"#@gui Test Dynamic Arg : fx_th, fx_th\n"
	"#@gui : H = float(1,0,2)\n"
	"#@gui Test Dynamic Minus : fx_ti, fx_ti\n"
	"#@gui : I = float(1,0,2)\n"
	"#@gui Test Window : fx_tm, fx_tm\n"
	"#@gui : M = float(1,0,2)\n"
	"#@gui Test Window Option : fx_tn, fx_tn\n"
	"#@gui : N = float(1,0,2)\n"
	"#@gui Test Window Optional : fx_to, fx_to\n"
	"#@gui : O = float(1,0,2)\n"
	"#@gui Test Window Computed : fx_tp, fx_tp\n"
	"#@gui : P = float(1,0,2)\n"
	"#@gui Test Computed Name : fx_tq, fx_tq\n"
	"#@gui : Q = float(1,0,2)\n"
	"#@gui Test Window Dash If : fx_tr, fx_tr\n"
	"#@gui : R = float(1,0,2)\n"
	"#@gui Test Window Return : fx_ts, fx_ts\n"
	"#@gui : S = float(1,0,2)\n"
	"#@gui Test Window Replaced : fx_tt, fx_tt\n"
	"#@gui : T = float(1,0,2)\n"
	"#@gui Test Window Variable : fx_tu, fx_tu\n"
	"#@gui : U = float(1,0,2)\n"
	"#@gui Test Window Direct : x_ta, x_ta\n"
	"#@gui : W = float(1,0,2)\n"
	// a comment that ends with '\' doesn't continue the line (G'MIC drops the comment first)
	"fx_ta :\n"
	"  skip $* # see C:\\\n"
	"fx_tb :\n"
	"  _persistent=1\n"
	// "ox,oy=..." is an assignment, not the output command ox
	"fx_tc :\n"
	"  ox,oy=0,0 ${-path_rc}x.txt\n"
	// "_fx_td_helper$1" is not a call of _fx_td_helper
	"fx_td :\n"
	"  _fx_td_helper$1\n"
	"_fx_td_helper :\n"
	"  o ${-path_rc}foo.txt\n"
	// a real call of a helper that writes into G'MIC's folder: hidden
	"fx_te :\n"
	"  _fx_te_helper[0]\n"
	"_fx_te_helper :\n"
	"  o ${-path_rc}foo.txt\n"
	// an odd number of '\' continues the line, over a blank line: the definition of fx_tg is
	// part of fx_tf's code, which reads _persistent on the line after it
	"fx_tf :\n"
	"  skip $* \\\n"
	"\n"
	"fx_tg :\n"
	"  _persistent=1\n"
	// a "#@cli" line between the parts of a continued line still documents its command, whose
	// file isn't then one that the filter writes itself: shown
	"fx_tj :\n"
	"  _tj_helper \\\n"
	"#@cli _tj_helper : documented\n"
	"  [0]\n"
	"_tj_helper :\n"
	"  o ${-path_rc}x.txt\n"
	// a definition is on one physical line: "fx_tl \" then ": _persistent=1" is a line of fx_tk
	"fx_tk :\n"
	"  blur 1\n"
	"fx_tl \\\n"
	"  : _persistent=1\n"
	// the status rules (markStatusFilters): _th_helper sets a status with a visibility, so a filter
	// whose preview command calls it has a dynamic visibility; "_th_helper$1" is not a call,
	// "-_th_helper" is
	"_th_helper :\n"
	"  u \"{$1}_1\"\n"
	"fx_th :\n"
	"  _th_helper$1\n"
	"fx_ti :\n"
	"  -_th_helper\n"
	// a filter that always opens a display window (x_ta always runs check_display) is hidden; one
	// that does with some settings only, in the filter or in the command it calls, is shown
	"check_display :\n"
	"  skip 0\n"
	"x_ta : check \"isnum(${1=0})\" check_display $0\n"
	"  blur 1\n"
	"x_tb :\n"
	"  if $1 check_display $0 fi\n"
	"fx_tm :\n"
	"  foreach {\n"
	"    +x_ta. 1\n"
	"  }\n"
	"fx_tn :\n"
	"  if $1\n"
	"    x_ta[-1]\n"
	"  fi\n"
	"fx_to :\n"
	"  x_tb $1\n"
	// a window command of a computed name ("x_" and a variable) hides too; "fx_" and one doesn't
	"fx_tp :\n"
	"  l { m \"foo : x_\"$1 foo }\n"
	"fx_tq :\n"
	"  l { m \"foo : fx_\"$1 foo }\n"
	// "-if" and "-fi" are if and fi
	"fx_tr :\n"
	"  -if $1 -x_ta -fi\n"
	// what comes after a return, here with some settings only, isn't always run
	"fx_ts :\n"
	"  if $1 return fi x_ta\n"
	// the last definition of a command replaces the others
	"x_tc : check_display $0\n"
	"x_tc : blur 1\n"
	"fx_tt :\n"
	"  x_tc\n"
	// variables whose names start with "x_"
	"fx_tu :\n"
	"  repeat 2 { x_$>={w*$>} } e $x_$> u ${x_$>}\n";

// value(0.5) is a number, not a placeholder that the preview's status fills: no previewFirst,
// whatever the locale's decimal point
const char* const kValueFilter =
	"#@gui Test Value : fx_tv, fx_tv_preview\n"
	"#@gui : V = value(0.5)\n"
	"#@gui : A = float(1,0,2)\n"
	"fx_tv :\n"
	"  blur $2\n"
	"fx_tv_preview :\n"
	"  fx_tv $*\n";

// The rules on the #@gui lines alone (issue #204: no rule names a filter, an author or a folder
// other than G'MIC's Sequences convention): the pages of an About folder are filters of a folder
// like any other; a filter with "[interactive]" in any of its lines is left out, also in a Various
// folder; an "[Animated]" filter outside the Sequences folders is shown, and the filters of the
// Sequences folders are sequence generators (issue #255); a folder() parameter with "Frames" in a
// parameter name hides a filter (issue #64), but not in a Sequences folder (issue #291: G'MIC's
// [Animated] filters, which may also save their frames into a folder); the page that G'MIC's
// update_deprecate adds to an outdated update file is shown, as in G'MIC-Qt, with no command; names
// are not abbreviated.
const char* const kGuiFilters =
	"#@gui <i>About</i>\n"
	"#@gui Test About Page : _none_, _none_\n"
	"#@gui : _ = note(\"text\")\n"
	"#@gui _<i>Various</i>\n"
	"#@gui Test Various : fx_tw, fx_tw\n"
	"#@gui : Mode = choice(\"Off\",\"New Curves [interactive]\")\n"
	"#@gui Test inverse Name : fx_tx, fx_tx\n"
	"#@gui : X = float(1,0,2)\n"
	"#@gui _<i>Rendering</i>\n"
	"#@gui Test Anim [Animated] : fx_tz, fx_tz\n"
	"#@gui : Z = float(1,0,2)\n"
	"#@gui Test Frames Folder : fx_tu, fx_tu\n"
	"#@gui : Frames = int(10,2,100)\n"
	"#@gui : Output Folder = folder()\n"
	"#@gui _<b>Sequences</b>\n"
	"#@gui Test Sequence : fx_ty, fx_ty\n"
	"#@gui : Frames = int(10,2,100)\n"
	"#@gui Test Sequence Files [Animated] : fx_tt, fx_tt\n"
	"#@gui : Frames = _int(10,2,100)\n"
	"#@gui : Output as Frames = _bool(1)\n"
	"#@gui : Output as Files = _bool()\n"
	"#@gui : Output Folder = _folder()\n"
	"#@gui ________\n"
	"#@gui !<b><i>[ New Version Available! ]</i></b> : _none_, _none_\n"
	"#@gui : note = note{\"A new version is available\"}\n";

// The input mode declared on the filter line (issue #187): "*" (All) and "+" (Active and below)
// make a filter with layer inputs; "+" gives it Layer -1 only (EffectData::activeAndBelow).
// Both make their Inputs parameter default to the layers (EffectData::declaredAll, issue #289).
const char* const kInputModes =
	"#@gui _<i>Layers</i>\n"
	"#@gui Test Mode All : fx_ma, fx_ma : *\n"
	"#@gui : X = float(1,0,2)\n"
	"#@gui Test Mode Below : fx_mb, fx_mb(0) : +\n"
	"#@gui : X = float(1,0,2)\n"
	"#@gui Test Mode None : fx_mn, fx_mn\n"
	"#@gui : X = float(1,0,2)\n"
	// no input mode, but a text that names one layer or more (#336, Map from Reference): layer
	// inputs; not a word that only starts with it
	"#@gui Test Mode Text Layers : fx_mt, fx_mt\n"
	"#@gui : Source = choice(\"Layer(s)\",\"From File\")\n"
	"#@gui Test Mode Text Not Layers : fx_mt, fx_mt\n"
	"#@gui : Source = choice(\"Sublayer(s)\",\"From File\")\n";

// The labels and choice options that the host shows (EffectParameter::label, optionLabels): as
// G'MIC-Qt, the plain text of the HTML ones, the others as they are; the names and the options
// themselves, which saved projects use, as written
const char* const kLabels =
	"#@gui Test Labels : fx_lb, fx_lb\n"
	"#@gui : 10. Density &#40;&#37;&#41; = float(1,0,2)\n"
	"#@gui : Mode = choice(\"On &#40;Extrapolate&#41;\",\"All 90&deg; Rotations\",\"<i>A</i>  &amp;  B\",\"Two  Spaces\")\n"
	"#@gui : Center &#40;%&#41; = point(50,50,1)\n"
	"#@gui : a < b = float(1,0,2)\n";

// "~" before a parameter's type, alone or with "_" (G'MIC-Qt's acceptRandom), and its type
const char* const kRandom =
	"#@gui Test Random : fx_rd, fx_rd\n"
	"#@gui : A = ~float(1,0,2)\n"
	"#@gui : B = _~int(1,0,2)\n"
	"#@gui : C = ~_choice(\"x\",\"y\")\n"
	"#@gui : D = float(1,0,2)\n"
	"#@gui : E = _bool(0)\n";

// color() defaults as G'MIC-Qt's ColorParameter::initFromText() reads them: integer channels
// (signed, blanks around them, in an int's range), alpha only with exactly four (of five or more,
// the first three are read), or #RRGGBB[AA]; any other channel ("1.5", "nan", an empty field) makes
// the definition malformed: a hidden black
const char* const kColors =
	"#@gui Test Colors : fx_col, fx_col\n"
	"#@gui : A = color(1, -2 ,+300,4)\n"
	"#@gui : B = color(#0a0B0c)\n"
	"#@gui : C = color(1,2,3,4,x)\n"
	"#@gui : D = color(1.5,2,3)\n"
	"#@gui : E = color(nan)\n"
	"#@gui : F = color(1,,3)\n"
	"#@gui : G = color()\n"
	"#@gui : H = color(#12345)\n"
	"#@gui : I = color(1,2,3,9999999999)\n"
	"#@gui : J = color(00000000001,2,3)\n"
	"#@gui : K = color(1,2,3,4,)\n"
	"#@gui : L = color(1,2,3,x,5)\n";

// "<name>" in <category>[, no command][, sequence], or "hidden" (d null)
std::string describe(const gmic_ofx::EffectData* d)
{
	if (!d) return "hidden";
	return "\"" + d->name + "\" in " + d->category + (d->command.empty() ? ", no command" : "") + (d->sequence ? ", sequence" : "");
}

// G'MIC-Qt's name, command and preview command (EffectData::guiName...): markup and "_none_"
// kept, the preview factor and the input mode left out, the main command without a comma
const char* const kGuiIdentity =
	"#@gui <i>Test</i> Identity : fx_id_main , fx_id_preview(0.5)+ : *\n"
	"#@gui : A = float(1,0,2)\n"
	"#@gui Test No Comma : fx_nc\n"
	"#@gui : B = float(1,0,2)\n"
	"#@gui Test No Main : _none_, fx_nm_preview\n"
	"#@gui : C = float(1,0,2)\n";

// the faves read from a JSON text, "name|originalName|command|preview|values|visibilities;" per
// fave (the values and visibilities ','-separated), or "error" if the text is not a faves file
std::string faves(const std::string& json)
{
	std::string error;
	const std::vector<gmic_ofx::Fave> fs = gmic_ofx::parseFaves(json, error);
	if (!error.empty()) return "error";
	std::string r;
	for (const gmic_ofx::Fave& f : fs) {
		r += f.name + "|" + f.originalName + "|" + f.command + "|" + f.previewCommand + "|";
		for (size_t k = 0; k < f.values.size(); ++k) r += (k ? "," : "") + f.values[k];
		r += "|";
		for (size_t k = 0; k < f.visibilities.size(); ++k) r += (k ? "," : "") + std::to_string(f.visibilities[k]);
		r += ";";
	}
	return r;
}

// s with its bytes that are not printable ASCII as \xHH (the test's output stays ASCII)
std::string visible(const std::string& s)
{
	std::string r;
	for (const char c : s) {
		const unsigned char u = (unsigned char)c;
		if (u >= 0x20 && u < 0x7f) {
			r += c;
		} else {
			char hex[5];
			std::snprintf(hex, sizeof(hex), "\\x%02x", u);
			r += hex;
		}
	}
	return r;
}

const gmic_ofx::EffectData* find(const std::vector<gmic_ofx::Filter>& filters, const std::string& id)
{
	for (const gmic_ofx::Filter& f : filters) {
		if (f.data.uniqueId == id) return &f.data;
	}
	return nullptr;
}

} // namespace

int main()
{
	const std::vector<gmic_ofx::Filter> filters = gmic_ofx::gmic_parse_multi(kFilters);
	struct Case
	{
		const char* id;
		bool shown;
		bool previewFirst;
	};
	const Case cases[] = {
		{ "eu.gmic.TestSwallow", true, false },
		{ "eu.gmic.TestPersist", true, true },
		{ "eu.gmic.TestOutArg", true, false },
		{ "eu.gmic.TestCalleeArg", true, false },
		{ "eu.gmic.TestCallee", false, false },
		{ "eu.gmic.TestContinued", true, true },
		{ "eu.gmic.TestJoined", true, false },
		{ "eu.gmic.TestCliInContinued", true, false },
		{ "eu.gmic.TestSplitDef", true, true },
		{ "eu.gmic.TestSplitDefB", true, false },
		{ "eu.gmic.TestWindow", false, false },
		{ "eu.gmic.TestWindowOption", true, false },
		{ "eu.gmic.TestWindowOptional", true, false },
		{ "eu.gmic.TestWindowComputed", false, false },
		{ "eu.gmic.TestComputedName", true, false },
		{ "eu.gmic.TestWindowDashIf", true, false },
		{ "eu.gmic.TestWindowReturn", true, false },
		{ "eu.gmic.TestWindowReplaced", true, false },
		{ "eu.gmic.TestWindowVariable", true, false },
		{ "eu.gmic.TestWindowDirect", false, false },
	};
	int failed = 0;
	// the calls of a command that sets a status with a visibility
	const struct { const char* id; bool dynamicVisibility; } dynamics[] = {
		{ "eu.gmic.TestDynamicArg", false },
		{ "eu.gmic.TestDynamicMinus", true },
	};
	for (const auto& c : dynamics) {
		const gmic_ofx::EffectData* const d = find(filters, c.id);
		const bool ok = d && d->dynamicVisibility == c.dynamicVisibility && d->statusOnEdit == c.dynamicVisibility;
		if (!ok) ++failed;
		std::printf("%s %s: %s (expected %s)\n", ok ? "ok" : "FAIL", c.id,
			!d ? "hidden" : d->dynamicVisibility ? "dynamic visibility" : "static", c.dynamicVisibility ? "dynamic visibility" : "static");
	}
	// the #@gui rules: the id, then the expected describe() result
	const std::vector<gmic_ofx::Filter> guiFilters = gmic_ofx::gmic_parse_multi(kGuiFilters);
	const struct { const char* id; const char* expected; } guiCases[] = {
		{ "eu.gmic.TestAboutPage", "\"G'MIC Test About Page\" in G'MIC/About, no command" },
		{ "eu.gmic.TestVarious", "hidden" },
		{ "eu.gmic.TestinverseName", "\"G'MIC Test inverse Name\" in G'MIC/Various" },
		{ "eu.gmic.TestAnimAnimated", "\"G'MIC Test Anim Animated\" in G'MIC/Rendering" },
		{ "eu.gmic.TestFramesFolder", "hidden" },
		{ "eu.gmic.TestSequence", "\"G'MIC Test Sequence\" in G'MIC/Sequences, sequence" },
		{ "eu.gmic.TestSequenceFilesAnimated", "\"G'MIC Test Sequence Files Animated\" in G'MIC/Sequences, sequence" },
		{ "eu.gmic.NewVersionAvailable", "\"G'MIC New Version Available!\" in G'MIC, no command" },
	};
	for (const auto& c : guiCases) {
		const std::string got = describe(find(guiFilters, c.id));
		const bool ok = got == c.expected;
		if (!ok) ++failed;
		std::printf("%s %s: %s (expected %s)\n", ok ? "ok" : "FAIL", c.id, got.c_str(), c.expected);
	}
	// G'MIC-Qt's identity of a filter (its faves name it so)
	const std::vector<gmic_ofx::Filter> identityFilters = gmic_ofx::gmic_parse_multi(kGuiIdentity);
	const struct { const char* id; const char* expected; } identityCases[] = {
		{ "eu.gmic.TestIdentity", "<i>Test</i> Identity|fx_id_main|fx_id_preview" },
		{ "eu.gmic.TestNoComma", "Test No Comma|fx_nc|fx_nc" },
		{ "eu.gmic.TestNoMain", "Test No Main|_none_|fx_nm_preview" },
	};
	for (const auto& c : identityCases) {
		const gmic_ofx::EffectData* const d = find(identityFilters, c.id);
		const std::string got = d ? d->guiName + "|" + d->guiCommand + "|" + d->guiPreviewCommand : std::string("hidden");
		const bool ok = got == c.expected;
		if (!ok) ++failed;
		std::printf("%s %s: %s (expected %s)\n", ok ? "ok" : "FAIL", c.id, got.c_str(), c.expected);
	}
	// G'MIC-Qt's faves file: what FavesModelReader::loadFaves() keeps, in QJsonDocument's syntax
	const struct { const char* what; std::string json; const char* expected; } faveCases[] = {
		{ "a fave", R"([{"Name":"A","originalName":"F","command":"c","preview":"p",)"
			R"("defaultParameters":["1","x,y",""],"defaultVisibilities":[-1,0,2]}])", "A|F|c|p|1,x,y,|-1,0,2;" },
		// (an e acute, a surrogate pair, an unpaired surrogate: U+FFFD)
		{ "escapes", R"( [ {"Name":"\"q\" \\ \/ é 😀 \ud800","command":"c\tn\n"} ] )",
			"\"q\" \\ / \xc3\xa9 \xf0\x9f\x98\x80 \xef\xbf\xbd||c\tn\n|||;" },
		{ "no name or no command, not an object: left out; the last of two members; other types",
			R"([{"Name":"A"},{"command":"c"},1,"s",null,)"
			R"({"Name":"B","command":"c","Name":"C","defaultParameters":[1,true,"v"],"defaultVisibilities":[1.5,"2",7,1e9,1e10]}])",
			"C||c||,,v|0,0,7,1000000000,0;" },
		{ "an empty array", "[]", "" },
		{ "a byte-order mark", "\xEF\xBB\xBF[{\"Name\":\"A\",\"command\":\"c\"}]", "A||c|||;" },
		{ "an object", R"({"Name":"A","command":"c"})", "error" },
		{ "a trailing comma", R"([{"Name":"A","command":"c"},])", "error" },
		{ "an unterminated string", R"([{"Name":"A)", "error" },
		{ "a control character in a string", "[{\"Name\":\"A\tB\"}]", "error" },
		{ "a leading zero", "[01]", "error" },
		{ "garbage after the array", "[] x", "error" },
		{ "deep nesting", std::string(300, '[') + std::string(300, ']'), "error" },
		{ "nesting within the limit", "[" + std::string(200, '[') + std::string(200, ']') + "]", "" },
	};
	for (const auto& c : faveCases) {
		const std::string got = faves(c.json);
		const bool ok = got == c.expected;
		if (!ok) ++failed;
		std::printf("%s faves, %s: %s (expected %s)\n", ok ? "ok" : "FAIL", c.what, got.c_str(), c.expected);
	}
	// G'MIC-Qt's unescaped() (cimg::strunescape), which text() defaults and the text() values of a
	// status get (#254)
	const struct { const char* text; const char* expected; } unescapeCases[] = {
		{ R"(a\nb\tc\\d\"e)", "a\nb\tc\\d\"e" },
		{ R"(\251 \x41 \u00e9 \U0001F600)", "\xa9 A \xc3\xa9 \xf0\x9f\x98\x80" },
		{ R"(\q \u12)", "q u12" },
		// a '\' at the end stays (#254)
		{ R"(C:\)", "C:\\" },
		// a decoded NUL ends the text
		{ R"(a\0b)", "a" },
		{ R"(a\x00b\u0000c)", "a" },
	};
	for (const auto& c : unescapeCases) {
		const std::string got = gmic_ofx::textUnescaped(c.text);
		const bool ok = got == c.expected;
		if (!ok) ++failed;
		std::printf("%s textUnescaped(%s): %s (expected %s)\n", ok ? "ok" : "FAIL", c.text, visible(got).c_str(),
			visible(c.expected).c_str());
	}
	// the labels: "name|label" per parameter, then the choice's "option|label" (';'-separated)
	{
		const std::vector<gmic_ofx::Filter> labelFilters = gmic_ofx::gmic_parse_multi(kLabels);
		const gmic_ofx::EffectData* const d = find(labelFilters, "eu.gmic.TestLabels");
		std::string got = d ? std::string() : std::string("hidden");
		for (size_t i = 0; d && i < d->param.size(); ++i) {
			const gmic_ofx::EffectParameter& p = d->param[i];
			got += p.name + "|" + p.label + ";";
			const std::vector<std::string> options = gmic_ofx::strSplit(p.text, '|');
			for (size_t k = 0; p.paramType == "choice" && k < options.size(); ++k) {
				got += options[k] + "|" + (k < p.optionLabels.size() ? p.optionLabels[k] : std::string("?")) + ";";
			}
		}
		const std::string expected = "10. Density &#40;&#37;&#41;|10. Density (%);"
			"Mode|Mode;On &#40;Extrapolate&#41;|On (Extrapolate);All 90&deg; Rotations|All 90\xc2\xb0 Rotations;"
			"<i>A</i>  &amp;  B|A & B;Two  Spaces|Two  Spaces;"
			"Center &#40;%&#41;|Center;Center &#40;%&#41; Enabled|Center Enabled;a < b|a < b;";
		const bool ok = got == expected;
		if (!ok) ++failed;
		std::printf("%s eu.gmic.TestLabels: %s (expected %s)\n", ok ? "ok" : "FAIL", visible(got).c_str(), visible(expected).c_str());
	}
	// the "~" flag: "name:type:random" per parameter
	{
		const std::vector<gmic_ofx::Filter> randomFilters = gmic_ofx::gmic_parse_multi(kRandom);
		const gmic_ofx::EffectData* const d = find(randomFilters, "eu.gmic.TestRandom");
		std::string got = d ? std::string() : std::string("hidden");
		for (size_t i = 0; d && i < d->param.size(); ++i) {
			const gmic_ofx::EffectParameter& p = d->param[i];
			got += p.name + ":" + p.paramType + ":" + (p.random ? "1" : "0") + ";";
		}
		const char* const expected = "A:float:1;B:int:1;C:choice:1;D:float:0;E:bool:0;";
		const bool ok = got == expected;
		if (!ok) ++failed;
		std::printf("%s eu.gmic.TestRandom: %s (expected %s)\n", ok ? "ok" : "FAIL", got.c_str(), expected);
	}
	// the color() defaults: "name:type:default[:hidden];" per parameter
	{
		const std::vector<gmic_ofx::Filter> colorFilters = gmic_ofx::gmic_parse_multi(kColors);
		const gmic_ofx::EffectData* const d = find(colorFilters, "eu.gmic.TestColors");
		std::string got = d ? std::string() : std::string("hidden");
		for (size_t i = 0; d && i < d->param.size(); ++i) {
			const gmic_ofx::EffectParameter& p = d->param[i];
			got += p.name + ":" + p.paramType + ":" + p.defaultValue +
				(p.visibility == gmic_ofx::EffectParameter::Visibility::Hidden ? ":hidden;" : ";");
		}
		const char* const expected = "A:color:1|-2|300|4;B:color:10|11|12;C:color:1|2|3;D:color:0|0|0:hidden;"
			"E:color:0|0|0:hidden;F:color:0|0|0:hidden;G:color:0|0|0:hidden;H:color:0|0|0:hidden;I:color:0|0|0|0:hidden;J:color:1|2|3;"
			"K:color:1|2|3;L:color:1|2|3;";
		const bool ok = got == expected;
		if (!ok) ++failed;
		std::printf("%s eu.gmic.TestColors: %s (expected %s)\n", ok ? "ok" : "FAIL", got.c_str(), expected);
	}
	// strSplitKeepEmpty, which splits the color() fields and the status values: untrimmed fields,
	// the empty ones included
	{
		std::string got;
		for (const char* s : { " 1,,3 ", "", "," }) {
			for (const std::string& f : gmic_ofx::strSplitKeepEmpty(s, ',')) {
				got += "[" + f + "]";
			}
			got += ";";
		}
		const char* const expected = "[ 1][][3 ];[];[][];";
		const bool ok = got == expected;
		if (!ok) ++failed;
		std::printf("%s strSplitKeepEmpty: %s (expected %s)\n", ok ? "ok" : "FAIL", got.c_str(), expected);
	}
	// the declared input modes: the id, then multiLayer, activeAndBelow and declaredAll
	const std::vector<gmic_ofx::Filter> modeFilters = gmic_ofx::gmic_parse_multi(kInputModes);
	const struct { const char* id; bool multiLayer; bool activeAndBelow; bool declaredAll; } modeCases[] = {
		{ "eu.gmic.TestModeAll", true, false, true },
		{ "eu.gmic.TestModeBelow", true, true, false },
		{ "eu.gmic.TestModeNone", false, false, false },
		{ "eu.gmic.TestModeTextLayers", true, false, false },
		{ "eu.gmic.TestModeTextNotLayers", false, false, false },
	};
	for (const auto& c : modeCases) {
		const gmic_ofx::EffectData* const d = find(modeFilters, c.id);
		const bool ok = d && d->multiLayer == c.multiLayer && d->activeAndBelow == c.activeAndBelow &&
			d->declaredAll == c.declaredAll;
		if (!ok) ++failed;
		std::printf("%s %s: %s (expected multiLayer %d, activeAndBelow %d, declaredAll %d)\n", ok ? "ok" : "FAIL", c.id,
			!d ? "hidden" : (std::string("multiLayer ") + (d->multiLayer ? "1" : "0") + ", activeAndBelow " +
				(d->activeAndBelow ? "1" : "0") + ", declaredAll " + (d->declaredAll ? "1" : "0")).c_str(),
			c.multiLayer, c.activeAndBelow, c.declaredAll);
	}
	// the locale: the first one with a decimal comma that the system has
	const char* locale = nullptr;
	// (fr-FR and de-DE: their names on Windows)
	for (const char* l : { "fr_FR.UTF-8", "fr_FR.utf8", "de_DE.UTF-8", "de_DE.utf8", "fr-FR", "de-DE" }) {
		if (std::setlocale(LC_NUMERIC, l)) {
			locale = l;
			break;
		}
	}
	if (locale) {
		const std::vector<gmic_ofx::Filter> valueFilters = gmic_ofx::gmic_parse_multi(kValueFilter);
		const gmic_ofx::EffectData* const d = find(valueFilters, "eu.gmic.TestValue");
		const bool ok = d && !d->previewFirst;
		if (!ok) ++failed;
		std::printf("%s eu.gmic.TestValue in %s: %s (expected no previewFirst)\n", ok ? "ok" : "FAIL", locale,
			!d ? "hidden" : d->previewFirst ? "previewFirst" : "no previewFirst");
		std::setlocale(LC_NUMERIC, "C");
	} else {
		std::printf("skipped eu.gmic.TestValue: no fr_FR or de_DE locale\n");
	}
	for (const Case& c : cases) {
		const gmic_ofx::EffectData* const d = find(filters, c.id);
		const bool ok = (d != nullptr) == c.shown && (!d || d->previewFirst == c.previewFirst);
		if (!ok) ++failed;
		std::printf("%s %s: %s (expected %s%s)\n", ok ? "ok" : "FAIL", c.id, d ? (d->previewFirst ? "shown, previewFirst" : "shown") : "hidden",
			c.shown ? "shown" : "hidden", c.previewFirst ? ", previewFirst" : "");
	}
	std::printf("%d failed\n", failed);
	return failed ? 1 : 0;
}
