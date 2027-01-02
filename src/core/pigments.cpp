#include "core/pigments.h"

#include <pxr/base/work/loops.h>

#include <algorithm>
#include <cmath>
#include <limits>

using namespace pxr;

namespace usdcc_npr {

namespace {

// The corners of the grid along each side.
constexpr int kCorners = 17;
// There may be e to the power of this as much of one pigment as of another, and how finely that is divided for two of them and
// for three. A little black changes white as much as a lot of white changes black, so it has to be a power.
constexpr float kMostOfOne = 7.0f;
constexpr int kStepsOfTwo = 40, kStepsOfThree = 14;
// How much more it matters that a mix is as light as the color than that it has the same hue.
constexpr float kLightness = 2.5f;
// No pigment is quite black or quite white.
constexpr float kLeast = 0.004f, kMost = 0.985f;

// How much a layer of paint absorbs against how much it scatters, after Kubelka and Munk. That is what adds up in a mix.
float absorbed(float color)
{
    const float c = std::clamp(color, kLeast, kMost);
    return (1.0f - c) * (1.0f - c) / (2.0f * c);
}

float colorOf(float absorbs) { return 1.0f + absorbs - std::sqrt(absorbs * absorbs + 2.0f * absorbs); }

// Where a color is for the eye, nearly: its lightness, and how red and how blue it is.
GfVec3f seenAs(const GfVec3f& color)
{
    GfVec3f root;
    for (int k = 0; k < 3; ++k)
        root[k] = std::cbrt(std::max(color[k], 0.0f));
    const float light = 0.3f * root[0] + 0.59f * root[1] + 0.11f * root[2];
    return GfVec3f(std::sqrt(kLightness) * light, root[0] - light, root[2] - light);
}

}  // namespace

GfVec3f mixPaint(const std::vector<GfVec3f>& pigments, const std::vector<float>& parts)
{
    GfVec3f sum(0.0f);
    for (size_t i = 0; i < pigments.size() && i < parts.size(); ++i)
        for (int k = 0; k < 3; ++k)
            sum[k] += parts[i] * absorbed(pigments[i][k]);
    return GfVec3f(colorOf(sum[0]), colorOf(sum[1]), colorOf(sum[2]));
}

Pigments::Pigments(const std::vector<GfVec3f>& pigments)
{
    std::vector<GfVec3f> mixes = pigments;
    const auto muchAt = [](int step, int steps) { return std::exp(kMostOfOne * (2.0f * float(step) / float(steps) - 1.0f)); };
    for (size_t a = 0; a < pigments.size(); ++a)
        for (size_t b = a + 1; b < pigments.size(); ++b)
        {
            for (int i = 0; i <= kStepsOfTwo; ++i)
            {
                const float much = muchAt(i, kStepsOfTwo);
                mixes.push_back(mixPaint({pigments[a], pigments[b]}, {1.0f / (1.0f + much), much / (1.0f + much)}));
            }
            for (size_t c = b + 1; c < pigments.size(); ++c)
                for (int i = 0; i <= kStepsOfThree; ++i)
                    for (int j = 0; j <= kStepsOfThree; ++j)
                    {
                        const float second = muchAt(i, kStepsOfThree), third = muchAt(j, kStepsOfThree), all = 1.0f + second + third;
                        mixes.push_back(
                            mixPaint({pigments[a], pigments[b], pigments[c]}, {1.0f / all, second / all, third / all}));
                    }
        }
    std::vector<GfVec3f> seen;
    for (const GfVec3f& mix : mixes)
        seen.push_back(seenAs(mix));
    _mixes.assign(size_t(kCorners) * kCorners * kCorners, GfVec3f(0.0f));
    if (mixes.empty())
        return;
    // The corners are even for the eye, or dark colors would share a few.
    const auto at = [](size_t i) {
        const float root = float(i) / float(kCorners - 1);
        return root * root * root;
    };
    WorkParallelForN(_mixes.size(), [&](size_t begin, size_t end) {
        for (size_t i = begin; i < end; ++i)
        {
            const GfVec3f wanted = seenAs(GfVec3f(at(i % kCorners), at(i / kCorners % kCorners), at(i / kCorners / kCorners)));
            size_t best = 0;
            float least = std::numeric_limits<float>::max();
            for (size_t k = 0; k < seen.size(); ++k)
                if (const float off = (seen[k] - wanted).GetLengthSq(); off < least)
                {
                    least = off;
                    best = k;
                }
            _mixes[i] = mixes[best];
        }
    });
}

GfVec3f Pigments::nearest(const GfVec3f& color) const
{
    int low[3];
    float part[3];
    for (int k = 0; k < 3; ++k)
    {
        const float at = std::cbrt(std::clamp(color[k], 0.0f, 1.0f)) * float(kCorners - 1);
        low[k] = std::min(int(at), kCorners - 2);
        part[k] = at - float(low[k]);
    }
    GfVec3f sum(0.0f);
    for (int corner = 0; corner < 8; ++corner)
    {
        float weight = 1.0f;
        int place = 0;
        for (int k = 2; k >= 0; --k)
        {
            const int side = corner >> k & 1;
            weight *= side ? part[k] : 1.0f - part[k];
            place = place * kCorners + low[k] + side;
        }
        sum += _mixes[size_t(place)] * weight;
    }
    return sum;
}

}  // namespace usdcc_npr
