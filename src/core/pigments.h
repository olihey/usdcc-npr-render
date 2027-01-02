// Colors that are mixed from a few pigments, as on a palette. Paint of two colors is darker than light of both, and
// yellow with black is olive.
#pragma once

#include <pxr/pxr.h>
#include <pxr/base/gf/vec3f.h>

#include <vector>

namespace usdcc_npr {

// What comes out of pigments that are mixed, each with its part. The parts add up to 1. All colors are linear.
pxr::GfVec3f mixPaint(const std::vector<pxr::GfVec3f>& pigments, const std::vector<float>& parts);

// Finds the mix of no more than three of some pigments that is most like a color. Colors that are alike have mixes that are
// alike, so nothing jumps as the light changes.
class Pigments
{
public:
    explicit Pigments(const std::vector<pxr::GfVec3f>& pigments);

    pxr::GfVec3f nearest(const pxr::GfVec3f& color) const;

private:
    std::vector<pxr::GfVec3f> _mixes;  // for the corners of a grid of colors
};

}  // namespace usdcc_npr
