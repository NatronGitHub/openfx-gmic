/*
 #
 #  File        : gmic_point_style.cpp
 #
 #  Description : How a point parameter's handle looks, as G'MIC-Qt's keypoint (see
 #                gmic_point_style.h)
 #
 #  Licenses    : CeCILL-C or CeCILL v2.0, as gmic_parser.cpp
 #
*/

#include "gmic_point_style.h"

#include <algorithm>
#include <cmath>

namespace gmic_ofx {

namespace {

// a screen pixel's canonical size, 1 if the host gives none that is usable
double screenPixel(double scale)
{
	return (std::isfinite(scale) && scale > 0.) ? scale : 1.;
}

// G'MIC-Qt's actualRadiusFromPreviewSize, with the image's size on the screen: a radius in pixels
// truncated, one in percent (negative) of the diagonal rounded, at least 2
double screenRadius(float radius, const std::optional<OfxRectD>& image, const OfxPointD& pixelScale)
{
	if (radius >= 0.f) {
		const double r = std::trunc(std::min(static_cast<double>(radius), kPointHandleMaxRadius));
		return (r > 0.) ? r : kPointHandleZeroRadius;
	}
	double diagonal = 0.;
	if (image) {
		diagonal = std::hypot((image->x2 - image->x1) / screenPixel(pixelScale.x), (image->y2 - image->y1) / screenPixel(pixelScale.y));
	}
	const double r = -static_cast<double>(radius) * diagonal / 100.;
	if (!(r < kPointHandleMaxRadius)) return kPointHandleMaxRadius;
	return std::max(2., std::round(r));
}

} // namespace

PointHandleStyle pointHandleStyle(const PointHandle& h, const std::optional<OfxRectD>& image, const OfxPointD& pixelScale)
{
	PointHandleStyle s;
	// (the parser stores 0..255 already: this guards a PointHandle made by hand)
	s.opacity = std::clamp(h.alpha, 0, 255) / 255.;
	s.keepOpacityWhileDragged = h.keepOpacityWhileDragged;
	s.radius = screenRadius(h.radius, image, pixelScale);
	return s;
}

OfxPointD pointHandleDragValue(const OfxPointD& p, const std::optional<OfxRectD>& image)
{
	if (!image) return p;
	const double w = image->x2 - image->x1, h = image->y2 - image->y1;
	return { std::clamp(p.x, image->x1 - 2. * w, image->x2 + 2. * w), std::clamp(p.y, image->y1 - 2. * h, image->y2 + 2. * h) };
}

} // namespace gmic_ofx
