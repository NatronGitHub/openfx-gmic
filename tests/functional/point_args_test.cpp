// Test of the point() arguments that give a point's handle its colour, opacity and radius (issue
// #176), as G'MIC 4.1.0 and G'MIC-Qt read them: point(X,Y,_removable,_R,_G,_B,_[-]A,_radius[%])
// (#329: G'MIC 4.1.0 removed the _burst argument that came before _R), G'MIC-Qt's colormap (its
// order, its restart for each filter, its pseudo-random colours after the seventh), and malformed
// arguments, which are ignored. Then the style that the plug-in gives these handles
// (pointHandleStyle, gmic_point_style.h), as G'MIC-Qt draws its keypoints: the opacity, the radius
// in screen pixels (also in percent of the image's diagonal, and 0); and the value a drag gives
// (pointHandleDragValue). hostDemo
// has no overlays: no other test sees them.
// Built with Helpers/gmic_parser.cpp, gmic_point_style.cpp, gmic_string.cpp and gmic_log.cpp only
// (and openfx/include for ofxCore.h), and run by ctest (tests/functional/CMakeLists.txt); exits
// with 1 if a check fails.
#include <cmath>
#include <cstdio>
#include <limits>
#include <optional>
#include <string>
#include <vector>

#include "gmic_parser.h"
#include "gmic_point_style.h"

namespace {

const char* const kFilters =
	"#@gui Point Test A : fx_point_test_a, fx_point_test_a\n"
	"#@gui : A1 = point(10,20)\n"
	"#@gui : A2 = point(10,20,0,10,20,30,-0,5%)\n"
	"#@gui : A3 = point(10,20,0)\n"
	"#@gui : A4 = point(10,20,0,100)\n"
	"#@gui : A5 = point(10,20,0,100,50)\n"
	"#@gui : A6 = point(10,20,-1,1,2,3,-128,2.5 %)\n"
	"#@gui : A7 = point(50,50)\n"
	"#@gui : A8 = point(50,50)\n"
	"#@gui : A9 = point(50,50)\n"
	"#@gui : A10 = point(50,50)\n"
	"#@gui : A11 = point(50,50)\n"
	"#@gui : A12 = point(50,50)\n"
	"#@gui : A13 = point(50,50,,,,,,,)\n"
	"fx_point_test_a :\n"
	"#@gui Point Test B : fx_point_test_b, fx_point_test_b\n"
	"#@gui : B1 = point(1,2)\n"
	"#@gui : B2 = point(1,2,0,x)\n"
	"#@gui : B3 = point(1,2,0,1.5,8,7)\n"
	"#@gui : B4 = point(1,2,0,99999999999)\n"
	"#@gui : B5 = point(1,2,0,+9,1.5,-1,256)\n"
	"#@gui : B6 = point(1,2,0,300,-5,+-2)\n"
	"#@gui : B7 = point(1,2,0,1,10,20,30)\n"
	"fx_point_test_b :\n"
	"#@gui Point Test C : fx_point_test_c, fx_point_test_c\n"
	"#@gui : C1 = point(50,50,0,255,0,0,128,0)\n"
	"#@gui : C2 = point(50,50,0,255,0,0,300,20000)\n"
	"#@gui : C3 = point(50,50,0,255,0,0,-255,-3)\n"
	"#@gui : C4 = point(50,50,0,255,0,0,x,y)\n"
	"#@gui : C5 = point(50,50,0,255,0,0,64,+7.9)\n"
	"#@gui : C6 = point(50,50,0,255,0,0,64,2000%)\n"
	"#@gui : C7 = point(50,50,0,255,0,0,-2147483648,1e39)\n"
	"#@gui : C8 = point(50,50,0,255,0,0,64,inf)\n"
	"#@gui : C9 = point(50,50,0,255,0,0,64,%)\n"
	"fx_point_test_c :\n";

struct Expected
{
	const char* filter;
	const char* name;
	gmic_ofx::PointHandle handle;
};

// the handle G'MIC-Qt gives these points (PointParameter::initFromText): colour, alpha, whether it
// keeps its opacity while dragged, radius (negative: percent); the pseudo-random colours of A12 and
// A13 are PointParameter::randomChannel's (seed 12345)
const Expected kExpected[] = {
	{ "Point Test A", "A1", { { 255, 255, 255 } } },
	{ "Point Test A", "A2", { { 10, 20, 30 }, 0, true, -5.f } }, // -0: keeps its opacity 0; 5%
	{ "Point Test A", "A3", { { 255, 0, 0 } } }, // A2 has a colour: the next one
	{ "Point Test A", "A4", { { 100, 100, 100 } } }, // R alone: a gray
	{ "Point Test A", "A5", { { 100, 50, 0 } } }, // R,G: blue 0
	{ "Point Test A", "A6", { { 1, 2, 3 }, 128, true, -2.5f } }, // "2.5 %"
	{ "Point Test A", "A7", { { 0, 255, 0 } } },
	{ "Point Test A", "A8", { { 64, 64, 255 } } },
	{ "Point Test A", "A9", { { 0, 255, 255 } } },
	{ "Point Test A", "A10", { { 255, 0, 255 } } },
	{ "Point Test A", "A11", { { 255, 255, 0 } } },
	{ "Point Test A", "A12", { { 0, 220, 4 } } },
	{ "Point Test A", "A13", { { 101, 170, 31 } } }, // empty arguments skipped
	{ "Point Test B", "B1", { { 255, 255, 255 } } }, // the colormap restarts
	{ "Point Test B", "B2", { { 255, 0, 0 } } }, // a malformed R is ignored: the colormap
	{ "Point Test B", "B3", { { 0, 255, 0 } } }, // so is 1.5: G and B without R, the colormap
	{ "Point Test B", "B4", { { 64, 64, 255 } } }, // R out of range: ignored, the colormap
	{ "Point Test B", "B5", { { 9, 9, 0 } } }, // +9; G 1.5 ignored; B -1 clamped
	{ "Point Test B", "B6", { { 255, 0, 0 } } }, // R 300, G -5 clamped; B +-2 ignored (blue 0 after R,G)
	{ "Point Test B", "B7", { { 1, 10, 20 }, 30 } }, // an older filter's _burst (1) is read as R: B is its A
	{ "Point Test C", "C1", { { 255, 0, 0 }, 128, false, 0.f } }, // radius 0: the halo only
	{ "Point Test C", "C2", { { 255, 0, 0 }, 255, false, 10000.f } }, // A and radius clamped
	{ "Point Test C", "C3", { { 255, 0, 0 }, 255, true, -3.f } }, // a negative radius is in percent too
	{ "Point Test C", "C4", { { 255, 0, 0 } } }, // malformed A and radius: ignored
	{ "Point Test C", "C5", { { 255, 0, 0 }, 64, false, 7.9f } },
	{ "Point Test C", "C6", { { 255, 0, 0 }, 64, false, -1000.f } }, // 2000% clamped to 1000%
	{ "Point Test C", "C7", { { 255, 0, 0 }, 255, true } }, // |INT_MIN| clamped; 1e39 is no float: ignored
	{ "Point Test C", "C8", { { 255, 0, 0 }, 64 } }, // inf: ignored
	{ "Point Test C", "C9", { { 255, 0, 0 }, 64 } }, // "%" alone: ignored
};

bool same(const gmic_ofx::PointHandle& a, const gmic_ofx::PointHandle& b)
{
	for (int c = 0; c < 3; c++) {
		if (a.color[c] != b.color[c]) return false;
	}
	return a.alpha == b.alpha && a.keepOpacityWhileDragged == b.keepOpacityWhileDragged && a.radius == b.radius;
}

void print(const char* what, const gmic_ofx::PointHandle& h)
{
	std::printf("  %s: rgb %d,%d,%d alpha %d%s radius %g\n", what, h.color[0], h.color[1], h.color[2], h.alpha,
		h.keepOpacityWhileDragged ? " (kept while dragged)" : "", h.radius);
}

struct StyleCase
{
	const char* what;
	gmic_ofx::PointHandle handle;
	bool hasImage;
	OfxPointD pixelScale;
	gmic_ofx::PointHandleStyle expected;
};

constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
// the image: Source's region of definition, 200x100 canonical units, offset; its diagonal is
// 223.6 units
const OfxRectD kImage = { 10., 20., 210., 120. };

gmic_ofx::PointHandle handle(int alpha, bool keep, float radius)
{
	gmic_ofx::PointHandle h;
	h.alpha = alpha;
	h.keepOpacityWhileDragged = keep;
	h.radius = radius;
	return h;
}

const StyleCase kStyles[] = {
	{ "default", {}, true, { 1., 1. }, { 1., false, 9. } },
	{ "alpha 0 (transparent, kept)", handle(0, true, 9.f), true, { 1., 1. }, { 0., true, 9. } },
	{ "alpha 128", handle(128, false, 9.f), true, { 1., 1. }, { 128. / 255., false, 9. } },
	{ "radius 0 (halo only)", handle(255, false, 0.f), true, { 1., 1. }, { 1., false, 0.01 } },
	{ "radius 7.9 (truncated)", handle(255, false, 7.9f), true, { 1., 1. }, { 1., false, 7. } },
	{ "radius 10000", handle(255, false, 10000.f), true, { 1., 1. }, { 1., false, 10000. } },
	{ "radius 5% (11.2 px)", handle(255, false, -5.f), true, { 1., 1. }, { 1., false, 11. } },
	{ "radius 5% zoomed out 2x (5.6 px)", handle(255, false, -5.f), true, { 2., 2. }, { 1., false, 6. } },
	{ "radius 5%, pixel scale 1 x 0.5", handle(255, false, -5.f), true, { 1., .5 }, { 1., false, 14. } },
	{ "radius 0.5% (at least 2 px)", handle(255, false, -.5f), true, { 1., 1. }, { 1., false, 2. } },
	{ "radius 1000% zoomed in (at most 100000 px)", handle(255, false, -1000.f), true, { 1e-3, 1e-3 }, { 1., false, 100000. } },
	{ "radius 5% without image (2 px)", handle(255, false, -5.f), false, { 1., 1. }, { 1., false, 2. } },
	{ "pixel scale 0 (taken as 1)", handle(255, false, -5.f), true, { 0., kNaN }, { 1., false, 11. } },
};

bool sameValue(double a, double b)
{
	return (std::isnan(a) && std::isnan(b)) || std::fabs(a - b) <= 1e-9;
}

bool same(const gmic_ofx::PointHandleStyle& a, const gmic_ofx::PointHandleStyle& b)
{
	return sameValue(a.opacity, b.opacity) && a.keepOpacityWhileDragged == b.keepOpacityWhileDragged &&
		sameValue(a.radius, b.radius);
}

void print(const char* what, const gmic_ofx::PointHandleStyle& s)
{
	std::printf("  %s: opacity %g%s radius %g\n", what, s.opacity, s.keepOpacityWhileDragged ? " (kept while dragged)" : "",
		s.radius);
}

// the style checks; returns the number of failures
int checkStyles()
{
	int failures = 0;
	for (const StyleCase& c : kStyles) {
		const std::optional<OfxRectD> image = c.hasImage ? std::optional<OfxRectD>(kImage) : std::nullopt;
		const gmic_ofx::PointHandleStyle s = gmic_ofx::pointHandleStyle(c.handle, image, c.pixelScale);
		if (!same(s, c.expected)) {
			std::printf("FAIL style: %s\n", c.what);
			print("expected", c.expected);
			print("got     ", s);
			++failures;
		}
	}
	return failures;
}

struct DragCase
{
	OfxPointD pen;
	bool hasImage;
	OfxPointD expected;
};

// G'MIC-Qt's drag keeps the value within -200%..300% of the image: x in -390..610, y in -180..320
const DragCase kDrags[] = {
	{ { 100., 50. }, true, { 100., 50. } },
	{ { 1000., -500. }, true, { 610., -180. } },
	{ { -1000., 500. }, true, { -390., 320. } },
	{ { 1000., -500. }, false, { 1000., -500. } },
};

int checkDrags()
{
	int failures = 0;
	for (const DragCase& c : kDrags) {
		const std::optional<OfxRectD> image = c.hasImage ? std::optional<OfxRectD>(kImage) : std::nullopt;
		const OfxPointD v = gmic_ofx::pointHandleDragValue(c.pen, image);
		if (!sameValue(v.x, c.expected.x) || !sameValue(v.y, c.expected.y)) {
			std::printf("FAIL drag to %g,%g%s: expected %g,%g, got %g,%g\n", c.pen.x, c.pen.y, c.hasImage ? "" : " (no image)",
				c.expected.x, c.expected.y, v.x, v.y);
			++failures;
		}
	}
	return failures;
}

} // namespace

int main()
{
	const std::vector<gmic_ofx::Filter> filters = gmic_ofx::gmic_parse_multi(kFilters);
	int failures = 0;
	for (const Expected& e : kExpected) {
		const gmic_ofx::EffectParameter* found = nullptr;
		for (const gmic_ofx::Filter& f : filters) {
			if (f.data.name.find(e.filter) == std::string::npos) continue;
			for (const gmic_ofx::EffectParameter& p : f.data.param) {
				if (p.paramType == "point" && p.name == e.name) found = &p;
			}
		}
		if (!found) {
			std::printf("FAIL %s / %s: no such point\n", e.filter, e.name);
			++failures;
		} else if (!same(found->pointHandle, e.handle)) {
			std::printf("FAIL %s / %s\n", e.filter, e.name);
			print("expected", e.handle);
			print("got     ", found->pointHandle);
			++failures;
		}
	}
	failures += checkStyles();
	failures += checkDrags();
	const int total = (int)(sizeof(kExpected) / sizeof(kExpected[0]) + sizeof(kStyles) / sizeof(kStyles[0]) +
		sizeof(kDrags) / sizeof(kDrags[0]));
	if (failures) {
		std::printf("point_args_test: %d of %d checks failed\n", failures, total);
	} else {
		std::printf("point_args_test: %d checks passed (colour, colormap, opacity, radius, malformed arguments, style, drag)\n", total);
	}
	std::fflush(stdout);
	return failures ? 1 : 0;
}
