#include "core/paint.h"

#include "core/noise.h"

#include <algorithm>
#include <cmath>

using namespace pxr;

namespace usdcc_npr {

namespace {

// A hair is at least this wide, in pixels of the reference, and a brush has no more of them than this: a wide one
// has wide streaks.
constexpr double kHairWidth = 2.6;
constexpr int kFewestHairs = 4, kMostHairs = 14;
// How gradually paint begins to touch the ground, as a part of its roughness.
constexpr double kSoft = 0.3;
// How much of a stroke's paint stands along its borders.
constexpr double kRidge = 0.55;
// Of a palette knife: how high the paint stands at the side that it pushes it to, at the other one, and where it is lifted,
// and how wide these ridges are as parts of its width.
constexpr double kPushed = 0.7, kOtherSide = 0.12, kLifted = 0.8, kRidgeWidth = 0.05;
// A stroke of this width stands as high as its paint is thick.
constexpr double kReliefWidth = 22.0;

// What a knife leaves: an even layer with long scratches, and what it pushes aside.
Dab knifeAt(const Oil& oil, const BrushPlace& place, const Height& ground, double coverage)
{
    const double usual = std::max(place.usual, 1e-3), half = std::max(place.half, 1e-3);
    const double across = std::clamp(place.side / half, -1.0, 1.0), along = std::max(place.along, 0.0);
    const double left = std::max(place.length - along, 0.0);
    const double side = unitOf(place.key, 5u, 11u) < 0.5 ? -across : across;
    const double scratch = flatNoise(7.0 * across + 11.0, along / (5.0 * usual), place.key + 7u) - 0.5;
    double thick = 0.8 + 0.5 * double(oil.bristles) * scratch;
    // It is laid on thickly and scraped thin.
    thick *= 1.0 - double(oil.runOut) * along / std::max(place.length, 1e-3);
    thick *= double(oil.load);
    const double touched = touchedPart(ground, 1.0 - 1.6 * thick, kSoft);
    const auto ridge = [](double off, double wide) { return std::exp(-(off / wide) * (off / wide)); };
    const double edges = kPushed * ridge(1.0 - 1.5 * kRidgeWidth - side, kRidgeWidth) +
                         kOtherSide * ridge(1.0 - 1.5 * kRidgeWidth + side, kRidgeWidth) +
                         kLifted * ridge(left - 1.5 * kRidgeWidth * usual, kRidgeWidth * usual);

    Dab dab;
    dab.thick = std::max((thick + double(oil.load) * std::min(edges, 1.4)) * touched * coverage, 0.0);
    dab.cover = 1.0 - std::exp(-6.0 * dab.thick);
    // The second color lies in broad bands beside the first.
    const double second = flatNoise(1.6 * across + 5.0, along / (7.0 * usual), place.key + 4u);
    dab.mix = std::clamp(double(oil.mix) * ease(std::clamp((second - 0.4) / 0.25, 0.0, 1.0)), 0.0, 1.0);
    dab.tint = 0.5 * double(oil.bristles) * scratch;
    return dab;
}

}  // namespace

GfVec3f litPaint(const GfVec3f& color, float light)
{
    const GfVec3f cool(0.72f, 0.86f, 1.38f), warm(1.07f, 1.0f, 0.86f);
    const float much = 0.06f + 0.87f * std::pow(light, 1.7f), warmth = std::min(1.3f * light, 1.0f);
    GfVec3f lit;
    for (int k = 0; k < 3; ++k)
        lit[k] = std::clamp(std::max(color[k], 0.015f) * much * (cool[k] + (warm[k] - cool[k]) * warmth) +
                                0.01f * (1.0f - light) * cool[k],
                            0.0f, 1.0f);
    return lit;
}

Dab oilAt(const Oil& oil, const BrushPlace& place, const Height& ground, double coverage)
{
    if (oil.isKnife)
        return knifeAt(oil, place, ground, coverage);
    const double usual = std::max(place.usual, 1e-3), half = std::max(place.half, 1e-3);
    const double across = std::clamp(place.side / half, -1.0, 1.0), along = std::max(place.along, 0.0);
    const double bristles = double(oil.bristles);

    // The two hairs next to the place. Each holds its own paint, and gives out at a place that is known before the
    // stroke begins, since its length is.
    const int hairs = std::clamp(int(usual / (kHairWidth * place.scale)), kFewestHairs, kMostHairs);
    const double at = (0.5 * across + 0.5) * hairs - 0.5, first = std::floor(at), part = ease(at - first);
    double thick = 0.0, tint = 0.0, mix = 0.0;
    for (int j = 0; j < 2; ++j)
    {
        const uint32_t hair = uint32_t(std::clamp(int(first) + j, 0, hairs - 1));
        const double weight = j == 0 ? 1.0 - part : part;
        double held = 1.0 + 1.2 * bristles * (unitOf(hair, 1, place.key) - 0.5);
        if (oil.runOut > 0.0f)
        {
            const double reach = place.length * (0.35 + 1.3 * unitOf(hair, 2, place.key)) / double(oil.runOut);
            held *= std::pow(std::max(1.0 - along / std::max(reach, 1e-3), 0.0), 0.6);
        }
        held *= 1.0 + bristles * (flatNoise(along / (2.5 * usual) + 1.7 * hair, 0.5, place.key + 3u) - 0.5);
        thick += weight * held;
        tint += weight * (2.0 * unitOf(hair, 3, place.key) - 1.0);
        const double second = flatNoise(0.45 * hair, along / (4.5 * usual), place.key + 4u);
        mix += weight * ease(std::clamp((second - 0.45) / 0.2, 0.0, 1.0));
    }
    // More in the middle than at the sides, and more where the brush is set down.
    thick *= double(oil.load) * (1.0 - 0.3 * across * across) * (1.0 + 0.7 * std::exp(-along / (0.6 * usual)));
    // Thin paint stays on what stands up, and leaves the hollows of the ground open.
    const double touched = touchedPart(ground, 1.0 - 1.25 * thick, kSoft);
    // What the brush pushes aside stands as a ridge along both of its borders.
    const double fromBorder = (std::abs(across) - 0.86) / 0.09;
    const double ridge = kRidge * double(oil.load) * std::min(2.0 * thick, 1.0) * std::exp(-fromBorder * fromBorder);

    Dab dab;
    dab.thick = std::max((thick + ridge) * touched * coverage, 0.0);
    dab.cover = 1.0 - std::exp(-4.0 * dab.thick);
    dab.mix = std::clamp(double(oil.mix) * mix, 0.0, 1.0);
    dab.tint = bristles * tint;
    return dab;
}

GfVec3f oilColor(const GfVec3f& mixColor, const GfVec3f& color, const Dab& dab)
{
    const GfVec3f mixed = color + (mixColor - color) * float(dab.mix);
    const float light = float(1.0 + 0.2 * dab.tint);
    return GfVec3f(std::max(mixed[0] * light, 0.0f), std::max(mixed[1] * light, 0.0f),
                   std::max(mixed[2] * light, 0.0f));
}

GfVec3f oilTone(const Oil& oil, const GfVec3f& mixColor, const GfVec3f& color)
{
    // About this much of a stroke is in the second color's streaks.
    return color + (mixColor - color) * (0.4f * std::clamp(oil.mix, 0.0f, 1.0f));
}

double reliefOf(const Oil& oil, double thick, double usual)
{
    return double(oil.relief) * thick * usual / kReliefWidth;
}

}  // namespace usdcc_npr
