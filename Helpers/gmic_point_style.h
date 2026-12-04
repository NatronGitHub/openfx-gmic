/*
 #
 #  File        : gmic_point_style.h
 #
 #  Description : How a point parameter's handle looks on the host's viewer, as G'MIC-Qt draws
 #                and picks its keypoint (GreycLab/gmic-qt: PreviewWidget::paintKeypoints,
 #                keypointUnderMouse, KeypointList::Keypoint::actualRadiusFromPreviewSize), and
 #                the value its drag gives (PreviewWidget::pointInWidgetToKeypointPosition).
 #                Pure computation, for GMICPointsInteract (gmic_ofx.cpp) and its test
 #                (.github/workflows/point_args_test.cpp).
 #
 #  Licenses    : CeCILL-C or CeCILL v2.0, as gmic_parser.cpp
 #
*/

#ifndef GMIC_POINT_STYLE_H
#define GMIC_POINT_STYLE_H

#include <optional>

#include "ofxCore.h" // OfxPointD, OfxRectD
#include "gmic_parameter.h" // PointHandle

namespace gmic_ofx {

// G'MIC-Qt's largest keypoint radius, in screen pixels (MaxRadius in actualRadiusFromPreviewSize)
inline constexpr double kPointHandleMaxRadius = 100000.;

// The radius given for G'MIC-Qt's radius 0 (a handle that is only its halo): positive, since
// SupportExt's PointsInteract draws a point without a positive radius at its own size
inline constexpr double kPointHandleZeroRadius = 0.01;

struct PointHandleStyle
{
	double opacity = 1.; // 0..1
	bool keepOpacityWhileDragged = false;
	double radius = 0.; // in screen pixels, in (0, kPointHandleMaxRadius]
};

// The style of the handle h, over the image that the filter gets (Source's region of definition,
// else the project's frame; none if unknown), on a viewer where a screen pixel is pixelScale
// canonical units (kOfxInteractPropPixelScale). A radius in percent is of the image's diagonal on
// the screen (2 pixels at least, as G'MIC-Qt's on an empty preview without image). (A point outside
// the image is drawn at its nearest point of the image by SupportExt: PointsInteractStyle::drawInside.)
[[nodiscard]] PointHandleStyle pointHandleStyle(const PointHandle& h, const std::optional<OfxRectD>& image,
	const OfxPointD& pixelScale);

// The value that a drag to p gives: p, within -200%..300% of the image in x and y, as G'MIC-Qt's;
// p if the image is unknown
[[nodiscard]] OfxPointD pointHandleDragValue(const OfxPointD& p, const std::optional<OfxRectD>& image);

} // namespace gmic_ofx

#endif
