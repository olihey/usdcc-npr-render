#include "core/surfaceMarks.h"

#include "core/dotPattern.h"
#include "core/noise.h"
#include "core/paint.h"
#include "core/pigments.h"
#include "core/scene.h"
#include "core/surfaceTone.h"
#include "core/volumeMarks.h"

#include <pxr/base/gf/matrix3d.h>
#include <pxr/base/work/loops.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <tuple>
#include <utility>
#include <vector>

using namespace pxr;

namespace usdcc_npr {

namespace {

// Lengths are pixels in a picture as high as StyleSettings::referenceHeight.

// How wide a line is without a style, as a part of the spacing: a bit of paper is left in the darkest place.
constexpr float kUsualWidth = 0.86f;
// The same for each of two layers.
constexpr float kUsualCrossedWidth = 0.7f;
// Lines go by the light over so much of their length to each side, and points are so far apart.
constexpr double kSoft = 4.0, kEvery = 2.0;
// Marks that are thinner or shorter are left out.
constexpr double kThinnest = 0.2, kShortest = 4.0;
// The same for one that ends on a surface at both ends, in units of the spacing: where it gets light, a line would go to
// pieces.
constexpr double kShortestLoose = 2.5;
// Lines of hatching are so much closer to each other where it is darkest, as many fine strokes look better than few wide
// ones, and this is how wide they are there.
constexpr double kHatchApart = 0.62;
constexpr float kUsualHatchWidth = 0.46f, kUsualCrossedHatchWidth = 0.36f;
// A stroke is about so many times the spacing long, and up to a half more or less by its line and its distance.
constexpr double kStrokeLength = 9.0;
// The cosine of the angle of an edge that no stroke goes over, or its tone would be the mean of two walls.
constexpr float kStrokeTurn = 0.75f;
// The room between two strokes of a line, and the way on which one gets thin at each end, as parts of its length.
constexpr double kStrokeGap = 0.05, kStrokeThin = 0.17;
// Where it is lighter there are fewer strokes, by this power of the tone, and those are thinner by the rest.
constexpr float kFewer = 0.6f;
// The cosine of the angle between the axis and the way that a surface looks, from which strokes of the next axis take over
// and up to which they have. The planes of the axis make rings there, and strokes on those look like a target. Engraved
// lines keep them: as rings they show the form, and a disc of straight lines among them does not.
constexpr float kRingFrom = 0.915f, kRingTo = 0.97f;
// The tone where the first lines begin, and those of the second layer, and how wide these get.
constexpr float kFirstTone = 0.06f, kCrossTone = 0.55f, kCrossWidth = 0.9f;
// While a line of every two gets less room than the spacing, from this part of the way to half of it to that one it
// fades out.
constexpr float kFadeFrom = 0.35f, kFadeTo = 0.95f;
// The cosine of the flattest angle at which a surface is seen, for how far apart lines are on it.
constexpr double kFlattest = 0.02;
// Dots are half as far apart as lines where it is darkest, or they would be too coarse to show a form. This is the least
// distance of two of them as a part of the spacing, and most are a bit farther from the next one.
constexpr double kDotsApart = 0.43;
// How wide a dot is there without a style. Some touch then.
constexpr float kUsualDotWidth = 0.5f;
// The least of their widths, where the tone is lightest, and how much two of one tone differ.
constexpr float kLeastDot = 0.6f, kDotVariety = 0.12f;
// A dot grows to its whole width while others come so much closer to it than when it came.
constexpr float kDotGrows = 1.15f;
// More lines between two pixels than this are a jump and no surface.
constexpr double kMostLines = 32.0;
// How much more the numbers of a curved surface may change from a pixel to the next than they do at those.
constexpr double kJump = 4.0;
// All marks are under all areas of smoke, whose orders begin at 0.
constexpr int kOrder = -1;
// Paint is under them: a flat ground of a few tones, and then brushes, each half as wide as the one before. The spacing is
// the width of the smallest.
constexpr int kGroundTones = 4, kBrushes = 3;
constexpr int kBrushOrder = kOrder - kBrushes, kGroundOrder = kBrushOrder - int(kMostMarkColors);
static_assert(kGroundTones <= int(kMostMarkColors));
constexpr float kBrushSizes[kBrushes] = {4.0f, 2.0f, 1.0f};
// Touches are all about as large, and lie over each other three times. A knife is wider than a brush.
constexpr float kTouchSizes[kBrushes] = {1.3f, 1.1f, 1.0f}, kKnifeSizes[kBrushes] = {5.0f, 2.6f, 1.3f};
// The distance of two strokes as a part of the width of their brush, as for dots. How often as long as it is wide a stroke
// is, and how much of that, of its width, of its way in radians and of its tone are by chance.
constexpr double kStrokesApart = 0.62, kTouchesApart = 0.8;
constexpr float kBrushLength = 3.6f, kLengthVariety = 0.45f, kWidthVariety = 0.25f, kWayVariety = 0.35f, kToneVariety = 0.09f;
constexpr float kTouchLength = 1.5f, kTouchWayVariety = 0.8f, kKnifeLength = 2.1f, kKnifeWayVariety = 0.55f, kKnifeToneVariety = 0.24f;
// The colors that touches have in place of one, as parts of its light, and how much of that there is. They add up to just
// that color, so all of them together look like it from further away: a warm, a cool, a rosy and a green one.
constexpr int kTouchHues = 4;
constexpr float kTouchColors[kTouchHues][3] = {{0.5f, 0.22f, -0.75f}, {-0.5f, -0.3f, 0.75f}, {0.6f, -0.42f, 0.12f}, {-0.6f, 0.5f, -0.12f}};
constexpr float kTouchPure = 0.8f;
// How far out from the middle of what is finished each brush still works where a picture is left unfinished: from the first
// number on less and less, and not beyond the second. The ground ends where the widest brush still covers it.
constexpr float kFinished[kBrushes][2] = {{0.98f, 1.12f}, {0.82f, 0.97f}, {0.6f, 0.8f}};
constexpr float kGroundFinished = 0.9f, kEdgeTorn = 0.4f;
// A smaller brush works where the tone below it changes by so much, as far from an end as so many times its width, and at so
// many other places by chance: all for the usual detail.
constexpr float kBrushTone[kBrushes] = {0.0f, 0.06f, 0.16f}, kBrushEnd[kBrushes] = {0.0f, 1.6f, 1.3f};
constexpr float kBrushChance[kBrushes] = {1.0f, 0.25f, 0.04f};
// A stroke ends where the tone is so much off the one it began with, or where an edge is this sharp, by its cosine.
constexpr float kStrokeTone = 0.16f, kStrokeEdge = 0.8f;
// Or where the color of a texture is so much off. As much as one of them calls for smaller brushes as the other does.
constexpr float kStrokeColor = 0.16f;
// How wide the part of a texture is that a brush mixes its color from, as a part of its own width, and how wide the place
// is that the ground has one color of, as a part of the spacing. Below strokes little of it is seen.
constexpr float kColorWidth = 0.5f, kGroundColor = 0.8f, kGroundBelow = 3.0f;
// How much more of a surface than from the front that counts from, below strokes. All of it would be a thin rim of a mixed color.
constexpr double kGroundTurned = 4.0;
// Of paint with its own colors from shadow to light: how much lighter or darker a stroke may be than its color, and how much
// of the next one is in it.
constexpr float kPaletteVariety = 0.12f, kPaletteMix = 0.3f;
// Strokes do not come and go at once. One grows while there gets to be this much more room than it needs, and while what calls
// for its brush gets from this much less to as much more than it takes.
constexpr float kStrokeGrows = 1.3f, kCallGrows = 0.6f;
// How far from a border the middle of a wide stroke has to be, as parts of its width: where it starts to grow, and where it is whole.
constexpr float kRoomFrom = 0.42f, kRoomTo = 0.8f;
// The smallest brush goes along a border and not the way of the surface as far from it as the first number, in parts of its
// width, and from the second on it does not. That needs a border on one side only, not one on both: the slope of the distance. A
// stroke grows while it is off from where it changes between the two by this much.
constexpr float kAlongBorder = 1.0f, kOffBorder = 2.6f, kLeastSlope = 0.4f, kMostSlope = 0.8f, kHoldGrows = 0.35f;
// From this cosine of the angle between two pixels beside each other on there is an edge.
constexpr float kPaintEdge = 0.85f;
// The widest stroke of the ground, in pixels of a setting.
constexpr float kGroundBrush = 24.0f;
// Below strokes its shapes are found on the means of so many pixels along each side.
constexpr int kGroundStep = 2;
// How far its light is smoothed, where that changes it by less than the other number. A large place can have just the light
// where one tone ends and the next begins, and noise would make spots of it. What is thin keeps its own light.
constexpr double kGroundSoft = 5.0;
constexpr float kGroundNoise = 0.06f;
// The most pixels that marks are looked for on, as a file of a large picture asks for many.
constexpr double kMostPixels = 24e6;
// A preview looks for paint on so many pixels for each one of the picture, along each side.
constexpr double kPreviewFineness = 0.5;
// A rough picture has so many of the brushes, the widest ones. With one alone, what is on a texture is not recognized.
constexpr int kRoughBrushes = 2;
// Of what is filled, as parts of the setting for the spacing: the widest stroke, and the side of a square that is as large
// as the smallest area or hole. Its thinnest stroke, and how far its tone is smoothed, in pixels of a setting.
constexpr float kFillBrush = 2.5f;
constexpr double kFillLeast = 1.2;
constexpr float kFillEdge = 1.5f;
// By how much two strokes overlap, as a part of the widest one. A medium other than ink is thin at its sides.
constexpr float kFillOverlap = 0.1f, kSoftOverlap = 0.35f;
constexpr double kFillSoft = 6.0;
// How far from there a tone is for the pixels beside it to be on the same side.
constexpr float kFillSure = 0.1f;
// Tones are found for the pixels of a grid and guessed between them. Paint begins with a coarser one, as long as the tones
// around a pixel are no more apart than this.
constexpr int kFine = 2, kCoarse = 4;
constexpr float kEven = 0.01f;
// How often as long as it is wide a line beside a filled area has to be.
constexpr double kBlot = 2.0;
// Pixels from its end to where the slope of something tells how it lies.
constexpr float kInside = 12.0f;
// Farther from any gap than one is wide.
constexpr float kNoGap = 1e6f;
// Between two points of its border, and how much of the tone below it has lines that get wider towards it.
constexpr float kFillSpacing = 1.5f, kFeather = 0.3f, kStrokeFeather = 0.25f;

// How an instance is engraved. Lengths are pixels of the finer picture.
struct Look
{
    int style = -1;
    float spacing = 0.0f, width = 0.0f;
    bool isOfLight = false, isOfDots = false, isOfStrokes = false, isCrossed = false;
    // Lines have a layer for each axis: the first ones, and crossed ones. Strokes have one more, as the next axis takes
    // over from another.
    int layers = 0;
    GfVec3d axes[3], axesInWorld[3];
    // For lines that follow the curvature, and for those that cross them: three for each triangle, in place of the distance
    // along an axis, and what they are multiplied by. Strokes are cut out of each by the numbers of the other.
    bool isCurved = false;
    std::shared_ptr<const CurvatureNumbers> numbers[2];
    double numberScale[2] = {1.0, 1.0};
    bool hasRest = false;  // whether marks go by where the mesh is at rest, and not by where it is
    GfMatrix4d toOwn;   // from the mesh's space to the object's own axes, in the scene's unit
    GfMatrix4d toView;  // from there
    GfMatrix4d toWorld, fromWorld;
    double least = 0.0;  // of the distance between places that rounding does not make
    float filledFrom = 2.0f;  // the tone from which on all is ink. Above 1 for none
    bool isFilled() const { return filledFrom <= 1.0f; }
    // Paint has a style for each of its brushes, and a color in place of that of its material if its style says one.
    bool isOfPaint = false;
    // Of cut paper: how many sheets each piece has, and the numbers of its edges in pixels of the picture that is drawn.
    bool isOfPaper = false;
    int sheets = 0;
    float shadow = 0.0f, curl = 0.0f;
    bool isInColor() const { return isOfPaint || isOfPaper; }
    int brushes[kBrushes] = {-1, -1, -1};
    bool hasStrokes = false, hasGround = false, hasMixColor = false;
    std::optional<GfVec3f> pigment;
    int palette = -1;  // the colors from shadow to light that it has in place of any other, by their number
    int pigments = -1;  // what its colors are mixed from, by their number
    PaintBrush brush = PaintBrush::kStrokes;
    float variety = 1.0f;
    const float* sizes() const
    {
        return brush == PaintBrush::kTouches ? kTouchSizes : brush == PaintBrush::kKnife ? kKnifeSizes : kBrushSizes;
    }
    float detail = 0.0f, material = 1.0f;
    // Whether the tone is wanted for all of it, and not only beside lines.
    bool needsTone() const { return isFilled() || isInColor(); }
    bool isAcross = false;  // whether the first two axes, and the numbers that go with them, have changed places
    // How far something filled behind it stays away from its end: half of its outline, and the paper beside that.
    float gap = 0.0f;
    // How far what is filled goes on under its outline, or one that wobbles would leave a hair of paper between them.
    float under = 0.0f;
};

// What a pixel sees, as far as neighbours are compared: how far away it is, and how much more that gets from there to
// the next pixel on the same plane.
struct Slope
{
    float z = 0.0f, x = 0.0f, y = 0.0f;
};

// The same for where that is at rest.
struct Rest
{
    GfVec3f place{0.0f};  // in the object's own axes
    float step = 0.0f;    // how much farther it is to the next pixel on the same triangle, or less. Below 0 without one
};

// How the triangle that a pixel sees goes over into where it is at rest. Both are in the object's own axes.
class ToRest
{
public:
    // A direction that is not along the triangle, such as one along the round shape that it stands for, is turned with it.
    ToRest(const GfVec3d now[3], const GfVec3d rest[3])
        : _a(now[0]), _u(now[1] - now[0]), _v(now[2] - now[0]), _normal(GfCross(_u, _v)), _restA(rest[0]),
          _restU(rest[1] - rest[0]), _restV(rest[2] - rest[0]), _restNormal(GfCross(_restU, _restV))
    {
        const double area = _normal.GetLengthSq(), restArea = _restNormal.GetLengthSq();
        _perArea = area > 0.0 ? 1.0 / area : 0.0;
        // As much longer as the triangle is larger along each side.
        _up = restArea > 0.0 ? _restNormal * (std::pow(_perArea, 0.75) / std::pow(restArea, 0.25)) : GfVec3d(0.0);
    }
    GfVec3d place(const GfVec3d& own) const { return _restA + direction(own - _a); }
    GfVec3d direction(const GfVec3d& way) const
    {
        return _restU * (GfDot(GfCross(way, _v), _normal) * _perArea) +
               _restV * (GfDot(GfCross(_u, way), _normal) * _perArea) + _up * GfDot(way, _normal);
    }
    GfVec3d flat() const { return _restNormal.GetNormalized(); }

private:
    GfVec3d _a, _u, _v, _normal, _restA, _restU, _restV, _restNormal, _up;
    double _perArea = 0.0;
};

// The same for the lines.
struct Corner
{
    int instance = -1;
    GfVec3d own{0.0}, rest{0.0};  // where it is in the object's own axes, now and at rest
    double number[2] = {0.0, 0.0};  // along the axis of each layer: a line is where it is a multiple of the step
    float change[2] = {0.0f, 0.0f};  // of that for each pixel
    double period = 0.0;  // if this is not 0, numbers that are so far apart are one. A power of two
    float first = 0.0f, second = 0.0f;  // how much of the lines here is of this axis: of all of them, and of crossed ones
};

// Where a line goes over the way from one pixel to a neighbour.
struct Crossing
{
    uint64_t edge = 0;
    double number = 0.0;
    GfVec2f p{0.0f};
    float part = 0.0f;  // of the way, from the left or the lower pixel
    float dark = 0.0f, soft = 0.0f, depth = 1.0f;  // how dark it is there, and that for a stretch of the line
    float room = 0.0f;  // how much of the picture the line has for itself. 0 where it is not there
    int rank = 0;       // the largest power of two that its number is a multiple of, and which one suits the place
    float fits = 0.0f;
    float first = 0.0f, second = 0.0f;  // as for a corner
    GfVec3f own{0.0f}, rest{0.0f};
    int face = -1;
};

// The two crossings of a square of four pixels that a line goes through follow each other.
using Crossings = std::vector<Crossing>;

// One that goes around has its first crossing again at its end.
struct Line
{
    std::vector<Crossing*> on;
    bool isRing = false;
    int layer = 0;
};

// A dot of the pattern on a surface, in the pixel that sees its middle.
struct Spot
{
    size_t pixel;
    int instance;
    uint32_t sheet, id;
    GfVec2f p;
    GfVec3d own, rest;
    float room;  // how much farther apart dots may be here, for this one to be there, than they are in the darkest place
};

// How many times a number is even.
int evenness(int64_t number)
{
    if (number == 0)
        return 1 << 20;
    int times = 0;
    for (; number % 2 == 0; number /= 2)
        ++times;
    return times;
}

// For each crossing the one of another square at the same place on the same line, or -1.
std::vector<int> partnersOf(const Crossings& crossings)
{
    size_t size = 16;
    while (size < 3 * crossings.size())
        size *= 2;
    std::vector<int> table(size, -1), partners(crossings.size(), -1);
    for (size_t i = 0; i < crossings.size(); ++i)
    {
        const Crossing& one = crossings[i];
        uint64_t hash = one.edge * 0x9e3779b97f4a7c15ull ^ std::hash<double>()(one.number) * 0xc2b2ae3d27d4eb4full;
        hash ^= hash >> 29;
        for (size_t at = size_t(hash) & (size - 1);; at = (at + 1) & (size - 1))
        {
            if (table[at] < 0)
            {
                table[at] = int(i);
                break;
            }
            const Crossing& other = crossings[size_t(table[at])];
            if (other.edge != one.edge || other.number != one.number)
                continue;
            // The two squares beside an edge are all that know it.
            partners[i] = table[at];
            partners[size_t(table[at])] = int(i);
            break;
        }
    }
    return partners;
}

class Marker
{
public:
    Marker(const Scene& scene, const Frame& frame, double fineness, const std::vector<int>& styleBases, StyleTable* styles)
        : _scene(scene), _frame(frame), _styleBases(styleBases), _styles(*styles)
    {
        const double pixels = double(frame.window.GetWidth()) * double(frame.window.GetHeight());
        if (fineness != 1.0 && pixels > 0.0)
            fineness = std::min(fineness, std::max(std::sqrt(kMostPixels / pixels), 1.0));
        _fine = frame;
        if (fineness != 1.0)
        {
            // The whole window, with sides of whole pixels.
            _origin = GfVec2d(frame.window.GetMinX(), frame.window.GetMinY());
            const int width = std::max(int(std::lround(frame.window.GetWidth() * fineness)), 1);
            const int height = std::max(int(std::lround(frame.window.GetHeight() * fineness)), 1);
            _finer = GfVec2d(double(width) / frame.window.GetWidth(), double(height) / frame.window.GetHeight());
            _fine.width = width;
            _fine.height = height;
            _fine.window = GfRect2i(GfVec2i(0), width, height);
        }
        _scale = styles->scale() * _finer[1];
    }

    bool run(const std::function<bool()>& cancelled, Strokes* strokes, size_t* count, std::vector<SeenSurface>* seen, CutPaper* paper,
             bool wantsShapes)
    {
        const std::vector<char> wanted = _findLooks();
        if (_looks.empty() || _fine.width <= 0 || _fine.height <= 0 || _fine.window.IsEmpty())
            return true;
        if (!_findNumbers(cancelled))
            return false;
        // Marks go on beyond the picture, so that they do not end beside its border. A stroke is as dark as the mean of
        // what is seen of it, and with half of one more that is nearly the same in a part of the picture.
        _margin = int(std::ceil(_widest + 2.0 * kSoft * _scale + _beyond + double(_widestGap))) + 2;
        _fine.width += 2 * _margin;
        _fine.height += 2 * _margin;
        _fine.window.Translate(GfVec2i(_margin));
        if (!findSurfaces(_scene, _fine, wanted, cancelled, &_tone))
            return false;
        _readCamera();
        _slopes.assign(_tone.places.size(), {});
        if (!_forRows(_tone.height, cancelled, [&](int y) {
                for (int x = 0; x < _tone.width; ++x)
                    if (_lookOf(x, y))
                        _slopes[_indexOf(x, y)] = _slopeAt(x, y);
            }))
            return false;
        const bool hasRest = std::any_of(_looks.begin(), _looks.end(), [](const auto& look) { return look.second.hasRest; });
        if (hasRest)
            _rests.assign(_tone.places.size(), {GfVec3f(0.0f), -1.0f});
        if (hasRest && !_forRows(_tone.height, cancelled, [&](int y) {
                for (int x = 0; x < _tone.width; ++x)
                    if (const Look* const look = _lookOf(x, y); look && look->hasRest)
                        _rests[_indexOf(x, y)] = _restAt(x, y, *look);
            }))
            return false;

        const size_t before = strokes->strokes.size();
        for (const auto& [instance, look] : _looks)
            _layers = std::max(_layers, look.layers);
        std::vector<Spot> spots;
        if (!_findSpots(cancelled, std::nullopt, &spots))
            return false;
        std::vector<Crossings> ofLayers(static_cast<size_t>(_layers));
        std::vector<Line> lines;
        for (int layer = 0; layer < _layers; ++layer)
        {
            std::vector<Crossings> rows(size_t(_tone.height - 1));
            if (!_forRows(_tone.height - 1, cancelled, [&](int y) { _cross(y, layer, &rows[size_t(y)]); }))
                return false;
            for (const Crossings& row : rows)
                ofLayers[size_t(layer)].insert(ofLayers[size_t(layer)].end(), row.begin(), row.end());
            _join(&ofLayers[size_t(layer)], layer, &lines);
            if (cancelled && cancelled())
                return false;
        }

        // Where lines are is known without the tone, and that takes far longer than they do. So it is found only for the
        // pixels beside them.
        std::vector<char> isBeside(_tone.places.size(), 0);
        for (const Line& line : lines)
            for (const Crossing* const crossing : line.on)
                isBeside[_startOf(*crossing)] = isBeside[_endOf(*crossing)] = 1;
        for (const Spot& spot : spots)
            _forAround(spot.pixel, [&](size_t pixel) { isBeside[pixel] = 1; });
        // An area can be anywhere.
        const auto hasAny = [&](auto&& is) {
            return std::any_of(_looks.begin(), _looks.end(), [&](const auto& one) { return is(one.second); });
        };
        const bool isFilled = hasAny([](const Look& look) { return look.isFilled(); });
        const bool needsTone = hasAny([](const Look& look) { return look.needsTone(); });
        const auto findTone = [&](const std::vector<char>& where) {
            return findSurfaceTone(_scene, _fine, wanted, _frame.settings.markLight,
                                   _frame.settings.preview || _frame.isRough ? kPreviewToneRays : kToneRays, where, cancelled, &_tone);
        };
        if (needsTone && !_forRows(_tone.height, cancelled, [&](int y) {
                for (int x = 0; x < _tone.width; ++x)
                    if (const Look* const look = _lookOf(x, y);
                        look && look->needsTone() && _isOnGrid(x, y, look->isInColor() ? kCoarse : kFine))
                        isBeside[_indexOf(x, y)] = 1;
            }))
            return false;
        if (!findTone(isBeside))
            return false;
        // No brush is so fine that it shows more than every second pixel, and most of those are in even light.
        if (hasAny([](const Look& look) { return look.isInColor(); }))
        {
            std::vector<char> isOpen(isBeside.size(), 0), isGuessed = isOpen;
            if (!_forRows(_tone.height, cancelled, [&](int y) { _guessEven(y, isBeside, &isOpen, &isGuessed); }) ||
                !findTone(isOpen))
                return false;
            for (size_t i = 0; i < isBeside.size(); ++i)
                isBeside[i] = isBeside[i] || isOpen[i] || isGuessed[i];
        }
        // The others only where the border of an area may be.
        if (needsTone)
        {
            std::vector<char> isOpen(isBeside.size(), 0);
            if (!_forRows(_tone.height, cancelled, [&](int y) { _guess(y, isBeside, &isOpen); }) || !findTone(isOpen))
                return false;
        }
        size_t line = strokes->strokes.empty() ? 0 : strokes->strokes.back().line + 1;
        Field tone;
        if (needsTone && !_smoothed(cancelled, &tone))
            return false;
        if (needsTone && !_paint(tone, cancelled, &line, strokes))
            return false;
        if (paper && needsTone && !_cutPaper(wantsShapes, cancelled, paper))
            return false;
        if (seen)
            _findSeen(seen);
        if (isFilled && !_fill(tone, cancelled, &line, strokes))
            return false;
        std::vector<Strokes> marks(lines.size());
        if (!_forRows(int(lines.size()), cancelled, [&](int i) { _addLine(lines[size_t(i)], &marks[size_t(i)]); }))
            return false;
        for (const Strokes& some : marks)
        {
            const size_t first = strokes->points.size();
            strokes->points.insert(strokes->points.end(), some.points.begin(), some.points.end());
            for (Stroke stroke : some.strokes)
            {
                stroke.begin += first;
                stroke.end += first;
                stroke.line = line++;
                strokes->strokes.push_back(stroke);
            }
        }
        if (!_addDots(spots, cancelled, &line, strokes))
            return false;
        *count = strokes->strokes.size() - before + (paper ? paper->count : 0);
        return true;
    }

private:
    template <class Do>
    static bool _forRows(int height, const std::function<bool()>& cancelled, Do&& run)
    {
        std::atomic<bool> isStopped{false};
        WorkParallelForN(size_t(height), [&](size_t begin, size_t end) {
            for (size_t y = begin; y < end; ++y)
            {
                if (isStopped || (cancelled && cancelled()))
                {
                    isStopped = true;
                    return;
                }
                run(int(y));
            }
        });
        return !isStopped;
    }

    // Fills in the looks, and says which instances have one.
    std::vector<char> _findLooks()
    {
        const std::vector<Instance>& instances = _scene.instances();
        std::vector<char> wanted(instances.size(), 0);
        std::map<std::tuple<SdfPath, float, float>, int> pens;
        for (size_t i = 0; i < instances.size(); ++i)
        {
            const Instance& instance = instances[i];
            const MarkEdits& says = instance.mesh->placement.styles[size_t(instance.styles)].marks;
            if (says.marks.value_or(SurfaceMarks::kNone) == SurfaceMarks::kNone)
                continue;
            const float spacing = says.spacing.value_or(kUsualMarkSpacing);
            // One without a volume has no inverse, and rays do not meet it.
            const double size = std::abs(instance.transform.GetDeterminant3());
            if (!(spacing > 0.0f) || !(size > 0.0) || !std::isfinite(size))
                continue;
            if (*says.marks == SurfaceMarks::kPaint)
            {
                Look look;
                if (!_findBrushes(says, spacing, &look))
                    continue;
                _place(instance, says, &look);
                _looks.emplace(int(i), look);
                wanted[i] = 1;
                continue;
            }
            if (*says.marks == SurfaceMarks::kPaper)
            {
                Look look;
                _findPaper(says, spacing, &look);
                _place(instance, says, &look);
                _looks.emplace(int(i), look);
                wanted[i] = 1;
                continue;
            }
            const bool isOfDots = *says.marks == SurfaceMarks::kDots;
            const bool isOfStrokes = *says.marks == SurfaceMarks::kHatching;
            const bool isCrossed = says.isCrossed.value_or(false) && !isOfDots;
            const float usual = isOfDots      ? kUsualDotWidth
                                : isOfStrokes ? (isCrossed ? kUsualCrossedHatchWidth : kUsualHatchWidth)
                                              : (isCrossed ? kUsualCrossedWidth : kUsualWidth);
            const auto [pen, isNew] = pens.emplace(std::make_tuple(says.style, spacing, usual), -1);
            if (isNew)
            {
                LineStyle style;
                style.width = usual * spacing * float(_styles.scale());
                style.color = kMarkInk;
                style = _styles.edited(style, says.style);
                if (style.show && style.width > 0.0f)
                    pen->second = _styles.addArea(style, kOrder);
            }
            if (pen->second < 0)
                continue;
            Look look;
            look.style = pen->second;
            look.spacing = float(double(spacing) * _scale * (isOfStrokes ? kHatchApart : 1.0));
            look.width = float(double(_styles.styles()[size_t(look.style)].width) * _finer[1]);
            look.isOfLight = says.isOfLight.value_or(false);
            look.isOfDots = isOfDots;
            look.isOfStrokes = isOfStrokes;
            look.isCrossed = isCrossed;
            if (const float fill = says.fill.value_or(0.0f); fill > 0.0f)
                look.filledFrom = 1.0f - fill;
            if (const float gap = says.gap.value_or(0.0f); gap > 0.0f && look.isFilled())
            {
                const LineStyle& outline = _styles.styles()[size_t(_styleBases[i] + StyleTable::index(kLineOutline, false))];
                look.gap = float(double(gap) * _scale + (outline.show ? 0.5 * double(outline.width) * _finer[1] : 0.0));
                if (outline.show)
                    look.under = float(double(outline.width) * _finer[1] * std::min(double(outline.wobble), 0.4));
                _widestGap = std::max(_widestGap, look.gap);
            }
            look.layers = isOfDots ? 0 : 1 + int(isCrossed) + int(isOfStrokes);
            _place(instance, says, &look);
            _widest = std::max(_widest, double(look.width));
            if (isOfStrokes)
                _beyond = std::max(_beyond, 0.5 * kStrokeLength * double(spacing) * _scale);
            _looks.emplace(int(i), look);
            wanted[i] = 1;
        }
        _lookOfInstance.assign(instances.size(), nullptr);
        for (const auto& [i, look] : _looks)
            _lookOfInstance[size_t(i)] = &look;
        return wanted;
    }

    // How marks lie on an instance, whatever they are.
    void _place(const Instance& instance, const MarkEdits& says, Look* look) const
    {
        GfVec3d axis(says.axis.value_or(kUsualMarkAxis));
        if (!(axis.GetLength() > 0.0) || !std::isfinite(axis.GetLength()))
            axis = GfVec3d(kUsualMarkAxis);
        axis.Normalize();
        look->axes[0] = axis;
        // At a right angle to it, and along no side of a box for the usual one either.
        GfVec3d across = GfCross(axis, GfVec3d(0.6, 0.0, 0.8));
        if (across.GetLength() < 0.1)
            across = GfCross(axis, GfVec3d(0.0, 1.0, 0.0));
        look->axes[1] = across.GetNormalized();
        look->axes[2] = GfCross(look->axes[0], look->axes[1]);
        const MarksAlong along = look->isOfDots ? MarksAlong::kPlanes : says.along.value_or(MarksAlong::kPlanes);
        look->isCurved = along != MarksAlong::kPlanes;
        look->isAcross = along == MarksAlong::kAcross;
        if (look->isAcross)
            std::swap(look->axes[0], look->axes[1]);
        // The object's own axes are only turned.
        const GfMatrix4d turned = instance.transform.RemoveScaleShear();
        for (int k = 0; k < 3; ++k)
            look->axesInWorld[k] = turned.TransformDir(look->axes[k]);
        look->toOwn = instance.transform * turned.GetInverse();
        look->toView = turned * _fine.view;
        look->toWorld = turned;
        look->fromWorld = turned.GetInverse();
        look->least = 16.0 * instance.rounding;
        if (const std::vector<GfVec3f>& corners = instance.mesh->restCorners(); !corners.empty())
        {
            look->hasRest = true;
            GfRange3d rest;
            for (const GfVec3f& corner : corners)
                rest.UnionWith(GfVec3d(corner));
            const double now = instance.mesh->bounds().GetSize().GetLength();
            look->least = std::max(now > 0.0 ? look->least * rest.GetSize().GetLength() / now : 0.0,
                                   16.0 * roundingOf(rest, look->toOwn));
        }
    }

    // The colors that it has in place of those of the material.
    void _findPalette(const MarkEdits& says, Look* look)
    {
        if (!says.colors || says.colors->empty())
            return;
        look->palette = int(std::find(_palettes.begin(), _palettes.end(), *says.colors) - _palettes.begin());
        if (size_t(look->palette) == _palettes.size())
            _palettes.push_back(*says.colors);
    }

    // What its colors are mixed from.
    void _findPigments(const MarkEdits& says, Look* look)
    {
        if (!says.pigments || says.pigments->empty())
            return;
        look->pigments = int(std::find(_pigmentColors.begin(), _pigmentColors.end(), *says.pigments) - _pigmentColors.begin());
        if (size_t(look->pigments) < _pigmentColors.size())
            return;
        _pigmentColors.push_back(*says.pigments);
        _pigments.emplace_back(*says.pigments);
    }
    GfVec3f _mixedFrom(int pigments, const GfVec3f& color) const
    {
        return pigments < 0 ? color : _pigments[size_t(pigments)].nearest(color);
    }

    // How far out a pixel is from the middle of what is finished: 1 is its border, which is torn.
    float _outAt(const GfVec2f& p) const
    {
        const float unfinished = _frame.settings.unfinished;
        if (!(unfinished > 0.0f))
            return 0.0f;
        const GfRect2i& window = _fine.window;
        const double high = std::max(window.GetHeight(), 1);
        const GfVec2d at((double(p[0]) - window.GetMinX()) / high, (double(p[1]) - window.GetMinY()) / high);
        const double wide = window.GetWidth() / high;
        const GfVec2f& focus = _frame.settings.paintFocus;
        // Wider than high if the picture is.
        const GfVec2d off((at[0] - double(focus[0]) * wide) / std::max(0.5 * (1.0 + wide), 0.1), at[1] - double(focus[1]));
        const double reach = 0.85 * (1.0 - double(unfinished)) + 0.05;
        const double torn = noise(GfVec3d(5.0 * at[0], 5.0 * at[1], 0.5), 91u) + 0.5 * noise(GfVec3d(13.0 * at[0], 13.0 * at[1], 0.5), 92u);
        return float(off.GetLength() / reach + double(kEdgeTorn) * torn);
    }

    // How paper is cut.
    void _findPaper(const MarkEdits& says, float spacing, Look* look)
    {
        look->isOfPaper = true;
        look->spacing = float(double(spacing) * _scale);
        look->material = says.materialPart();
        _findPalette(says, look);
        look->sheets = look->palette >= 0 ? int(_palettes[size_t(look->palette)].size()) : says.sheets.value_or(kUsualSheets);
        look->shadow = says.shadow.value_or(kUsualPaperShadow) * float(_styles.scale());
        look->curl = says.curl.value_or(kUsualCurl);
        if (_styles.says(says.style, &StyleEdits::color))
            look->pigment = _styles.edited({}, says.style).color;
        // Shadows and the borders of pieces begin beyond the picture.
        _beyond = std::max(_beyond, double(look->shadow) * _finer[1] * 2.0 + 2.0 * double(look->spacing));
    }

    // What paint is drawn with. False if its style shows nothing.
    bool _findBrushes(const MarkEdits& says, float spacing, Look* look)
    {
        const auto [known, isNew] = _brushStyles.emplace(std::make_tuple(says.style, spacing, says.brush.value_or(PaintBrush::kStrokes)), std::array<int, kBrushes>{-1, -1, -1});
        LineStyle pen;
        pen.medium = Medium::kOil;
        pen.oil.bristles = 0.55f;
        pen.oil.runOut = 0.3f;
        pen.oil.relief = 0.8f;
        pen.oil.mix = 0.25f;
        look->brush = says.brush.value_or(PaintBrush::kStrokes);
        pen.oil.isKnife = look->brush == PaintBrush::kKnife;
        pen = steady(_styles.edited(pen, says.style));
        // A blade is straight where it is set down and where it is lifted.
        pen.flatEnds = pen.oil.isKnife;
        if (!pen.show || !(pen.opacity > 0.0f))
            return false;
        // Its strokes would be a pigment for each color, and darker wherever two of them overlap.
        look->hasStrokes = pen.medium != Medium::kWatercolor;
        for (int brush = 0; isNew && look->hasStrokes && brush < kBrushes; ++brush)
        {
            pen.width = look->sizes()[brush] * spacing * float(_styles.scale());
            known->second[size_t(brush)] = _styles.addArea(pen, kBrushOrder + brush);
        }
        std::copy(known->second.begin(), known->second.end(), look->brushes);
        // Dry media leave something of the paper.
        look->hasGround = pen.opacity >= 1.0f && !isDust(pen) && pen.medium != Medium::kCrayon;
        look->isOfPaint = true;
        look->style = look->brushes[0];
        look->spacing = float(double(spacing) * _scale);
        look->width = look->spacing;
        look->material = says.materialPart();
        look->detail = says.detail.value_or(kUsualMarkDetail);
        look->variety = says.variety.value_or(kUsualMarkVariety);
        _findPalette(says, look);
        _findPigments(says, look);
        look->hasMixColor = _styles.says(says.style, &StyleEdits::mixColor);
        if (_styles.says(says.style, &StyleEdits::color))
            look->pigment = pen.color;
        const double widest = double(look->sizes()[0] * (1.0f + kWidthVariety) * look->spacing);
        _widest = std::max(_widest, widest);
        _beyond = std::max(_beyond, 0.5 * double(kBrushLength * (1.0f + kLengthVariety)) * widest);
        return true;
    }

    // For lines that follow the curvature.
    bool _findNumbers(const std::function<bool()>& cancelled)
    {
        std::vector<CurvatureCache::Request> requests;
        std::vector<std::pair<Look*, int>> ofLooks;
        for (auto& [i, look] : _looks)
            for (int layer = 0; look.isCurved && layer < (look.isCrossed || look.isOfStrokes ? 2 : 1); ++layer)
            {
                GfMatrix3d toOwn;
                for (int k = 0; k < 3; ++k)
                    toOwn.SetRow(k, look.toOwn.GetRow3(k));
                requests.push_back({_scene.instances()[size_t(i)].mesh, toOwn, look.axes[layer], (layer == 1) != look.isAcross});
                ofLooks.push_back({&look, layer});
            }
        if (!_scene.curvatures().prepare(requests, cancelled))
            return false;
        for (size_t i = 0; i < requests.size(); ++i)
        {
            const auto [look, layer] = ofLooks[i];
            look->numbers[layer] = _scene.curvatures().find(requests[i], &look->numberScale[layer]);
        }
        return true;
    }

    // The pixels that a crossing is between.
    static size_t _startOf(const Crossing& crossing) { return size_t(crossing.edge / 2); }
    size_t _endOf(const Crossing& crossing) const
    {
        return _startOf(crossing) + (crossing.edge % 2 == 1 ? size_t(_tone.width) : 1);
    }

    size_t _indexOf(int x, int y) const { return size_t(y) * size_t(_tone.width) + size_t(x); }
    const Look* _lookOf(int x, int y) const
    {
        const int instance = _tone.at(x, y).instance;
        return instance < 0 ? nullptr : _lookOfInstance[size_t(instance)];
    }

    // The near and the far plane, on which places go by the pixel as on a sheet.
    void _readCamera()
    {
        const GfMatrix4d toWorld = (_fine.view * _fine.projection).GetInverse();
        const auto at = [&](double x, double y, double depth) {
            return toWorld.Transform(GfVec3d(2.0 * (x + 0.5 - _fine.window.GetMinX()) / _fine.window.GetWidth() - 1.0,
                                             2.0 * (y + 0.5 - _fine.window.GetMinY()) / _fine.window.GetHeight() - 1.0,
                                             depth));
        };
        _isParallel = _fine.projection[2][3] == 0.0;
        _pixel = pixelSize(_fine);
        _near = at(0, 0, -1.0);
        _nearX = at(1, 0, -1.0) - _near;
        _nearY = at(0, 1, -1.0) - _near;
        _far = at(0, 0, 1.0);
        _farX = at(1, 0, 1.0) - _far;
        _farY = at(0, 1, 1.0) - _far;
    }

    // How far a place on a surface is from the one that the next pixel to the right sees on the same plane, and from
    // that of the next one above.
    void _stepsAt(int x, int y, const GfVec3d& world, GfVec3d* right, GfVec3d* up) const
    {
        _stepsAt(x, y, world, GfVec3d(_tone.at(x, y).normal), right, up);
    }
    // The same on a plane that looks another way.
    void _stepsAt(int x, int y, const GfVec3d& world, const GfVec3d& normal, GfVec3d* right, GfVec3d* up) const
    {
        const GfVec3d first = _near + _nearX * double(x) + _nearY * double(y);
        const GfVec3d way = _far + _farX * double(x) + _farY * double(y) - first;
        const double length = way.GetLength(), part = GfDot(world - first, way) / (length * length);
        double facing = GfDot(normal, way);
        // Beyond the side of a round shape it would look away.
        if (std::abs(facing) < kFlattest * length)
            facing = facing > 0.0 ? kFlattest * length : -kFlattest * length;
        const auto step = [&](const GfVec3d& nearby, const GfVec3d& away) {
            const GfVec3d aside = nearby + (away - nearby) * part;
            return aside - way * (GfDot(normal, aside) / facing);
        };
        *right = step(_nearX, _farX);
        *up = step(_nearY, _farY);
    }

    GfVec3d _worldAt(int x, int y) const
    {
        const SurfaceTone::Place& place = _tone.at(x, y);
        return _scene.instances()[size_t(place.instance)].transform.Transform(GfVec3d(place.own));
    }

    Slope _slopeAt(int x, int y) const
    {
        const GfVec3d world = _worldAt(x, y);
        GfVec3d right, up;
        _stepsAt(x, y, world, &right, &up);
        return {float(_fine.view.Transform(world)[2]), float(_fine.view.TransformDir(right)[2]),
                float(_fine.view.TransformDir(up)[2])};
    }

    Rest _restAt(int x, int y, const Look& look) const
    {
        const SurfaceTone::Place& place = _tone.at(x, y);
        const ToRest toRest = _toRest(place, look);
        GfVec3d right, up;
        _stepsAt(x, y, _worldAt(x, y), &right, &up);
        const double step = std::max(toRest.direction(look.fromWorld.TransformDir(right)).GetLength(),
                                     toRest.direction(look.fromWorld.TransformDir(up)).GetLength());
        return {GfVec3f(toRest.place(look.toOwn.Transform(GfVec3d(place.own)))), float(step + look.least)};
    }

    // Whether what two pixels see of an object is as close to each other at rest, and not on two parts that only touch
    // now, as lips do.
    bool _isCloseAtRest(size_t one, size_t other, const GfVec2i& off) const
    {
        constexpr float kSlack = 4.0f;
        if (_rests.empty() || one == other || _rests[one].step < 0.0f || _rests[other].step < 0.0f)
            return true;
        const float pixels = float(std::max(std::abs(off[0]), std::abs(off[1])));
        return (_rests[other].place - _rests[one].place).GetLength() <=
               kSlack * pixels * (_rests[one].step + _rests[other].step);
    }

    // Whether two pixels that are next to each other see one surface that goes on between them.
    bool _goesOn(int x, int y, int toX, int toY) const
    {
        if (toX < 0 || toY < 0 || toX >= _tone.width || toY >= _tone.height ||
            _tone.at(x, y).instance != _tone.at(toX, toY).instance ||
            !_isCloseAtRest(_indexOf(x, y), _indexOf(toX, toY), GfVec2i(toX - x, toY - y)))
            return false;
        const Slope &a = _slopes[_indexOf(x, y)], &b = _slopes[_indexOf(toX, toY)];
        const float dx = float(toX - x), dy = float(toY - y);
        const float one = a.x * dx + a.y * dy, other = b.x * dx + b.y * dy;
        // Over an edge that both see it is between what the two planes say, and where one part covers another far off.
        const float size = float(_pixel) * (_isParallel ? 1.0f : std::max(std::abs(a.z), std::abs(b.z)));
        const float slack = 2.0f * size + 0.5f * (std::abs(one) + std::abs(other));
        const float change = b.z - a.z;
        return change >= std::min(one, other) - slack && change <= std::max(one, other) + slack;
    }

    Corner _cornerAt(int x, int y, int layer) const
    {
        Corner corner;
        const Look* const look = _lookOf(x, y);
        if (!look || layer >= look->layers)
            return corner;
        const SurfaceTone::Place& place = _tone.at(x, y);
        std::optional<ToRest> toRest;
        if (look->hasRest)
            toRest.emplace(_toRest(place, *look));
        const bool isCurved = _isCurved(place, *look);
        if (isCurved && (layer == 0 || (layer == 1 && look->isCrossed)))
            (layer == 0 ? corner.first : corner.second) = 1.0f;
        else if (isCurved)
            return corner;
        else if (look->isOfStrokes)
            _takeOver(_normalAt(place, *look, toRest), layer, *look, &corner);
        else
            (layer == 0 ? corner.first : corner.second) = 1.0f;
        corner.instance = place.instance;
        corner.own = corner.rest = look->toOwn.Transform(GfVec3d(place.own));
        GfVec3d right, up;
        _stepsAt(x, y, _worldAt(x, y), &right, &up);
        const GfVec3d ownRight = look->fromWorld.TransformDir(right), ownUp = look->fromWorld.TransformDir(up);
        if (toRest)
        {
            corner.rest = toRest->place(corner.own);
            right = toRest->direction(ownRight);
            up = toRest->direction(ownUp);
        }
        if (isCurved)
        {
            const Number number = _numberAt(place, *look, layer);
            corner.number[0] = number.at(corner.own);
            corner.change[0] = float(std::hypot(GfDot(ownRight, number.slope), GfDot(ownUp, number.slope)));
            corner.period = number.period;
            return corner;
        }
        corner.number[0] = GfDot(corner.rest, look->axes[layer]);
        const GfVec3d& axis = look->hasRest ? look->axes[layer] : look->axesInWorld[layer];
        corner.change[0] = float(std::hypot(GfDot(right, axis), GfDot(up, axis)));
        return corner;
    }

    // Whether the lines at a place go by numbers that follow the curvature.
    static bool _isCurved(const SurfaceTone::Place& place, const Look& look)
    {
        return look.isCurved && !look.numbers[0]->isPlain[size_t(place.triangle)];
    }

    // The numbers of places on a triangle, between those of its corners. All in the object's own axes.
    struct Number
    {
        GfVec3d from, slope;
        double first, period;
        double at(const GfVec3d& own) const { return first + GfDot(slope, own - from); }
    };
    Number _numberAt(const SurfaceTone::Place& place, const Look& look, int which) const
    {
        const Mesh& mesh = *_scene.instances()[size_t(place.instance)].mesh;
        const GfVec3i& points = mesh.triangles()[size_t(place.triangle)];
        const CurvatureNumbers& all = *look.numbers[which];
        const double* const numbers = all.ofCorners.data() + 3 * size_t(place.triangle);
        const double scale = look.numberScale[which];
        GfVec3d p[3];
        for (int i = 0; i < 3; ++i)
            p[i] = look.toOwn.Transform(GfVec3d(mesh.points()[size_t(points[i])]));
        const GfVec3d normal = GfCross(p[1] - p[0], p[2] - p[0]);
        const double length = normal.GetLengthSq();
        GfVec3d slope(0.0);
        for (int i = 0; i < 3 && length > 0.0; ++i)
            slope += GfCross(normal, p[(i + 2) % 3] - p[(i + 1) % 3]) * (numbers[i] * scale / length);
        return {p[0], slope, numbers[0] * scale, all.periods.empty() ? 0.0 : all.periods[size_t(place.triangle)] * scale};
    }

    // Which way a surface looks in the object's own axes, at rest if it has one.
    GfVec3d _normalAt(const SurfaceTone::Place& place, const Look& look, const std::optional<ToRest>& toRest) const
    {
        const GfVec3d own = look.fromWorld.TransformDir(GfVec3d(place.normal));
        return toRest ? toRest->direction(own).GetNormalized() : own;
    }

    // Says how much of the strokes at a place are of the axis of a layer. All of that goes by how the object looks along
    // its axes, so it stays where it is.
    static void _takeOver(const GfVec3d& normal, int layer, const Look& look, Corner* corner)
    {
        const auto along = [&](int axis) {
            return smoothly(kRingFrom, kRingTo, float(std::abs(GfDot(normal, look.axes[axis]))));
        };
        const float first = along(0), second = along(1);
        if (layer == 0)
            corner->first = 1.0f - first;
        else if (layer == 1)
            corner->first = first;
        if (look.isCrossed && layer == 1)
            corner->second = (1.0f - first) * (1.0f - second);
        else if (look.isCrossed && layer == 2)
            corner->second = std::min(first + second, 1.0f);
    }

    // The lines between a row of pixels and the next one.
    void _cross(int y, int layer, Crossings* crossings) const
    {
        const int width = _tone.width;
        std::vector<Corner> below(static_cast<size_t>(width)), above(static_cast<size_t>(width));
        for (int x = 0; x < width; ++x)
        {
            below[size_t(x)] = _cornerAt(x, y, layer);
            above[size_t(x)] = _cornerAt(x, y + 1, layer);
        }
        for (int x = 0; x + 1 < width; ++x)
        {
            // Around the square, counterclockwise from the lower left.
            const Corner* const corners[4] = {&below[size_t(x)], &below[size_t(x) + 1], &above[size_t(x) + 1],
                                              &above[size_t(x)]};
            const int instance = corners[0]->instance;
            if (instance < 0 || corners[1]->instance != instance || corners[2]->instance != instance ||
                corners[3]->instance != instance)
                continue;
            if (std::none_of(corners, corners + 4, [](const Corner* c) { return c->first > 0.0f || c->second > 0.0f; }))
                continue;
            if (!_goesOn(x, y, x + 1, y) || !_goesOn(x, y, x, y + 1) || !_goesOn(x + 1, y, x + 1, y + 1) ||
                !_goesOn(x, y + 1, x + 1, y + 1))
                continue;
            _crossSquare(x, y, corners, crossings);
        }
    }

    void _crossSquare(int x, int y, const Corner* const corners[4], Crossings* crossings) const
    {
        const Look& look = *_lookOfInstance[size_t(corners[0]->instance)];
        double low = HUGE_VAL, high = -HUGE_VAL, least = HUGE_VAL, most = 0.0;
        double numbers[4];
        const double period = corners[0]->period;
        for (int i = 0; i < 4; ++i)
        {
            if (corners[i]->period != period)
                return;
            numbers[i] = corners[i]->number[0];
            // All in the same turn as the first, and that in the first turn of all.
            if (period > 0.0)
                numbers[i] -= (i == 0 ? std::floor(numbers[0] / period) : std::round((numbers[i] - numbers[0]) / period)) * period;
            low = std::min(low, numbers[i]);
            high = std::max(high, numbers[i]);
            least = std::min(least, double(corners[i]->change[0]));
            most = std::max(most, double(corners[i]->change[0]));
        }
        // Over a sharp edge the numbers of a curved surface have nothing to do with each other.
        if (look.isCurved && high - low > kJump * (most + least) + look.least)
            return;
        // Along a plane there is no line, only the rounding of numbers that are all the same.
        if (!(most > look.least) || !(low < high))
            return;
        const int finest = int(std::floor(std::log2(double(look.spacing) * std::max(least, look.least))));
        const double step = std::ldexp(1.0, finest);
        // Of a whole turn there are no lines that go on.
        if (period > 0.0 && step > period)
            return;
        const double first = std::ceil(low / step), last = std::floor(high / step);
        if (!(last - first < kMostLines) || !(std::abs(first) < 1e15))
            return;
        // Each side from its left or lower end, as the square on its other side has it.
        const int ends[4][2] = {{0, 1}, {1, 2}, {3, 2}, {0, 3}};
        const uint64_t here = uint64_t(_indexOf(x, y));
        const uint64_t edges[4] = {2 * here, 2 * (here + 1) + 1, 2 * (here + uint64_t(_tone.width)), 2 * here + 1};
        for (double k = first; k <= last; k += 1.0)
        {
            const double number = k * step + 0.0;  // no -0, which has other bits
            int rank = finest + evenness(int64_t(k));
            double name = number;  // the same for all squares
            if (period > 0.0)
            {
                name = number - std::floor(number / period) * period + 0.0;
                rank = std::min(rank, std::ilogb(period));
            }
            Crossing found[4];
            bool has[4];
            int count = 0;
            for (int side = 0; side < 4; ++side)
            {
                const Corner &a = *corners[ends[side][0]], &b = *corners[ends[side][1]];
                const double from = numbers[ends[side][0]], to = numbers[ends[side][1]];
                has[side] = (from < number) != (to < number);
                if (!has[side])
                    continue;
                ++count;
                const double t = (number - from) / (to - from);
                found[side] = _crossingAt(x, y, side, t, a, b, look, rank);
                found[side].edge = edges[side];
                found[side].number = name;
            }
            const auto add = [&](int one, int other) {
                if (found[one].room <= 0.0f && found[other].room <= 0.0f)
                    return;
                crossings->push_back(found[one]);
                crossings->push_back(found[other]);
            };
            if (count == 2)
            {
                int sides[2], n = 0;
                for (int side = 0; side < 4; ++side)
                    if (has[side])
                        sides[n++] = side;
                add(sides[0], sides[1]);
            }
            else if (count == 4)
            {
                // Around the corners that differ from the middle.
                double middle = 0.0;
                for (int i = 0; i < 4; ++i)
                    middle += 0.25 * numbers[i];
                const bool isFirstAlone = (numbers[0] < number) != (middle < number);
                add(isFirstAlone ? 3 : 0, isFirstAlone ? 0 : 1);
                add(isFirstAlone ? 1 : 2, isFirstAlone ? 2 : 3);
            }
        }
    }

    Crossing _crossingAt(int x, int y, int side, double t, const Corner& a, const Corner& b, const Look& look,
                         int rank) const
    {
        const int fromX = side == 1 ? x + 1 : x, fromY = side == 2 ? y + 1 : y;
        const int toX = side == 3 ? x : x + 1, toY = side == 0 ? y : y + 1;
        const SurfaceTone::Place &from = _tone.at(fromX, fromY), &to = _tone.at(toX, toY);
        const float part = float(t);
        const auto between = [&](float one, float other) { return one + (other - one) * part; };
        Crossing crossing;
        crossing.p = GfVec2f(between(float(fromX), float(toX)) + 0.5f, between(float(fromY), float(toY)) + 0.5f);
        crossing.part = part;
        crossing.depth = between(from.depth, to.depth);
        crossing.own = GfVec3f(a.own + (b.own - a.own) * t);
        crossing.rest = GfVec3f(a.rest + (b.rest - a.rest) * t);
        crossing.face =
            _scene.instances()[size_t(from.instance)].mesh->triangleFaces()[size_t((t < 0.5 ? from : to).triangle)];
        // Which power of two suits the place, and how far it is on the way to the next one.
        const double change = std::max(double(between(a.change[0], b.change[0])), look.least);
        const double fits = std::log2(double(look.spacing) * change), coarse = std::floor(fits);
        const float faded = smoothly(kFadeFrom, kFadeTo, float(fits - coarse));
        // What the ones that go get less, those between them that stay have more.
        const float share = double(rank) > coarse ? 1.0f + faded : double(rank) == coarse ? 1.0f - faded : 0.0f;
        crossing.room = float(std::exp2(coarse) / change) * share;
        crossing.rank = rank;
        crossing.fits = float(fits);
        crossing.first = between(a.first, b.first);
        crossing.second = between(a.second, b.second);
        return crossing;
    }

    // How much of its room a line fills, before the width of the pen.
    static float _shareOf(float dark, const Look& look, float first = kFirstTone)
    {
        const float tone = std::clamp(look.isOfLight ? 1.0f - dark : dark, 0.0f, 1.0f);
        if (tone < first)
            return 0.0f;
        const float share = std::pow(tone, 1.25f);
        if (!look.isFilled() || look.isOfDots)
            return share;
        // Lines grow together with what is filled, as a brush feathers the border of an area.
        return share + (1.0f - share) * smoothly(look.filledFrom - kFeather, look.filledFrom, tone);
    }
    // The same for the lines of an axis, which may be the first ones at one place and crossed ones at another.
    static float _shareOf(float dark, const Crossing& on, const Look& look, float first = kFirstTone)
    {
        const float tone = std::clamp(look.isOfLight ? 1.0f - dark : dark, 0.0f, 1.0f);
        return on.first * _shareOf(dark, look, first) + on.second * smoothly(kCrossTone, 1.0f, tone) * kCrossWidth;
    }

    // Leaves out the lines that are too short or too thin for a mark, however dark it is there.
    void _join(Crossings* crossings, int layer, std::vector<Line>* lines) const
    {
        Crossings& all = *crossings;
        const std::vector<int> partners = partnersOf(all);
        std::vector<char> isUsed(all.size() / 2, 0);
        const auto follow = [&](size_t start, bool isRing) {
            Line line{{&all[start]}, isRing, layer};
            double length = 0.0;
            const auto roomOf = [](const Crossing& on) { return on.room * std::min(on.first + on.second, 1.0f); };
            float room = roomOf(all[start]);
            for (size_t at = start;; at = size_t(partners[at]))
            {
                isUsed[at / 2] = 1;
                at ^= 1;
                length += double((all[at].p - line.on.back()->p).GetLength());
                room = std::max(room, roomOf(all[at]));
                line.on.push_back(&all[at]);
                if (partners[at] < 0 || isUsed[size_t(partners[at]) / 2])
                    break;
            }
            const Look& look = _lookOf(all[start]);
            if (length >= kShortest * _scale && _widthOf(room, 1.0f, look) >= float(kThinnest * _scale))
                lines->push_back(std::move(line));
        };
        // Those with an end first. What is left goes around.
        for (size_t i = 0; i < all.size(); ++i)
            if (partners[i] < 0 && !isUsed[i / 2])
                follow(i, false);
        for (size_t i = 0; i < all.size(); i += 2)
            if (!isUsed[i / 2])
                follow(i, true);
    }

    static float _widthOf(float room, float share, const Look& look) { return look.width * room / look.spacing * share; }

    // For what a pixel sees of an instance with a mesh that has a rest.
    ToRest _toRest(const SurfaceTone::Place& place, const Look& look) const
    {
        const Mesh& mesh = *_scene.instances()[size_t(place.instance)].mesh;
        const GfVec3i& corners = mesh.triangles()[size_t(place.triangle)];
        GfVec3d now[3], rest[3];
        for (int i = 0; i < 3; ++i)
        {
            now[i] = look.toOwn.Transform(GfVec3d(mesh.points()[size_t(corners[i])]));
            rest[i] = look.toOwn.Transform(GfVec3d(mesh.restCorners()[3 * size_t(place.triangle) + size_t(i)]));
        }
        return ToRest(now, rest);
    }

    // Which way the triangle that a pixel sees looks, in the object's own axes. It goes by the order of its corners.
    GfVec3d _flatOwn(const SurfaceTone::Place& place, const Look& look) const
    {
        const Mesh& mesh = *_scene.instances()[size_t(place.instance)].mesh;
        const GfVec3d n(mesh.triangleNormals()[size_t(place.triangle)]);
        const GfVec3d x = look.toOwn.GetRow3(0), y = look.toOwn.GetRow3(1), z = look.toOwn.GetRow3(2);
        return (GfCross(y, z) * n[0] + GfCross(z, x) * n[1] + GfCross(x, y) * n[2]).GetNormalized();
    }

    // The dots of all objects that have some, as many as there are where it is darkest.
    //
    // A pattern lies on a surface along the one of the object's axes that it looks along the most. So where a dot is does
    // not go by the camera, and each pixel can tell by itself which ones are in it.
    // With a brush they are the places of its strokes, on all that is painted.
    bool _findSpots(const std::function<bool()>& cancelled, std::optional<int> brush, std::vector<Spot>* spots) const
    {
        const auto isMeant = [&](const Look& look) { return brush ? look.isOfPaint && look.hasStrokes : look.isOfDots; };
        if (std::none_of(_looks.begin(), _looks.end(), [&](const auto& one) { return isMeant(one.second); }))
            return true;
        const std::shared_ptr<DotPattern> pattern = DotPattern::shared();
        std::vector<std::vector<Spot>> rows(static_cast<size_t>(_tone.height));
        if (!_forRows(_tone.height, cancelled, [&](int y) {
                std::tuple<uint32_t, int, int64_t, int64_t> last;
                const DotPattern::Block* block = nullptr;
                for (int x = 0; x < _tone.width; ++x)
                {
                    const Look* const look = _lookOf(x, y);
                    if (look && isMeant(*look))
                        _findSpotsAt(x, y, *look, brush, pattern.get(), &last, &block, &rows[size_t(y)]);
                }
            }))
            return false;
        for (const std::vector<Spot>& row : rows)
            spots->insert(spots->end(), row.begin(), row.end());
        // Where triangles meet, two pixels may both have one that is between them, not quite in the same place.
        const auto key = [](const Spot& spot) { return std::tie(spot.instance, spot.sheet, spot.id, spot.pixel); };
        std::sort(spots->begin(), spots->end(), [&](const Spot& a, const Spot& b) { return key(a) < key(b); });
        const auto isSame = [&](const Spot& a, const Spot& b) {
            return a.instance == b.instance && a.sheet == b.sheet && a.id == b.id &&
                   (a.p - b.p).GetLength() < std::max(0.25f * _lookOfInstance[size_t(a.instance)]->spacing, 1.0f);
        };
        spots->erase(std::unique(spots->begin(), spots->end(), isSame), spots->end());
        return true;
    }

    void _findSpotsAt(int x, int y, const Look& look, std::optional<int> brush, DotPattern* pattern,
                      std::tuple<uint32_t, int, int64_t, int64_t>* last, const DotPattern::Block** block,
                      std::vector<Spot>* spots) const
    {
        const SurfaceTone::Place& place = _tone.at(x, y);
        const GfVec3d world = _worldAt(x, y), flatNow = _flatOwn(place, look);
        std::optional<ToRest> toRest;
        if (look.hasRest)
            toRest.emplace(_toRest(place, look));
        const GfVec3d flat = toRest ? toRest->flat() : flatNow;
        // Not quite the same for all three, or a slope of 45 degrees would go by the rounding of each triangle.
        const double along[3] = {std::abs(flat[0]), 1.03 * std::abs(flat[1]), 1.015 * std::abs(flat[2])};
        const size_t axis = size_t(std::max_element(along, along + 3) - along);
        if (!(along[axis] > 0.0))
            return;
        const size_t first = (axis + 1) % 3, second = (axis + 2) % 3;
        // How far apart dots are on the surface, so that the picture has them as far apart as it should.
        GfVec3d right, up;
        _stepsAt(x, y, world, &right, &up);
        if (toRest)
        {
            right = toRest->direction(look.fromWorld.TransformDir(right));
            up = toRest->direction(look.fromWorld.TransformDir(up));
        }
        const double area = GfCross(right, up).GetLength() * std::abs(flat[axis]);
        const double spaced =
            brush ? (look.brush == PaintBrush::kTouches ? kTouchesApart : kStrokesApart) * double(look.sizes()[*brush]) : kDotsApart;
        const double apart = spaced * double(look.spacing) * std::sqrt(area);
        if (!(apart > 0.0) || !std::isfinite(apart))
            return;
        const uint32_t sheet = uint32_t(axis) + 3u * uint32_t(brush ? 1 + *brush : 0);
        // The pixel as a piece of the pattern.
        _stepsAt(x, y, world, look.toWorld.TransformDir(flatNow), &right, &up);
        right = look.fromWorld.TransformDir(right);
        up = look.fromWorld.TransformDir(up);
        const GfVec3d own = look.toOwn.Transform(GfVec3d(place.own));
        const GfVec3d rest = toRest ? toRest->place(own) : own;
        const GfVec3d restRight = toRest ? toRest->direction(right) : right, restUp = toRest ? toRest->direction(up) : up;
        const GfVec2d middle(rest[first], rest[second]), u(restRight[first], restRight[second]),
            v(restUp[first], restUp[second]);
        const double size = u[0] * v[1] - u[1] * v[0];
        if (!(std::abs(size) > 0.0) || !std::isfinite(size))
            return;
        // A bit more than half to each side: what two pixels have counts once.
        constexpr double kHalf = 0.51;
        const int level = DotPattern::levelOf(apart);
        const double side = DotPattern::sideOf(level);
        int64_t low[2], high[2];
        for (size_t i = 0; i < 2; ++i)
        {
            const double reach = kHalf * (std::abs(u[i]) + std::abs(v[i]));
            const double from = std::floor((middle[i] - reach) / side), to = std::floor((middle[i] + reach) / side);
            if (!(to - from < kMostLines) || !(std::abs(from) < 1e15))
                return;
            low[i] = int64_t(from);
            high[i] = int64_t(to);
        }
        constexpr int64_t kBlock = DotPattern::kBlock;
        for (int64_t row = low[1]; row <= high[1]; ++row)
            for (int64_t column = low[0]; column <= high[0]; ++column)
            {
                const int64_t blockX = column >= 0 ? column / kBlock : -((kBlock - 1 - column) / kBlock);
                const int64_t blockY = row >= 0 ? row / kBlock : -((kBlock - 1 - row) / kBlock);
                const auto wanted = std::make_tuple(sheet, level, blockX, blockY);
                if (!*block || *last != wanted)
                {
                    *block = &pattern->block(sheet, level, blockX, blockY);
                    *last = wanted;
                }
                const size_t square = size_t((row - blockY * kBlock) * kBlock + column - blockX * kBlock);
                for (uint32_t i = (*block)->begins[square]; i < (*block)->begins[square + 1]; ++i)
                {
                    const DotPattern::Dot& dot = (*block)->dots[i];
                    const GfVec2d off = dot.at - middle;
                    const double s = (off[0] * v[1] - off[1] * v[0]) / size, t = (u[0] * off[1] - u[1] * off[0]) / size;
                    if (dot.apart < apart || std::abs(s) > kHalf || std::abs(t) > kHalf)
                        continue;
                    spots->push_back({_indexOf(x, y), place.instance, sheet, dot.id,
                                      GfVec2f(float(x + 0.5 + s), float(y + 0.5 + t)), own + right * s + up * t,
                                      rest + restRight * s + restUp * t,
                                      float(dot.apart / apart)});
                }
            }
    }

    // A pixel and those beside it that see the same surface.
    template <class Do>
    void _forAround(size_t pixel, Do&& run) const
    {
        const int x = int(pixel % size_t(_tone.width)), y = int(pixel / size_t(_tone.width));
        run(pixel);
        for (const auto [dx, dy] : {std::pair(1, 0), std::pair(-1, 0), std::pair(0, 1), std::pair(0, -1)})
            if (_goesOn(x, y, x + dx, y + dy))
                run(_indexOf(x + dx, y + dy));
    }

    bool _addDots(const std::vector<Spot>& spots, const std::function<bool()>& cancelled, size_t* line,
                  Strokes* strokes) const
    {
        std::vector<float> widths(spots.size());
        constexpr size_t kAtOnce = 256;
        if (!_forRows(int((spots.size() + kAtOnce - 1) / kAtOnce), cancelled, [&](int part) {
                for (size_t i = size_t(part) * kAtOnce; i < std::min((size_t(part) + 1) * kAtOnce, spots.size()); ++i)
                    widths[i] = _widthOf(spots[i]);
            }))
            return false;
        for (size_t i = 0; i < spots.size(); ++i)
            if (widths[i] > 0.0f)
                _addDot(spots[i], widths[i], line, strokes);
        return true;
    }

    // 0 for one that is not there.
    float _widthOf(const Spot& spot) const
    {
        const Look& look = *_lookOfInstance[size_t(spot.instance)];
        // Each pixel has looked at the light with few rays.
        float sum = 0.0f, pixels = 0.0f;
        _forAround(spot.pixel, [&](size_t pixel) { sum += _tone.dark.values[pixel], pixels += 1.0f; });
        const float share = _shareOf(sum / pixels, look);
        if (share <= 0.0f || _isCovered(spot.pixel, look.width))
            return 0.0f;
        // What is covered goes with the square of the size, and with how many there are. Both grow with the tone.
        const float size = kLeastDot + (1.0f - kLeastDot) * share;
        const float grown = std::sqrt(smoothly(1.0f, kDotGrows, spot.room / (size / std::sqrt(share))));
        const float variety = 1.0f + kDotVariety * float(2.0 * unitOf(spot.id, 0u, 71u) - 1.0);
        const float width = _roomAround(spot, look.width * size * grown * variety);
        return width < float(kThinnest * _scale) ? 0.0f : width;
    }

    void _addDot(const Spot& spot, float width, size_t* line, Strokes* strokes) const
    {
        const Look& look = *_lookOfInstance[size_t(spot.instance)];
        const Instance& instance = _scene.instances()[size_t(spot.instance)];
        const SurfaceTone::Place& place = _tone.places[spot.pixel];
        StrokePoint point;
        point.p = _toPicture(spot.p);
        point.depth = place.depth;
        point.width = width * float(1.0 / _finer[1]);
        point.part = width / look.width;
        point.distance = 0.0f;
        point.primId = instance.mesh->placement.primId;
        point.instanceId = instance.index;
        point.elementId = instance.mesh->triangleFaces()[size_t(place.triangle)];
        point.place = _placeOf(spot.own, spot.rest, look);
        Stroke stroke{strokes->points.size(), 0, look.style, (*line)++, false, false, false, {kEndPoint, kEndPoint}};
        stroke.brush = spot.id | 1u;
        strokes->points.push_back(point);
        point.p += GfVec2f(0.01f, 0.0f);
        point.distance = 0.01f;
        strokes->points.push_back(point);
        stroke.end = strokes->points.size();
        strokes->strokes.push_back(stroke);
    }

    // How wide a dot can be without lying beside its surface.
    float _roomAround(const Spot& spot, float width) const
    {
        constexpr float kSlant = 0.70710678f;
        // The pixel that has it, as the dot itself may be a bit beyond.
        const size_t across = size_t(_tone.width);
        const GfVec2f on(float(spot.pixel % across) + 0.5f, float(spot.pixel / across) + 0.5f);
        float room = 0.5f * width;
        for (const GfVec2f way : {GfVec2f(1, 0), GfVec2f(kSlant, kSlant), GfVec2f(0, 1), GfVec2f(-kSlant, kSlant),
                                  GfVec2f(-1, 0), GfVec2f(-kSlant, -kSlant), GfVec2f(0, -1), GfVec2f(kSlant, -kSlant)})
            for (float out = 0.5f; out < room + 0.5f; out += 0.5f)
                if (!_isOnWith(on, spot.p + way * std::min(out, room)))
                {
                    room = std::max(out - 0.5f, 0.0f);
                    break;
                }
        return 2.0f * room;
    }

    const Look& _lookOf(const Crossing& crossing) const { return *_lookOf(_pixelOf(crossing.p)[0], _pixelOf(crossing.p)[1]); }
    GfVec2i _pixelOf(const GfVec2f& p) const
    {
        return GfVec2i(std::clamp(int(std::floor(p[0])), 0, _tone.width - 1),
                       std::clamp(int(std::floor(p[1])), 0, _tone.height - 1));
    }

    struct Point
    {
        GfVec2f p;
        float width;
        const Crossing* on;
    };

    // Where a place on a line is along it: by the axis that the line goes along the most, of the two that are not its own. One
    // that follows the curvature goes by the numbers of those that cross it.
    struct Along
    {
        int axis;
        double at;
        double fits;  // the logarithm to 2 of how long a stroke is in it
        GfVec3f normal;
        double period = 0.0;  // as for a corner
    };
    Along _alongAt(const Crossing& on, int layer, double lean, const Look& look) const
    {
        const size_t pixel = on.part < 0.5f ? _startOf(on) : _endOf(on);
        const int x = int(pixel % size_t(_tone.width)), y = int(pixel / size_t(_tone.width));
        const SurfaceTone::Place& place = _tone.places[pixel];
        const double longest = kStrokeLength / kHatchApart * double(look.spacing);
        if (_isCurved(place, look))
        {
            const Number own = _numberAt(place, look, layer), other = _numberAt(place, look, 1 - layer);
            GfVec3d right, up;
            _stepsAt(x, y, _worldAt(x, y), &right, &up);
            right = look.fromWorld.TransformDir(right);
            up = look.fromWorld.TransformDir(up);
            const GfVec2d across(GfDot(right, own.slope), GfDot(up, own.slope));
            const GfVec3d step = (up * across[0] - right * across[1]) / std::max(across.GetLength(), 1e-300);
            const double change = std::max(std::abs(GfDot(step, other.slope)), look.least);
            return {3, other.at(GfVec3d(on.own)), std::log2(longest * change), place.normal, other.period};
        }
        std::optional<ToRest> toRest;
        if (look.hasRest)
            toRest.emplace(_toRest(place, look));
        const GfVec3d way = GfCross(look.axes[layer], _normalAt(place, look, toRest));
        const int one = (layer + 1) % 3, other = (layer + 2) % 3;
        const int axis = std::abs(GfDot(way, look.axes[one])) * lean > std::abs(GfDot(way, look.axes[other])) ? one : other;
        GfVec3d right, up;
        _stepsAt(x, y, _worldAt(x, y), &right, &up);
        right = look.fromWorld.TransformDir(right);
        up = look.fromWorld.TransformDir(up);
        if (toRest)
        {
            right = toRest->direction(right);
            up = toRest->direction(up);
        }
        // One pixel along the line in the picture, on which its own number stays the same.
        const GfVec2d across(GfDot(right, look.axes[layer]), GfDot(up, look.axes[layer]));
        const GfVec3d step = (up * across[0] - right * across[1]) / std::max(across.GetLength(), 1e-300);
        const double change = std::max(std::abs(GfDot(step, look.axes[axis])), look.least);
        return {axis, GfDot(GfVec3d(on.rest), look.axes[axis]), std::log2(longest * change), place.normal};
    }

    // The widths of a line that is cut into strokes. Where they end goes by the object, as the line does: at multiples of
    // a power of two along it, moved and stretched a bit for each line. While a stroke gets longer in the picture its
    // middle closes in, and it falls in two.
    void _hatch(const Line& whole, const std::vector<double>& along, const Look& look, std::vector<float>* widths) const
    {
        const std::vector<Crossing*>& line = whole.on;
        const size_t count = line.size();
        uint64_t bits;
        std::memcpy(&bits, &line.front()->number, sizeof(bits));
        const uint32_t low = uint32_t(bits) ^ uint32_t(whole.layer) * 0x9e3779b9u, high = uint32_t(bits >> 32);
        const double stretch = std::exp2(unitOf(low, high, 11u) - 0.5);
        // As far as no stroke is long, and yet finer than any.
        const double shift = std::ldexp(unitOf(low, high, 12u), 24) + std::ldexp(unitOf(low, high, 14u), -8);
        const double lean = std::exp2(1.4 * (unitOf(low, high, 13u) - 0.5));

        struct Part
        {
            double sum = 0.0, length = 0.0;
        };
        struct At
        {
            size_t part[2];  // the stroke that it is in, and the one of twice the length
            float joined;    // how far the first is on the way to the second
            float thin;
        };
        std::vector<At> places(count);
        std::vector<Part> parts[2];
        std::tuple<int, int, double> last[2], first[2];
        GfVec3f lastNormal(0.0f);
        for (size_t i = 0; i < count; ++i)
        {
            const Along at = _alongAt(*line[i], whole.layer, lean, look);
            // Over the end of a period strokes go on, as long as they are not stretched.
            const double longer = at.period > 0.0 ? 1.0 : stretch;
            const double v = at.at * longer + shift, fits = at.fits + std::log2(longer), coarse = std::floor(fits);
            const double side = std::exp2(coarse), cell = std::floor(v / side), length = std::exp2(fits);
            const bool isOdd = std::fmod(std::abs(cell), 2.0) == 1.0;
            At& place = places[i];
            place.joined = smoothly(kFadeFrom, kFadeTo, float(fits - coarse));
            const auto thinTo = [&](double away, bool isJoining) {
                const float thin = smoothly(float(0.5 * kStrokeGap), float(0.5 * kStrokeGap + kStrokeThin), float(away / length));
                return isJoining ? thin + (1.0f - thin) * place.joined : thin;
            };
            place.thin = std::min(thinTo(v - cell * side, isOdd), thinTo((cell + 1.0) * side - v, !isOdd));
            const bool isTurned = GfDot(at.normal, lastNormal) < kStrokeTurn;
            lastNormal = at.normal;
            const double weight = 0.5 * (along[std::min(i + 1, count - 1)] - along[i > 0 ? i - 1 : 0]) + 1e-9;
            for (int k = 0; k < 2; ++k)
            {
                double name = k ? std::floor(0.5 * cell) : cell;
                if (const double turn = at.period / (k ? 2.0 * side : side); turn >= 1.0)
                    name -= std::floor(name / turn) * turn;
                const std::tuple<int, int, double> key(at.axis, int(coarse) + k, name);
                if (i == 0)
                    first[k] = key;
                if (i == 0 || key != last[k] || isTurned)
                    parts[k].emplace_back();
                last[k] = key;
                place.part[k] = parts[k].size() - 1;
                parts[k].back().sum += weight * double(line[i]->soft);
                parts[k].back().length += weight;
            }
        }
        // One that goes on over the place where a ring begins.
        for (int k = 0; k < 2; ++k)
            if (whole.isRing && parts[k].size() > 1 && first[k] == last[k])
            {
                parts[k].front().sum += parts[k].back().sum;
                parts[k].front().length += parts[k].back().length;
                parts[k].back() = parts[k].front();
            }
        for (size_t i = 0; i < count; ++i)
        {
            const Crossing& on = *line[i];
            // Beside what is filled all lines are there, without ends, and run into it.
            if (look.isFilled())
            {
                const float tone = look.isOfLight ? 1.0f - on.soft : on.soft;
                const float beside = smoothly(look.filledFrom - kStrokeFeather, look.filledFrom, tone);
                (*widths)[i] = beside * _widthOf(on.room, 1.0f, look) * std::min(on.first, 1.0f);
            }
            const auto darkOf = [&](int k) {
                const Part& part = parts[k][places[i].part[k]];
                return float(part.sum / part.length);
            };
            const float dark = darkOf(0) + (darkOf(1) - darkOf(0)) * places[i].joined;
            const float share = _shareOf(dark, on, look);
            if (share <= 0.0f)
                continue;
            // One that begins in a shadow gets thin where that ends. Whether it is dark enough for a stroke is asked once for
            // all of it, or the grain of a faint tone would break it.
            const float here = smoothly(0.0f, 0.5f, _shareOf(on.soft, on, look, 0.0f) / share);
            // Fewer lines suit a lighter place: as if they were closer to each other in the picture than they are.
            const float some = std::pow(share, kFewer), fits = on.fits - std::log2(some), coarse = std::floor(fits);
            const float faded = smoothly(kFadeFrom, kFadeTo, fits - coarse);
            const float there = float(on.rank) > coarse ? 1.0f : float(on.rank) == coarse ? 1.0f - faded : 0.0f;
            // As much ink while every second line goes.
            const float even = std::exp2(coarse - fits) / (1.0f - 0.5f * faded);
            (*widths)[i] = std::max((*widths)[i], look.width * share / some * there * even * here * places[i].thin);
        }
    }

    // The texture that says the color of what a pixel sees, or null.
    const ColorPart* _textureAt(size_t pixel) const
    {
        const SurfaceTone::Place& place = _tone.places[pixel];
        const Look& look = *_lookOfInstance[size_t(place.instance)];
        if (look.palette >= 0 || look.pigment || look.material <= 0.0f)
            return nullptr;
        const ColorPart* const part = colorPartOf(_scene.instances()[size_t(place.instance)], place.triangle);
        return part && part->map ? part : nullptr;
    }

    // The color of what a pixel sees, before any light falls on it. That of a texture is mixed from what is so many pixels
    // around it.
    GfVec3f _colorAt(size_t pixel, float width) const
    {
        const SurfaceTone::Place& place = _tone.places[pixel];
        const Look& look = *_lookOfInstance[size_t(place.instance)];
        if (look.palette >= 0)
            return GfVec3f(1.0f);  // It goes by the light alone.
        if (look.pigment)
            return *look.pigment;
        const ColorPart* const texture = _textureAt(pixel);
        const GfVec3f color = texture ? _onTexture(pixel, *texture, width, [&](const GfVec2d& where, double values) {
                                            return texture->map->at(where, values);
                                        })
                                      : colorOf(_scene.instances()[size_t(place.instance)], place.triangle);
        return _shared(color, look);
    }
    // As much of a color as the material counts.
    static GfVec3f _shared(const GfVec3f& color, const Look& look)
    {
        return GfVec3f(1.0f) + (color - GfVec3f(1.0f)) * look.material;
    }

    // What `read` says of the place on a texture that a pixel sees, and of how many of its values so many pixels are wide. From
    // the side a pixel sees more of a surface than from the front, and here at most so many times as much.
    template <class Read>
    GfVec3f _onTexture(size_t pixel, const ColorPart& texture, float width, Read&& read, double mostTurned = 1e9) const
    {
        const SurfaceTone::Place& place = _tone.places[pixel];
        const Instance& instance = _scene.instances()[size_t(place.instance)];
        const GfVec3i& corners = instance.mesh->triangles()[size_t(place.triangle)];
        const GfVec3d a = instance.point(corners[0]), u = instance.point(corners[1]) - a, v = instance.point(corners[2]) - a;
        const GfVec3d world = instance.transform.Transform(GfVec3d(place.own)), normal = GfCross(u, v);
        const double area2 = normal.GetLengthSq();
        if (!(area2 > 0.0))
            return texture.map->mean();
        const double second = std::clamp(GfDot(GfCross(world - a, v), normal) / area2, 0.0, 1.0);
        const double third = std::clamp(GfDot(GfCross(u, world - a), normal) / area2, 0.0, 1.0);
        const GfVec2f* const at = texture.coordinates + 3 * size_t(place.triangle);
        const GfVec2d first(at[0]), alongU = GfVec2d(at[1]) - first, alongV = GfVec2d(at[2]) - first;
        // How many values of the texture are in a pixel, from the side as from the front.
        GfVec3d right, up;
        _stepsAt(int(pixel % size_t(_tone.width)), int(pixel / size_t(_tone.width)), world, &right, &up);
        const double onMap = std::abs(alongU[0] * alongV[1] - alongU[1] * alongV[0]) * texture.map->density();
        const double front = _pixel * (_isParallel ? 1.0 : std::abs(double(_slopes[pixel].z)));
        const double values = onMap / std::sqrt(area2) * std::min(GfCross(right, up).GetLength(), mostTurned * front * front);
        return read(first + alongU * second + alongV * third, std::sqrt(values) * double(width));
    }

    // The one of the few colors of the ground that what a pixel sees has.
    GfVec3f _groundColorAt(size_t pixel) const
    {
        const ColorPart* const texture = _textureAt(pixel);
        if (!texture)
            return _colorAt(pixel, 0.0f);
        const Look& look = *_lookOfInstance[size_t(_tone.places[pixel].instance)];
        const float width = (look.hasStrokes ? kGroundBelow : kGroundColor) * look.spacing;
        const GfVec3f color = _onTexture(pixel, *texture, width, [&](const GfVec2d& place, double values) {
            return texture->map->mostAt(place, values);
        }, look.hasStrokes ? kGroundTurned : 1e9);
        return _shared(color, look);
    }

    // Whether the material has another color on the other one of two triangles beside each other. Where a texture changes its
    // color is no border: that is for strokes to find.
    bool _isOtherColor(size_t one, size_t other) const
    {
        const ColorPart* const a = _textureAt(one);
        const ColorPart* const b = _textureAt(other);
        return a || b ? !a || !b || a->map != b->map : _colorAt(one, 0.0f) != _colorAt(other, 0.0f);
    }

    // That in a light from 0 to 1: see litPaint().
    static GfVec3f _lit(const GfVec3f& color, float light) { return litPaint(color, light); }

    // Which way a stroke goes at a pixel of the picture, to one side or the other.
    GfVec2f _wayAt(size_t pixel) const
    {
        const int x = int(pixel % size_t(_tone.width)), y = int(pixel / size_t(_tone.width));
        const Look& look = *_lookOf(x, y);
        const SurfaceTone::Place& place = _tone.places[pixel];
        GfVec3d right, up;
        _stepsAt(x, y, _worldAt(x, y), &right, &up);
        right = look.fromWorld.TransformDir(right);
        up = look.fromWorld.TransformDir(up);
        const bool isCurved = _isCurved(place, look);
        if (!isCurved && look.hasRest)
        {
            const ToRest toRest = _toRest(place, look);
            right = toRest.direction(right);
            up = toRest.direction(up);
        }
        const double steps = std::max(right.GetLength(), up.GetLength());
        // Where a plane hardly cuts a surface, the next one does.
        for (int axis = 0; axis < (isCurved ? 1 : 2); ++axis)
        {
            const GfVec3d slope = isCurved ? _numberAt(place, look, 0).slope : look.axes[axis];
            const GfVec2d across(GfDot(right, slope), GfDot(up, slope));
            const double length = across.GetLength();
            if (length > 0.1 * steps * slope.GetLength() || (axis == 1 && length > 0.0))
                return GfVec2f(float(-across[1] / length), float(across[0] / length));
        }
        return GfVec2f(1.0f, 0.0f);
    }

    // For each pixel of what is painted: how far it is to where that ends, has an edge or another color.
    bool _findRoom(const std::function<bool()>& cancelled, Field* room) const
    {
        Field inside(_tone.width, _tone.height, -1.0f);
        if (!_forRows(_tone.height, cancelled, [&](int y) {
                for (int x = 0; x < _tone.width; ++x)
                {
                    const Look* const look = _lookOf(x, y);
                    if (!look || !look->isOfPaint)
                        continue;
                    const SurfaceTone::Place& own = _tone.at(x, y);
                    bool isIn = true;
                    for (const auto [dx, dy] : {std::pair(1, 0), std::pair(-1, 0), std::pair(0, 1), std::pair(0, -1)})
                    {
                        if (x + dx < 0 || y + dy < 0 || x + dx >= _tone.width || y + dy >= _tone.height)
                            continue;
                        const SurfaceTone::Place& other = _tone.at(x + dx, y + dy);
                        isIn = isIn && _goesOn(x, y, x + dx, y + dy) && GfDot(own.normal, other.normal) > kPaintEdge &&
                               (own.triangle == other.triangle ||
                                !_isOtherColor(_indexOf(x, y), _indexOf(x + dx, y + dy)));
                    }
                    inside.set(x, y) = isIn ? 1.0f : -1.0f;
                }
            }))
            return false;
        *room = depthInside(inside, 0.0f);
        return true;
    }

    // Not where a picture is left unfinished.
    bool _hasGroundAt(int x, int y, const Look& look) const
    {
        return _outAt(GfVec2f(float(x) + 0.5f, float(y) + 0.5f)) <= (look.hasStrokes ? kGroundFinished : 1.0f);
    }

    // Fills what is painted with flat areas of a few tones for each color, so that nothing is open between strokes.
    bool _addGround(const Field& tone, const std::function<bool()>& cancelled, size_t* line, Strokes* strokes)
    {
        struct Color
        {
            GfVec3f color;
            std::vector<size_t> pixels;
            GfVec2i low{std::numeric_limits<int>::max()}, high{-1};
            int palette = -1, pigments = -1;
            int step = 1;  // the pixels along a side that its shapes have one number for
        };
        std::vector<GfVec3f> ground(_tone.places.size());
        if (!_forRows(_tone.height, cancelled, [&](int y) {
                for (int x = 0; x < _tone.width; ++x)
                    if (const Look* const look = _lookOf(x, y); look && look->hasGround && _hasGroundAt(x, y, *look))
                        ground[_indexOf(x, y)] = _groundColorAt(_indexOf(x, y));
            }))
            return false;
        std::map<std::tuple<float, float, float, bool, int, int>, Color> colors;
        Color* last = nullptr;
        for (int y = 0; y < _tone.height; ++y)
            for (int x = 0; x < _tone.width; ++x)
            {
                const Look* const look = _lookOf(x, y);
                if (!look || !look->hasGround || !_hasGroundAt(x, y, *look))
                    continue;
                const GfVec3f& color = ground[_indexOf(x, y)];
                const int step = look->hasStrokes && _finer[1] >= 1.0 ? kGroundStep : 1;
                if (!last || last->color != color || last->step != step || last->palette != look->palette ||
                    last->pigments != look->pigments)
                {
                    last = &colors[{color[0], color[1], color[2], look->hasStrokes, look->palette, look->pigments}];
                    last->color = color;
                    last->step = step;
                    last->palette = look->palette;
                    last->pigments = look->pigments;
                }
                last->pixels.push_back(_indexOf(x, y));
                last->low = GfVec2i(std::min(last->low[0], x), std::min(last->low[1], y));
                last->high = GfVec2i(std::max(last->high[0], x), std::max(last->high[1], y));
            }
        constexpr int kRoom = 4;  // around it, for what is beside its border
        struct Area
        {
            const Color* color;
            size_t light;  // the number of its color
            int tone, tones;
            std::vector<FillLayer> layers;
        };
        std::vector<Area> areas;
        std::vector<const Color*> each;
        for (const auto& one : colors)
        {
            const int palette = one.second.palette, tones = palette < 0 ? kGroundTones : int(_palettes[size_t(palette)].size());
            for (int k = 0; k < tones; ++k)
                areas.push_back({&one.second, each.size(), k, tones, {}});
            each.push_back(&one.second);
        }
        const auto boxOf = [&](const Color& color) {
            const GfVec2i low = color.low - GfVec2i(kRoom);
            return std::make_pair(low, color.high - low + GfVec2i(kRoom + 1));
        };
        const auto placeIn = [&](size_t pixel, const GfVec2i& low) {
            return GfVec2i(int(pixel % size_t(_tone.width)), int(pixel / size_t(_tone.width))) - low;
        };
        // The light of each color, without that of what is beside it.
        std::vector<Field> lights(each.size());
        if (!_forRows(int(each.size()), cancelled, [&](int i) {
                const auto box = boxOf(*each[size_t(i)]);
                Field light(box.second[0], box.second[1], 0.0f), share = light;
                for (const size_t pixel : each[size_t(i)]->pixels)
                {
                    const GfVec2i at = placeIn(pixel, box.first);
                    light.set(at[0], at[1]) = 1.0f - tone.values[pixel];
                    share.set(at[0], at[1]) = 1.0f;
                }
                light = blur(light, kGroundSoft * _scale);
                share = blur(share, kGroundSoft * _scale);
                for (const size_t pixel : each[size_t(i)]->pixels)
                {
                    const GfVec2i at = placeIn(pixel, box.first);
                    const float own = 1.0f - tone.values[pixel], mean = light.at(at[0], at[1]) / share.at(at[0], at[1]);
                    light.set(at[0], at[1]) = mean + (own - mean) * smoothly(0.5f * kGroundNoise, kGroundNoise, std::abs(own - mean));
                }
                lights[size_t(i)] = std::move(light);
            }))
            return false;
        if (!_forRows(int(areas.size()), cancelled, [&](int i) {
                Area& area = areas[size_t(i)];
                const Field& light = lights[area.light];
                const GfVec2i start = boxOf(*area.color).first;
                const auto isInTone = [&](size_t pixel) {
                    const GfVec2i at = placeIn(pixel, start);
                    return area.tone == 0 || light.at(at[0], at[1]) >= float(area.tone) / float(area.tones);
                };
                GfVec2i low(std::numeric_limits<int>::max()), high(-1);
                for (const size_t pixel : area.color->pixels)
                    if (isInTone(pixel))
                    {
                        const GfVec2i at = placeIn(pixel, GfVec2i(0));
                        low = GfVec2i(std::min(low[0], at[0]), std::min(low[1], at[1]));
                        high = GfVec2i(std::max(high[0], at[0]), std::max(high[1], at[1]));
                    }
                if (high[0] < 0)
                    return;
                const int step = area.color->step;
                const float finer = float(_scale) / float(step);
                low -= GfVec2i(kRoom * step);
                // The lowest tone is all that keeps the paper from showing, so it goes a bit over the border, which is
                // less of a larger pixel, and nothing is too small for it.
                const float beside = area.tone > 0 ? -1.0f : double(step) > _finer[1] ? -0.5f : -0.15f;
                Field shape((high[0] - low[0]) / step + kRoom + 1, (high[1] - low[1]) / step + kRoom + 1, beside);
                for (const size_t pixel : area.color->pixels)
                    if (isInTone(pixel))
                    {
                        const GfVec2i at = placeIn(pixel, low);
                        shape.set(at[0] / step, at[1] / step) += (1.0f - beside) / float(step * step);
                    }
                area.layers = fillShape(blur(shape, 0.8 * double(finer)), std::max(kFillEdge * finer, 1.0f),
                                        std::max(kGroundBrush * finer, 4.0f), 2.0f * finer,
                                        (area.tone > 0 ? 12.0 : 0.0) * double(finer) * double(finer),
                                        std::max(kFillSpacing * finer, 1.0f));
                for (FillLayer& layer : area.layers)
                {
                    layer.width *= float(step);
                    for (Border& border : layer.borders)
                        for (GfVec2f& p : border)
                            p = p * float(step) + GfVec2f(low);
                }
            }))
            return false;
        std::map<std::pair<int, float>, int> known;
        const float unit = float(1.0 / _finer[1]);
        for (const Area& area : areas)
            for (const FillLayer& layer : area.layers)
            {
                const float width = layer.width * unit;
                const auto [style, isNew] = known.emplace(std::make_pair(area.tone, width), -1);
                if (isNew)
                {
                    LineStyle flat;
                    flat.width = width;
                    style->second = _styles.addArea(flat, kGroundOrder + area.tone);
                }
                const size_t first = strokes->strokes.size();
                for (const Border& border : layer.borders)
                    _addArea(border, style->second, width, (*line)++, strokes);
                for (size_t i = first; i < strokes->strokes.size(); ++i)
                {
                    const int palette = area.color->palette;
                    strokes->strokes[i].color =
                        _mixedFrom(area.color->pigments, palette < 0 ? _lit(area.color->color, (float(area.tone) + 0.5f) / float(area.tones))
                                                                     : _palettes[size_t(palette)][size_t(area.tone)]);
                    strokes->strokes[i].isFilling = true;
                }
            }
        return true;
    }

    // For each pixel with cut paper the number of the part of its object that it is on, or -1. Two parts are where one covers
    // another and nothing that is seen joins them: two legs, or the trees of a wood that is one mesh.
    std::vector<int> _findParts() const
    {
        std::vector<int> parts(_tone.places.size(), -1);
        const auto rootOf = [&](int i) {
            while (parts[size_t(i)] != i)
                i = parts[size_t(i)] = parts[size_t(parts[size_t(i)])];
            return i;
        };
        for (int y = 0; y < _tone.height; ++y)
            for (int x = 0; x < _tone.width; ++x)
            {
                const Look* const look = _lookOf(x, y);
                if (!look || !look->isOfPaper)
                    continue;
                const int i = int(_indexOf(x, y));
                parts[size_t(i)] = i;
                for (const GfVec2i& way : {GfVec2i(1, 0), GfVec2i(0, 1)})
                    if (_goesOn(x, y, x - way[0], y - way[1]))
                    {
                        const int a = rootOf(i), b = rootOf(i - way[0] - way[1] * _tone.width);
                        parts[size_t(std::max(a, b))] = std::min(a, b);
                    }
            }
        for (size_t i = 0; i < parts.size(); ++i)
            if (parts[i] >= 0)
                parts[i] = rootOf(int(i));
        return parts;
    }

    // Finds the pieces of paper that surfaces are, and how they lie on each other, and cuts them.
    bool _cutPaper(bool wantsShapes, const std::function<bool()>& cancelled, CutPaper* paper)
    {
        if (std::none_of(_looks.begin(), _looks.end(), [](const auto& one) { return one.second.isOfPaper; }))
            return true;
        PaperView view;
        view.width = _tone.width;
        view.height = _tone.height;
        view.finer = _finer;
        view.start = GfVec2d(_margin) - GfCompMult(_origin, _finer);
        view.pieces.assign(_tone.places.size(), -1);
        view.light.assign(_tone.places.size(), 0.0f);
        std::vector<GfVec3f> colors(_tone.places.size());
        if (!_forRows(_tone.height, cancelled, [&](int y) {
                for (int x = 0; x < _tone.width; ++x)
                    if (const Look* const look = _lookOf(x, y); look && look->isOfPaper)
                    {
                        colors[_indexOf(x, y)] = _groundColorAt(_indexOf(x, y));
                        view.light[_indexOf(x, y)] = 1.0f - _tone.dark.values[_indexOf(x, y)];
                    }
            }))
            return false;
        const std::vector<int> parts = _findParts();

        struct Piece
        {
            int instance, part;
            GfVec3f color;
            size_t pixels = 0;
        };
        // A part of an object that is seen by itself: the rest does not go on beside it.
        struct Thing
        {
            int instance;
            double away = 0.0;
            size_t pixels = 0;
            std::vector<int> pieces;
        };
        std::vector<Piece> pieces;
        std::vector<Thing> things;
        std::map<int, int> thingOf;
        std::map<std::tuple<int, float, float, float>, int> known;
        double least = 0.0;
        for (size_t i = 0, last = 0; i < view.pieces.size(); ++i)
        {
            const int instance = _tone.places[i].instance;
            if (instance < 0 || !_lookOfInstance[size_t(instance)] || !_lookOfInstance[size_t(instance)]->isOfPaper)
                continue;
            const int before = view.pieces[last];
            int piece = before;
            if (before < 0 || pieces[size_t(before)].part != parts[i] || pieces[size_t(before)].color != colors[i])
            {
                const auto [found, isNew] =
                    known.emplace(std::make_tuple(parts[i], colors[i][0], colors[i][1], colors[i][2]), int(pieces.size()));
                piece = found->second;
                if (isNew)
                {
                    pieces.push_back({instance, parts[i], colors[i]});
                    const auto [thing, isFirst] = thingOf.emplace(parts[i], int(things.size()));
                    if (isFirst)
                        things.push_back({instance, {}});
                    things[size_t(thing->second)].pieces.push_back(piece);
                    least = std::max(least, double(_lookOfInstance[size_t(instance)]->spacing));
                }
            }
            view.pieces[i] = piece;
            last = i;
            ++pieces[size_t(piece)].pixels;
            Thing& thing = things[size_t(thingOf[parts[i]])];
            thing.away += double(std::abs(_slopes[i].z));
            ++thing.pixels;
        }
        if (pieces.empty())
            return true;

        // Where two objects meet one of them mostly covers the other: then one is nearer by more than either of them gets
        // nearer there. Where they only touch nothing is said.
        std::map<std::pair<int, int>, float> over;
        for (int y = 0; y < _tone.height; ++y)
            for (int x = 0; x < _tone.width; ++x)
                for (const GfVec2i& way : {GfVec2i(1, 0), GfVec2i(0, 1)})
                {
                    const int toX = x + way[0], toY = y + way[1];
                    if (toX >= _tone.width || toY >= _tone.height)
                        continue;
                    const int a = view.pieces[_indexOf(x, y)], b = view.pieces[_indexOf(toX, toY)];
                    if (a < 0 || b < 0 || pieces[size_t(a)].part == pieces[size_t(b)].part)
                        continue;
                    const Slope &one = _slopes[_indexOf(x, y)], &other = _slopes[_indexOf(toX, toY)];
                    const float up = one.x * float(way[0]) + one.y * float(way[1]), otherUp = other.x * float(way[0]) + other.y * float(way[1]);
                    const float size = float(_pixel) * (_isParallel ? 1.0f : std::max(std::abs(one.z), std::abs(other.z)));
                    const float slack = 2.0f * size + 0.5f * (std::abs(up) + std::abs(otherUp)), change = other.z - one.z;
                    const float much = change > std::max(up, otherUp) + slack   ? 1.0f
                                       : change < std::min(up, otherUp) - slack ? -1.0f
                                                                                : 0.0f;
                    const int first = thingOf[pieces[size_t(a)].part], second = thingOf[pieces[size_t(b)].part];
                    if (much != 0.0f)
                        over[{std::min(first, second), std::max(first, second)}] += first < second ? much : -much;
                }
        std::vector<float> away;
        for (const Thing& thing : things)
            away.push_back(float(thing.away / double(std::max(thing.pixels, size_t(1)))));
        std::vector<PaperPiece> cut;
        std::vector<int> placeOf(pieces.size(), -1);
        const float unit = float(1.0 / _finer[1]);
        for (const int which : pileUp(away, over))
        {
            Thing& thing = things[size_t(which)];
            const Instance& instance = _scene.instances()[size_t(thing.instance)];
            const Look& look = *_lookOfInstance[size_t(thing.instance)];
            // The largest first: what is small lies on it.
            std::sort(thing.pieces.begin(), thing.pieces.end(), [&](int a, int b) {
                return std::make_pair(pieces[size_t(b)].pixels, a) < std::make_pair(pieces[size_t(a)].pixels, b);
            });
            const GfVec3d middle = instance.transform.Transform(instance.mesh->bounds().GetMidpoint());
            const GfVec4d clip = GfVec4d(middle[0], middle[1], middle[2], 1.0) * (_frame.view * _frame.projection);
            GfVec2f anchor(0.0f);
            if (clip[3] > 0.0)
                for (int k = 0; k < 2; ++k)
                    anchor[k] = float(std::clamp((clip[k] / clip[3] * 0.5 + 0.5) * double(_frame.window.GetSize()[k]), -1e6, 1e6)) +
                                float(_frame.window.GetMin()[k]);
            for (const int piece : thing.pieces)
            {
                placeOf[size_t(piece)] = int(cut.size());
                PaperPiece one;
                one.object = thing.instance;
                one.spacing = look.spacing * unit;
                one.shadow = look.shadow;
                one.curl = look.curl;
                one.scale = float(_styles.scale());
                one.anchor = anchor;
                // The same however many pieces there are, or the grain would change.
                one.key = scramble(uint32_t(instance.mesh->placement.primId)) + uint32_t(instance.index);
                for (int k = 0; k < 3; ++k)
                    one.key = scramble(one.key + uint32_t(std::lround(std::clamp(pieces[size_t(piece)].color[k], 0.0f, 1.0f) * 255.0f)));
                for (int sheet = 0; sheet < look.sheets; ++sheet)
                    one.colors.push_back(look.palette >= 0 ? _palettes[size_t(look.palette)][size_t(sheet)]
                                                           : _onPaper(pieces[size_t(piece)].color, sheet, look.sheets));
                cut.push_back(std::move(one));
            }
        }
        for (int& piece : view.pieces)
            piece = piece < 0 ? -1 : placeOf[size_t(piece)];
        if (pieces.size() > 1)
            joinSpecks(cut, least * least, &view);
        return cutPaper(view, cut, _styles.paper(), _frame.width, _frame.height, _frame.window, wantsShapes, cancelled, paper);
    }

    // The color of the paper for one of so many tones of a color, from the darkest on. Dyed paper is never as dark as paint in a shadow.
    static GfVec3f _onPaper(const GfVec3f& color, int sheet, int sheets)
    {
        const float light = sheets > 1 ? float(sheet) / float(sheets - 1) : 1.0f;
        const GfVec3f cool(0.27f, 0.3f, 0.4f), warm(1.0f, 0.98f, 0.94f);
        GfVec3f out;
        for (int k = 0; k < 3; ++k)
            out[k] = std::clamp(std::max(color[k], 0.012f) * (cool[k] + (warm[k] - cool[k]) * std::pow(light, 1.3f)), 0.0f, 0.93f);
        return out;
    }

    // A stroke of a brush, in pixels that are looked at.
    struct Dragged
    {
        std::vector<GfVec2f> points;
        std::vector<size_t> pixels;  // that each point is in
        float width = 0.0f, light = 0.0f;
        GfVec3f color{1.0f};
    };

    // The mean light below a round brush, the least and the most of it, and how much the color of a texture changes there.
    struct Below
    {
        float mean = 0.0f, least = 1.0f, most = 0.0f, color = 0.0f;
    };
    Below _belowBrush(const Field& tone, const Spot& spot, float radius, bool hasColor = false) const
    {
        Below below;
        float count = 0.0f;
        const ColorPart* const texture = hasColor ? _textureAt(spot.pixel) : nullptr;
        const GfVec3f middle = texture ? _colorAt(spot.pixel, radius) : GfVec3f(0.0f);
        for (int j = -2; j <= 2; ++j)
            for (int i = -2; i <= 2; ++i)
            {
                const GfVec2i at = _pixelOf(spot.p + GfVec2f(float(i), float(j)) * (0.5f * radius));
                if (i * i + j * j > 5 || _tone.at(at[0], at[1]).instance != spot.instance)
                    continue;
                const float light = 1.0f - tone.at(at[0], at[1]);
                below.mean += light;
                below.least = std::min(below.least, light);
                below.most = std::max(below.most, light);
                count += 1.0f;
                if (!texture)
                    continue;
                if (const ColorPart* const other = _textureAt(_indexOf(at[0], at[1])); other && other->map == texture->map)
                    below.color = std::max(below.color, differenceOf(_colorAt(_indexOf(at[0], at[1]), radius), middle));
            }
        if (count == 0.0f)
            below.mean = below.least = below.most = 1.0f - tone.values[spot.pixel];
        else
            below.mean /= count;
        return below;
    }

    // The way from the border that is nearest to a place, and how much a stroke goes along that, from 0 to 1.
    struct Held
    {
        GfVec2f off{0.0f};
        float much = 0.0f;
    };
    Held _heldAt(const Field& room, const GfVec2f& p, float whole) const
    {
        Held held;
        const float free = room.sample(p);
        held.much = 1.0f - smoothly(kAlongBorder, kOffBorder, free / whole);
        if (!(held.much > 0.0f))
            return held;
        const float beside = std::max(0.3f * whole, 1.5f);
        held.off = GfVec2f(room.sample(p + GfVec2f(beside, 0.0f)) - room.sample(p - GfVec2f(beside, 0.0f)),
                           room.sample(p + GfVec2f(0.0f, beside)) - room.sample(p - GfVec2f(0.0f, beside))) / (2.0f * beside);
        held.much *= smoothly(kLeastSlope, kMostSlope, held.off.Normalize());
        return held;
    }
    // The stroke of a brush at a place, or none if that brush has nothing to do there. It goes the way of the surface to
    // both sides, until that ends or the light changes.
    Dragged _drag(const Field& tone, const Field& room, Spot spot, int brush) const
    {
        const Look& look = *_lookOfInstance[size_t(spot.instance)];
        const auto chance = [&](uint32_t what) { return float(unitOf(spot.id, what, 81u)); };
        const auto around = [&](uint32_t what, float much) { return 1.0f + much * (2.0f * chance(what) - 1.0f); };
        const bool isTouch = look.brush == PaintBrush::kTouches, isKnife = look.brush == PaintBrush::kKnife;
        // Touches are all over, however much detail there is.
        const float whole = look.sizes()[brush] * look.spacing, free = room.values[spot.pixel], detail = isTouch ? 0.0f : look.detail;
        const bool isLast = brush + 1 == kBrushes || detail <= 0.0f;
        Dragged stroke;
        float width = whole * around(1u, kWidthVariety);
        if (isLast)
            width = std::min(width, std::max(2.2f * free, 0.45f * whole));
        float grown = smoothly(1.0f, kStrokeGrows, spot.room);
        if (!isLast)
            grown *= smoothly(kRoomFrom, kRoomTo, free / width);
        if (_frame.settings.unfinished > 0.0f)
            grown *= 1.0f - smoothly(kFinished[brush][0], kFinished[brush][1], _outAt(spot.p));
        if (brush > 0 && !isTouch)
        {
            if (detail <= 0.0f)
                return stroke;
            const Below wide = _belowBrush(tone, spot, 0.7f * width, true);
            // 1 for the usual one.
            const float more = detail / kUsualMarkDetail;
            const float chances = std::pow(detail, std::log(kBrushChance[brush]) / std::log(kUsualMarkDetail));
            if (chance(2u) >= chances)
            {
                const auto called = [](float much) { return smoothly(1.0f - kCallGrows, 1.0f + kCallGrows, much); };
                const float change = std::max(wide.most - wide.least, wide.color * kStrokeTone / kStrokeColor);
                const float byTone = called(change * more / kBrushTone[brush]);
                const float byEnd = 1.0f - called(free / (kBrushEnd[brush] * std::min(more, 1.0f) * whole));
                grown *= 1.0f - (1.0f - byTone) * (1.0f - byEnd);
            }
        }
        // Small strokes along a border hold it, where wider ones leave it torn. Each goes along it or not, and where that
        // changes it is a dab, which has no way.
        bool isHeld = false;
        if (brush > 0 && isLast && !isTouch)
        {
            const float much = _heldAt(room, spot.p, whole).much * std::min(detail / kUsualMarkDetail, 1.0f);
            const float over = much - (0.25f + 0.5f * chance(7u));
            isHeld = over > 0.0f;
            if (much > 0.0f)
                grown *= smoothly(0.0f, kHoldGrows, std::abs(over));
        }
        // In all directions, so that it starts as a dab.
        width *= grown;
        if (width < 0.12f * whole)
            return stroke;
        // It stays as far from the border as it begins, which is where its side is on it or farther.
        const float keeps = std::max(room.sample(spot.p), 0.5f * width - 1.0f);
        if (isHeld)
        {
            const Held held = _heldAt(room, spot.p, whole);
            const GfVec2f p = spot.p + held.off * (keeps - room.sample(spot.p));
            const GfVec2i pixel = _pixelOf(p);
            if (const size_t at = _indexOf(pixel[0], pixel[1]); _isOnWith(spot.p, p) && room.values[at] > 0.0f)
            {
                spot.p = p;
                spot.pixel = at;
            }
        }
        const auto wayFrom = [&](size_t pixel, const GfVec2f& p, const GfVec2f& like) {
            GfVec2f way = _wayAt(pixel);
            if (const Held held = isHeld ? _heldAt(room, p, whole) : Held(); held.much > 0.0f)
                way = GfVec2f(-held.off[1], held.off[0]);
            return GfDot(way, like) < 0.0f ? -way : way;
        };
        const float light = _belowBrush(tone, spot, 0.25f * width).mean;
        const float mixed = kColorWidth * whole;
        const ColorPart* const texture = _textureAt(spot.pixel);
        stroke.color = _colorAt(spot.pixel, mixed);
        GfVec2f first = wayFrom(spot.pixel, spot.p, _wayAt(spot.pixel));
        const float turn = (isTouch ? kTouchWayVariety : isKnife ? kKnifeWayVariety : kWayVariety) * (2.0f * chance(3u) - 1.0f) * (isHeld ? 0.0f : 1.0f), c = std::cos(turn), s = std::sin(turn);
        first = GfVec2f(first[0] * c - first[1] * s, first[0] * s + first[1] * c) * (chance(4u) < 0.5f ? -1.0f : 1.0f);
        const float step = std::max(0.3f * width, 1.0f);
        const float steps = std::max(0.5f * (isTouch ? kTouchLength : isKnife ? kKnifeLength : kBrushLength) * width * around(5u, kLengthVariety) / step, 1.0f);
        const float least = (isLast ? 0.3f : kRoomFrom) * width;
        std::vector<GfVec2f> back;
        std::vector<size_t> backPixels;
        for (const bool isBack : {true, false})
        {
            GfVec2f here = spot.p, way = isBack ? -first : first;
            size_t at = spot.pixel;
            // How far inside of where it may go it is.
            const auto spare = [&](size_t pixel, bool isFirst) {
                const float inside = (room.values[pixel] - least) / least;
                if (isFirst)
                    return std::min(inside, 1.0f);
                const float byTone = (kStrokeTone - std::abs(1.0f - tone.values[pixel] - light)) / kStrokeTone;
                if (!texture)
                    return std::min(inside, byTone);
                const float off = differenceOf(_colorAt(pixel, mixed), stroke.color);
                return std::min({inside, byTone, (kStrokeColor - off) / kStrokeColor});
            };
            float spareHere = spare(at, true);
            for (int i = 0; float(i) < steps; ++i)
            {
                const GfVec2f along = wayFrom(at, here, way);
                // A hand does not follow at once.
                if (!isKnife || isHeld)
                    way = (way * 0.65f + along * 0.35f).GetNormalized();
                GfVec2f next = here + way * (step * std::min(steps - float(i), 1.0f));
                if (const Held held = isHeld ? _heldAt(room, next, whole) : Held(); held.much > 0.0f)
                    next += held.off * (held.much * std::clamp(keeps - room.sample(next), -0.25f * step, 0.25f * step));
                if (!_isOnWith(here, next))
                    break;
                GfVec2i pixel = _pixelOf(next);
                size_t to = _indexOf(pixel[0], pixel[1]);
                if (GfDot(_tone.places[at].normal, _tone.places[to].normal) < kStrokeEdge ||
                    !_isCloseAtRest(at, to, pixel - _pixelOf(here)))
                    break;
                const float spareThere = spare(to, i == 0);
                if (spareThere < 0.0f)
                {
                    // It ends just where it may go no farther, so its length changes bit by bit.
                    if (spareHere <= 0.0f)
                        break;
                    next = here + (next - here) * (spareHere / (spareHere - spareThere));
                    pixel = _pixelOf(next);
                    to = _indexOf(pixel[0], pixel[1]);
                }
                here = next;
                at = to;
                (isBack ? back : stroke.points).push_back(here);
                (isBack ? backPixels : stroke.pixels).push_back(at);
                if (spareThere < 0.0f)
                    break;
                spareHere = spare(at, false);
            }
            if (isBack)
            {
                stroke.points.assign(back.rbegin(), back.rend());
                stroke.pixels.assign(backPixels.rbegin(), backPixels.rend());
                stroke.points.push_back(spot.p);
                stroke.pixels.push_back(spot.pixel);
            }
        }
        stroke.width = width;
        // Painters are not that exact.
        stroke.light = std::clamp(light + (isKnife ? kKnifeToneVariety : kToneVariety) * look.variety * (chance(6u) - 0.5f), 0.0f, 1.0f);
        return stroke;
    }

    // Everything that is paint.
    bool _paint(const Field& tone, const std::function<bool()>& cancelled, size_t* line, Strokes* strokes)
    {
        if (std::none_of(_looks.begin(), _looks.end(), [](const auto& one) { return one.second.isOfPaint; }))
            return true;
        Field room;
        if (!_addGround(tone, cancelled, line, strokes) || !_findRoom(cancelled, &room))
            return false;
        for (int brush = 0; brush < (_frame.isRough ? kRoughBrushes : kBrushes); ++brush)
        {
            std::vector<Spot> spots;
            if (!_findSpots(cancelled, brush, &spots))
                return false;
            // By chance, and the same in every picture. Light over dark would be as painters do, but strokes that look alike
            // would change places all the time.
            std::sort(spots.begin(), spots.end(), [](const Spot& a, const Spot& b) {
                return std::tie(a.id, a.sheet, a.instance, a.pixel) < std::tie(b.id, b.sheet, b.instance, b.pixel);
            });
            std::vector<Dragged> dragged(spots.size());
            constexpr size_t kAtOnce = 64;
            if (!_forRows(int((spots.size() + kAtOnce - 1) / kAtOnce), cancelled, [&](int part) {
                    for (size_t i = size_t(part) * kAtOnce; i < std::min((size_t(part) + 1) * kAtOnce, spots.size()); ++i)
                        dragged[i] = _drag(tone, room, spots[i], brush);
                }))
                return false;
            for (size_t i = 0; i < spots.size(); ++i)
                if (dragged[i].points.size() > 1)
                    _addStroke(spots[i], dragged[i], brush, (*line)++, strokes);
        }
        return true;
    }

    // The color of one of the touches that look like a color together.
    static GfVec3f _pureOf(const GfVec3f& color, uint32_t id, float variety)
    {
        const float* const hue = kTouchColors[std::min(int(unitOf(id, 7u, 81u) * kTouchHues), kTouchHues - 1)];
        // A strong color goes as far as the light of a gray one.
        const float light = 0.3f * color[0] + 0.59f * color[1] + 0.11f * color[2];
        // None of the four may be less than nothing of a color, or together they would be lighter than it.
        GfVec3f pure;
        for (int k = 0; k < 3; ++k)
        {
            float most = 0.0f;
            for (const auto& one : kTouchColors)
                most = std::max({most, -one[k], one[k]});
            const float reach = std::min({kTouchPure * variety * 0.5f * (light + color[k]), color[k] / most, (1.0f - color[k]) / most});
            pure[k] = color[k] + hue[k] * std::max(reach, 0.0f);
        }
        return pure;
    }

    void _addStroke(const Spot& spot, const Dragged& dragged, int brush, size_t line, Strokes* strokes) const
    {
        const Look& look = *_lookOfInstance[size_t(spot.instance)];
        const Instance& instance = _scene.instances()[size_t(spot.instance)];
        const float unit = float(1.0 / _finer[1]);
        Stroke stroke{strokes->points.size(), 0, look.brushes[brush], line, false, false, false, {kEndPoint, kEndPoint}};
        stroke.flatStart = stroke.flatEnd = _styles.styles()[size_t(stroke.style)].flatEnds;
        stroke.brush = spot.id | 1u;
        stroke.isFilling = true;
        // No two strokes are mixed quite alike: some are warmer and some cooler.
        constexpr int kHues = 4;
        const GfVec3f hues[kHues] = {GfVec3f(1.0f), GfVec3f(1.12f, 0.98f, 0.86f), GfVec3f(0.9f, 1.0f, 1.14f),
                                     GfVec3f(1.08f, 1.06f, 1.02f)};
        const GfVec3f hue = hues[std::min(int(unitOf(spot.id, 7u, 81u) * kHues), kHues - 1)] * look.variety +
                            GfVec3f(1.0f - look.variety);
        const GfVec3f& color = dragged.color;
        const std::vector<GfVec3f>* const palette = look.palette < 0 ? nullptr : &_palettes[size_t(look.palette)];
        const size_t tone = palette ? std::min(size_t(dragged.light * float(palette->size())), palette->size() - 1) : 0;
        // Few colors stay as they are, but for how much of them is on the brush.
        const GfVec3f lit = palette ? (*palette)[tone] * (1.0f + kPaletteVariety * look.variety * (float(unitOf(spot.id, 7u, 81u)) - 0.5f))
                            : look.brush == PaintBrush::kTouches ? _pureOf(_lit(color, dragged.light), spot.id, look.variety)
                                                                 : GfCompMult(_lit(color, dragged.light), hue);
        stroke.color = _mixedFrom(look.pigments, GfVec3f(std::min(lit[0], 1.0f), std::min(lit[1], 1.0f), std::min(lit[2], 1.0f)));
        if (look.brush == PaintBrush::kTouches)
            stroke.mixColor = stroke.color;
        else if (!look.hasMixColor)
            stroke.mixColor = _mixedFrom(look.pigments, palette ? GfLerp(kPaletteMix, (*palette)[tone], (*palette)[std::min(tone + 1, palette->size() - 1)])
                                      : _lit(color, std::min(dragged.light + 0.17f, 1.0f)));
        float distance = 0.0f;
        for (size_t i = 0; i < dragged.points.size(); ++i)
        {
            const SurfaceTone::Place& place = _tone.places[dragged.pixels[i]];
            if (i > 0)
                distance += (dragged.points[i] - dragged.points[i - 1]).GetLength() * unit;
            StrokePoint point;
            point.p = _toPicture(dragged.points[i]);
            point.depth = place.depth;
            point.width = dragged.width * unit;
            point.part = dragged.width / (look.sizes()[brush] * look.spacing);
            point.distance = distance;
            point.primId = instance.mesh->placement.primId;
            point.instanceId = instance.index;
            point.elementId = instance.mesh->triangleFaces()[size_t(place.triangle)];
            const GfVec3d own = look.toOwn.Transform(GfVec3d(place.own));
            point.place = _placeOf(own, look.hasRest ? _toRest(place, look).place(own) : own, look);
            strokes->points.push_back(point);
        }
        stroke.end = strokes->points.size();
        strokes->strokes.push_back(stroke);
    }

    // What there is to see of painted surfaces, for the ids of a picture.
    void _findSeen(std::vector<SeenSurface>* seen) const
    {
        if (std::none_of(_looks.begin(), _looks.end(), [](const auto& one) { return one.second.isInColor(); }))
            return;
        seen->assign(size_t(_frame.width) * size_t(_frame.height), {});
        _forRows(_frame.height, nullptr, [&](int y) {
            for (int x = 0; x < _frame.width; ++x)
            {
                const GfVec2d at = GfCompMult(GfVec2d(x + 0.5, y + 0.5) - _origin, _finer) + GfVec2d(_margin);
                const int atX = int(std::floor(at[0])), atY = int(std::floor(at[1]));
                const bool isThere = atX >= 0 && atY >= 0 && atX < _tone.width && atY < _tone.height;
                const Look* const look = isThere ? _lookOf(atX, atY) : nullptr;
                if (!look || !look->isInColor())
                    continue;
                const SurfaceTone::Place& place = _tone.at(atX, atY);
                const Instance& instance = _scene.instances()[size_t(place.instance)];
                (*seen)[size_t(y) * size_t(_frame.width) + size_t(x)] = {
                    place.depth, instance.mesh->placement.primId, instance.index,
                    instance.mesh->triangleFaces()[size_t(place.triangle)]};
            }
        });
    }

    // How far a pixel is from the one before it that is on a grid of so many pixels, which is a power of 2. The grid is that
    // of the whole picture, so that a part of it has the same one.
    GfVec2i _offGrid(int x, int y, int step) const
    {
        return GfVec2i((x - _fine.window.GetMinX()) & (step - 1), (y - _fine.window.GetMinY()) & (step - 1));
    }
    bool _isOnGrid(int x, int y, int step) const { return _offGrid(x, y, step) == GfVec2i(0); }

    // Whether the light of a pixel may be guessed from that of another one on the same surface.
    bool _isAlike(int x, int y, int toX, int toY) const
    {
        return _goesOn(x, y, toX, toY) && GfDot(_tone.at(x, y).normal, _tone.at(toX, toY).normal) >= kStrokeTurn;
    }

    // For the pixels of a row that are painted, and on the fine grid alone: the mean of those around them on the coarse one,
    // if these are in even light. `isOpen` says which others there are, and `isGuessed` where there is such a mean.
    void _guessEven(int y, const std::vector<char>& isKnown, std::vector<char>* isOpen, std::vector<char>* isGuessed)
    {
        for (int x = 0; x < _tone.width; ++x)
        {
            const size_t at = _indexOf(x, y);
            const Look* const look = _lookOf(x, y);
            if (!look || !look->isInColor() || isKnown[at] || !_isOnGrid(x, y, kFine))
                continue;
            const GfVec2i off = _offGrid(x, y, kCoarse);
            float sum = 0.0f, least = 1.0f, most = 0.0f;
            bool isEven = true;
            for (const int toX : {x - off[0], x + off[0]})
                for (const int toY : {y - off[1], y + off[1]})
                {
                    isEven = isEven && _isAlike(x, y, toX, toY);
                    if (!isEven)
                        continue;
                    const float dark = _tone.dark.at(toX, toY);
                    sum += dark;
                    least = std::min(least, dark);
                    most = std::max(most, dark);
                }
            isEven = isEven && most - least < kEven;
            if (isEven)
                _tone.dark.set(x, y) = 0.25f * sum;
            (*(isEven ? isGuessed : isOpen))[at] = 1;
        }
    }

    // For the pixels of a row that may be filled and have no tone yet: the mean of those around them that are on the grid,
    // if they all are on one surface and well on one side of where it is filled. `isOpen` says which others there are.
    void _guess(int y, const std::vector<char>& isKnown, std::vector<char>* isOpen)
    {
        for (int x = 0; x < _tone.width; ++x)
        {
            const size_t at = _indexOf(x, y);
            const Look* const look = _lookOf(x, y);
            if (!look || !look->needsTone() || isKnown[at])
                continue;
            const GfVec2i off = _offGrid(x, y, kFine);
            float sum = 0.0f;
            int darker = 0, lighter = 0, known = 0;
            for (const int toX : {x - off[0], x + off[0]})
                for (const int toY : {y - off[1], y + off[1]})
                {
                    if (!_isAlike(x, y, toX, toY))
                        continue;
                    const float dark = _tone.dark.at(toX, toY), over = (look->isOfLight ? 1.0f - dark : dark) - look->filledFrom;
                    sum += dark;
                    ++known;
                    darker += over > kFillSure ? 1 : 0;
                    lighter += over < -kFillSure ? 1 : 0;
                }
            if (look->isInColor() ? known > 0 : darker == 4 || lighter == 4)
                _tone.dark.set(x, y) = sum / float(known);
            else
                (*isOpen)[at] = 1;
        }
    }

    // Whether something as wide as that is well inside of what is filled there.
    bool _isCovered(size_t pixel, float width) const
    {
        return !_filled.empty() && _filled[pixel] > 0.5f * width + 2.0f * float(_scale);
    }

    // The tone of the pixels that are to be filled from some tone on, as the mean of what is around each on the same
    // surface. It goes along the rows and then along the columns, and stops where the surface ends or has an edge.
    bool _smoothed(const std::function<bool()>& cancelled, Field* tone) const
    {
        const int width = _tone.width, height = _tone.height, reach = std::max(int(std::ceil(kFillSoft * _scale)) - 1, 1);
        const auto isOne = [&](int x, int y, int toX, int toY) {
            return _goesOn(x, y, toX, toY) && GfDot(_tone.at(x, y).normal, _tone.at(toX, toY).normal) > kStrokeTurn;
        };
        *tone = _tone.dark;
        for (const bool isUp : {false, true})
        {
            const Field from = *tone;
            const int length = isUp ? height : width;
            if (!_forRows(isUp ? width : height, cancelled, [&](int across) {
                    const auto indexOf = [&](int i) { return isUp ? _indexOf(across, i) : _indexOf(i, across); };
                    // Where each run of pixels ends that see one surface.
                    std::vector<int> ends(static_cast<size_t>(length));
                    for (int i = length; i-- > 0;)
                        ends[size_t(i)] = i + 1 < length && (isUp ? isOne(across, i, across, i + 1) : isOne(i, across, i + 1, across))
                                              ? ends[size_t(i) + 1]
                                              : i + 1;
                    for (int begin = 0; begin < length; begin = ends[size_t(begin)])
                    {
                        const Look* const look = isUp ? _lookOf(across, begin) : _lookOf(begin, across);
                        if (!look || !look->needsTone())
                            continue;
                        const int end = ends[size_t(begin)];
                        for (int i = begin; i < end; ++i)
                        {
                            float sum = 0.0f, weights = 0.0f;
                            for (int j = std::max(i - reach, begin); j < std::min(i + reach + 1, end); ++j)
                            {
                                const float weight = float(reach + 1 - std::abs(j - i));
                                sum += weight * from.values[indexOf(j)];
                                weights += weight;
                            }
                            tone->values[indexOf(i)] = sum / weights;
                        }
                    }
                }))
                return false;
        }
        return true;
    }

    // Fills what is dark enough for it. Objects with the same pen have their areas as one.
    bool _fill(const Field& tone, const std::function<bool()>& cancelled, size_t* line, Strokes* strokes)
    {
        _filled.assign(_tone.places.size(), 0.0f);
        std::map<int, float> spacings;  // of each pen that fills something
        for (const auto& [instance, look] : _looks)
            if (look.isFilled())
            {
                float& spacing = spacings.emplace(look.style, look.spacing).first->second;
                spacing = std::max(spacing, look.spacing);
            }
        constexpr float kNowhere = -2.0f;
        struct Area
        {
            int pen;
            float spacing;
            double least;
            Field inked, shape;
        };
        std::vector<Area> areas;
        Field all(_tone.width, _tone.height, kNowhere);  // what is filled by any pen
        for (const auto& one : spacings)
        {
            const int pen = one.first;
            const double side = kFillLeast * double(one.second);
            Field inked(_tone.width, _tone.height, kNowhere);
            if (!_forRows(_tone.height, cancelled, [&](int y) {
                    for (int x = 0; x < _tone.width; ++x)
                        if (const Look* const look = _lookOf(x, y); look && look->style == pen && look->isFilled())
                        {
                            const float dark = tone.at(x, y);
                            inked.set(x, y) = (look->isOfLight ? 1.0f - dark : dark) - look->filledFrom;
                        }
                }))
                return false;
            Field shape = withoutSpecks(inked, side * side);
            for (size_t i = 0; i < all.values.size(); ++i)
                if (inked.values[i] != kNowhere)
                    all.values[i] = shape.values[i];
            areas.push_back({pen, one.second, side * side, std::move(inked), std::move(shape)});
        }
        Field free;
        if (_widestGap > 0.0f && !_findGaps(all, cancelled, &free))
            return false;
        for (Area& area : areas)
        {
            const int pen = area.pen;
            const float spacing = area.spacing;
            const double least = area.least;
            const Field& inked = area.inked;
            Field& shape = area.shape;
            // How far it is to where something is left open. Lines do not grow into the end of an object or into a gap.
            Field closed = shape;
            for (size_t i = 0; i < closed.values.size(); ++i)
                if (inked.values[i] == kNowhere)
                    closed.values[i] = 1.0f;
            const Field depth = depthInside(closed, 0.0f);
            for (size_t i = 0; i < _filled.size(); ++i)
                if (inked.values[i] != kNowhere)
                    _filled[i] = depth.values[i];
            if (!free.values.empty())
                for (size_t i = 0; i < _filled.size(); ++i)
                    if (shape.values[i] >= 0.0f && free.values[i] < kNoGap)
                    {
                        // As flat as a tone is, or the border between the two would not be where the gap ends.
                        shape.values[i] = std::min(shape.values[i], 0.05f * free.values[i]);
                        if (free.values[i] < 0.0f)
                            _filled[i] = kNoGap;
                    }
            // A gap can leave crumbs of what was large enough, which are paper, too. A small gap is not a speck to be filled.
            if (!free.values.empty())
            {
                const Field large = withoutSpecks(shape, least);
                for (size_t i = 0; i < shape.values.size(); ++i)
                    if (shape.values[i] >= 0.0f && large.values[i] < 0.0f)
                    {
                        shape.values[i] = large.values[i];
                        _filled[i] = kNoGap;
                    }
            }

            LineStyle paint = steady(_styles.styles()[size_t(pen)]);
            const float edge = std::max(kFillEdge * float(_scale), 1.0f), brush = std::max(kFillBrush * spacing, 4.0f);
            const bool isInk = paint.medium == Medium::kInk;
            const float overlap = std::max((isInk ? kFillOverlap : kSoftOverlap) * brush, 1.0f);
            for (const FillLayer& layer : fillShape(shape, edge, brush, overlap, 0.5 * least,
                                                    std::max(kFillSpacing * float(_scale), 1.0f), isInk ? 1.0f : overlap))
            {
                if (cancelled && cancelled())
                    return false;
                if (layer.borders.empty())
                    continue;
                // A medium takes the width of its brush from the style.
                paint.width = layer.width * float(1.0 / _finer[1]);
                const int style = _styles.addArea(paint, kOrder);
                for (const Border& border : layer.borders)
                    _addArea(border, style, paint.width, (*line)++, strokes);
            }
        }
        return true;
    }

    // The slope of what a pixel sees, a little further in a direction, or as far as the same object goes there.
    Slope _slopeInside(size_t pixel, const GfVec2i& way) const
    {
        const int x = int(pixel % size_t(_tone.width)), y = int(pixel / size_t(_tone.width));
        const float length = std::hypot(float(way[0]), float(way[1]));
        for (float in = kInside * float(_scale); in >= 1.0f; in *= 0.5f)
        {
            const int toX = x + int(std::lround(float(way[0]) / length * in));
            const int toY = y + int(std::lround(float(way[1]) / length * in));
            if (toX >= 0 && toY >= 0 && toX < _tone.width && toY < _tone.height &&
                _tone.places[_indexOf(toX, toY)].instance == _tone.places[pixel].instance)
                return _slopes[_indexOf(toX, toY)];
        }
        return _slopes[pixel];
    }

    // Whether what one pixel sees is in front of what another one near it sees, which is not the same surface. Where they
    // touch it is the one that is seen less from the side: that is a thing, and the other is the ground that it stands on.
    bool _isBefore(size_t one, size_t other, const GfVec2i& off) const
    {
        // At its end something round is as steep as can be, which says nothing. A little further in it does.
        Slope a = _slopeInside(one, -off), b = _slopeInside(other, off);
        a.z = _slopes[one].z;
        b.z = _slopes[other].z;
        const float dx = float(off[0]), dy = float(off[1]);
        const float size = float(_pixel) * (_isParallel ? 1.0f : std::max(std::abs(a.z), std::abs(b.z)));
        const float slack = 2.0f * size + std::abs(a.x * dx + a.y * dy) + std::abs(b.x * dx + b.y * dy);
        if (std::abs(a.z - b.z) > slack)
            return a.z > b.z;
        const float ofOne = std::hypot(a.x, a.y), ofOther = std::hypot(b.x, b.y);
        return ofOne != ofOther ? ofOne < ofOther : _tone.places[one].instance > _tone.places[other].instance;
    }

    // For each pixel of something filled that lies behind something else that is: how much farther it is from the end of
    // that than the gap is wide. Below 0 in a gap, and kNoGap away from all.
    bool _findGaps(const Field& all, const std::function<bool()>& cancelled, Field* free) const
    {
        const auto isFilled = [&](int x, int y) { return all.at(x, y) >= 0.0f; };
        // The last pixels of what is in front.
        Field apart(_tone.width, _tone.height, 1.0f);
        if (!_forRows(_tone.height, cancelled, [&](int y) {
                for (int x = 0; x < _tone.width; ++x)
                {
                    const Look* const look = _lookOf(x, y);
                    if (!look || look->gap <= 0.0f || !isFilled(x, y))
                        continue;
                    for (const auto [dx, dy] : {std::pair(1, 0), std::pair(-1, 0), std::pair(0, 1), std::pair(0, -1)})
                    {
                        const int toX = x + dx, toY = y + dy;
                        if (toX >= 0 && toY >= 0 && toX < _tone.width && toY < _tone.height && _lookOf(toX, toY) &&
                            !_goesOn(x, y, toX, toY) && _isBefore(_indexOf(x, y), _indexOf(toX, toY), GfVec2i(dx, dy)))
                            apart.set(x, y) = -1.0f;
                    }
                }
            }))
            return false;
        const Field away = depthInside(apart, 0.0f);
        *free = Field(_tone.width, _tone.height, kNoGap);
        const int reach = int(std::ceil(_widestGap)) + 2;
        // All pixels around one that can count, the nearest first.
        struct Step
        {
            float length;
            int x, y;
        };
        std::vector<Step> steps;
        for (int dy = -reach; dy <= reach; ++dy)
            for (int dx = -reach; dx <= reach; ++dx)
                if (const float length = std::hypot(float(dx), float(dy)); length <= float(reach) + 0.5f)
                    steps.push_back({length, dx, dy});
        std::stable_sort(steps.begin(), steps.end(), [](const Step& a, const Step& b) { return a.length < b.length; });
        return _forRows(_tone.height, cancelled, [&](int y) {
            for (int x = 0; x < _tone.width; ++x)
            {
                if (!isFilled(x, y) || away.at(x, y) > float(reach))
                    continue;
                float& here = free->set(x, y);
                float under = 0.0f;
                for (const Step& step : steps)
                {
                    // From the middle of a pixel, whose end is half a pixel further.
                    const float length = step.length - 0.5f;
                    if (length - _widestGap >= std::min(here, 2.0f))
                        break;
                    const int atX = x + step.x, atY = y + step.y;
                    if (atX < 0 || atY < 0 || atX >= _tone.width || atY >= _tone.height || apart.at(atX, atY) > 0.0f)
                        continue;
                    const Look& look = *_lookOf(atX, atY);
                    if (length - look.gap >= std::min(here, 2.0f))
                        continue;
                    const GfVec2f end(float(atX) + 0.5f, float(atY) + 0.5f), p(float(x) + 0.5f, float(y) + 0.5f);
                    if (!_isOnWith(end, p) && _isBefore(_indexOf(atX, atY), _indexOf(x, y), GfVec2i(-step.x, -step.y)))
                    {
                        here = length - look.gap;
                        under = look.under - length;
                    }
                }
                if (under > 0.0f)
                    here = under;
            }
        });
    }

    // A stroke of an area. It can go over several objects, and has the ids and the depth of each.
    void _addArea(const Border& border, int style, float width, size_t line, Strokes* strokes) const
    {
        Stroke stroke{strokes->points.size(), 0, style, line, true, false, false, {kEndPoint, kEndPoint}};
        const float unit = float(1.0 / _finer[1]);
        float distance = 0.0f;
        size_t known = _pixelWith(border.front(), _tone.places.size());
        for (size_t i = 0; i <= border.size(); ++i)
        {
            const GfVec2f& p = border[i % border.size()];
            if (i > 0)
                distance += (p - border[i - 1]).GetLength() * unit;
            known = _pixelWith(p, known);
            if (known == _tone.places.size())
                return;
            const SurfaceTone::Place& place = _tone.places[known];
            const Instance& instance = _scene.instances()[size_t(place.instance)];
            const Look& look = *_lookOfInstance[size_t(place.instance)];
            StrokePoint point;
            point.p = _toPicture(p);
            point.depth = place.depth;
            point.width = width;
            point.distance = distance;
            point.primId = instance.mesh->placement.primId;
            point.instanceId = instance.index;
            point.elementId = instance.mesh->triangleFaces()[size_t(place.triangle)];
            const GfVec3d own = look.toOwn.Transform(GfVec3d(place.own));
            point.place = _placeOf(own, look.hasRest ? _toRest(place, look).place(own) : own, look);
            strokes->points.push_back(point);
        }
        stroke.end = strokes->points.size();
        strokes->strokes.push_back(stroke);
    }

    // The pixel at a place that sees something with marks, or one beside it, or else `known`.
    size_t _pixelWith(const GfVec2f& p, size_t known) const
    {
        const GfVec2i at = _pixelOf(p);
        for (const auto [dx, dy] : {std::pair(0, 0), std::pair(1, 0), std::pair(-1, 0), std::pair(0, 1), std::pair(0, -1)})
        {
            const int x = at[0] + dx, y = at[1] + dy;
            if (x >= 0 && y >= 0 && x < _tone.width && y < _tone.height && _lookOf(x, y))
                return _indexOf(x, y);
        }
        return known;
    }

    // Finds how dark it is along a line, and cuts it into the pieces that leave a mark.
    void _addLine(const Line& whole, Strokes* strokes) const
    {
        const std::vector<Crossing*>& line = whole.on;
        const bool isRing = whole.isRing;
        for (Crossing* const crossing : line)
        {
            const float from = _tone.dark.values[_startOf(*crossing)], to = _tone.dark.values[_endOf(*crossing)];
            crossing->dark = from + (to - from) * crossing->part;
        }
        const Look& look = _lookOf(*line.front());
        const size_t count = line.size();
        std::vector<double> along(count, 0.0);
        for (size_t i = 1; i < count; ++i)
            along[i] = along[i - 1] + double((line[i]->p - line[i - 1]->p).GetLength());
        // The tone is that of a stretch of the line, as each pixel has looked at the light with few rays.
        std::vector<float> widths(count);
        const double soft = kSoft * _scale;
        for (size_t i = 0; i < count; ++i)
        {
            double sum = double(line[i]->dark), weights = 1.0;
            const auto take = [&](size_t j) {
                const double weight = 1.0 - std::abs(along[j] - along[i]) / soft;
                if (weight <= 0.0)
                    return false;
                sum += weight * double(line[j]->dark);
                weights += weight;
                return true;
            };
            for (size_t j = i; j-- > 0 && take(j);)
            {
            }
            for (size_t j = i + 1; j < count && take(j); ++j)
            {
            }
            line[i]->soft = float(sum / weights);
        }
        if (look.isOfStrokes)
            _hatch(whole, along, look, &widths);
        else
            for (size_t i = 0; i < count; ++i)
                widths[i] = _widthOf(line[i]->room, _shareOf(line[i]->soft, *line[i], look), look);
        const float thinnest = float(kThinnest * _scale);
        // Well inside of an area a line has nothing to add.
        const auto isThere = [&](size_t i) {
            return widths[i] >= thinnest && !_isCovered(line[i]->part < 0.5f ? _startOf(*line[i]) : _endOf(*line[i]), widths[i]);
        };
        size_t shift = 0;
        if (isRing)
        {
            while (shift + 1 < count && isThere(shift))
                ++shift;
            if (shift + 1 == count)
                shift = 0;  // all of it is there
        }
        std::vector<Point> points;
        // A ring has one place twice, which counts once when it is turned.
        const size_t steps = shift > 0 ? count - 1 : count;
        bool isWhole = isRing;
        const auto finish = [&](bool startsAtEdge, bool endsAtEdge) {
            _addMark(points, startsAtEdge, endsAtEdge, isWhole, look, strokes);
            points.clear();
        };
        bool startsAtEdge = !isRing;
        for (size_t k = 0; k < steps; ++k)
        {
            const size_t i = shift > 0 ? (k + shift) % steps : k;
            if (!isThere(i))
            {
                isWhole = false;
                finish(startsAtEdge, false);
                startsAtEdge = false;
                continue;
            }
            points.push_back({line[i]->p, widths[i], line[i]});
        }
        finish(startsAtEdge, !isRing);
    }

    // Whether a crossing is one of those that a mark keeps. They go by the pixels of the whole picture, so a part of it
    // has the same.
    bool _isKept(const Crossing& crossing) const
    {
        const int every = std::max(int(std::lround(kEvery * _scale)), 1);
        const int width = _tone.width;
        const int x = int(crossing.edge / 2 % uint64_t(width)), y = int(crossing.edge / 2 / uint64_t(width));
        const bool isUpright = crossing.edge % 2 == 1;
        const int at = isUpright ? x - _fine.window.GetMinX() : y - _fine.window.GetMinY();
        return at % every == 0;
    }

    void _addMark(const std::vector<Point>& all, bool startsAtEdge, bool endsAtEdge, bool isRing, const Look& look,
                  Strokes* strokes) const
    {
        if (all.size() < 2)
            return;
        double length = 0.0;
        for (size_t i = 1; i < all.size(); ++i)
            length += double((all[i].p - all[i - 1].p).GetLength());
        // What a filled area leaves of a line beside it can be shorter than it is wide, which is a blot.
        if (!_filled.empty() && !isRing)
        {
            float widest = 0.0f;
            for (const Point& point : all)
                widest = std::max(widest, point.width);
            if (length < kBlot * double(widest))
                return;
        }
        const bool isLoose = !startsAtEdge && !endsAtEdge && !isRing;
        if (length < std::max(kShortest * _scale, isLoose ? kShortestLoose * look.spacing : 0.0))
            return;
        std::vector<Point> points;
        for (size_t i = 0; i < all.size(); ++i)
            if (i == 0 || i + 1 == all.size() || _isKept(*all[i].on))
                if (points.empty() || (all[i].p - points.back().p).GetLengthSq() > 1e-6f)
                    points.push_back(all[i]);
        if (points.size() < 2)
            return;
        const size_t known = points.size();
        _fit(startsAtEdge, endsAtEdge, &points);
        if (points.size() < 2)
            return;
        const bool isClosed = isRing && points.size() == known && known > 3;
        if (isClosed)
            points.back() = points.front();

        const Instance& instance = _scene.instances()[size_t(_tone.at(_pixelOf(all[0].p)[0], _pixelOf(all[0].p)[1]).instance)];
        Stroke stroke{strokes->points.size(), 0, look.style, 0, isClosed, !isClosed, !isClosed, {kEndPoint, kEndPoint}};
        const float usual = look.width;
        const float unit = float(1.0 / _finer[1]);
        float distance = 0.0f;
        for (size_t i = 0; i < points.size(); ++i)
        {
            const Crossing& on = *points[i].on;
            if (i > 0)
                distance += (points[i].p - points[i - 1].p).GetLength() * unit;
            StrokePoint point;
            point.p = _toPicture(points[i].p);
            point.depth = on.depth;
            point.width = points[i].width * unit;
            point.part = points[i].width / usual;
            point.distance = distance;
            point.primId = instance.mesh->placement.primId;
            point.instanceId = instance.index;
            point.elementId = on.face;
            point.place = _placeOf(GfVec3d(on.own), GfVec3d(on.rest), look);
            strokes->points.push_back(point);
        }
        stroke.end = strokes->points.size();
        strokes->strokes.push_back(stroke);
    }

    // From the pixels that are looked at to those of the frame.
    GfVec2f _toPicture(const GfVec2f& p) const
    {
        return GfVec2f(float((double(p[0]) - _fine.window.GetMinX()) / _finer[0]),
                       float((double(p[1]) - _fine.window.GetMinY()) / _finer[1])) +
               GfVec2f(_frame.window.GetMin());
    }
    // Where a point of a mark is on its object at rest, for the grain of a medium, over how far away it is now.
    GfVec4d _placeOf(const GfVec3d& own, const GfVec3d& rest, const Look& look) const
    {
        const double away = _isParallel ? 1.0 : std::max(-look.toView.Transform(own)[2], 1e-9);
        return GfVec4d(rest[0], rest[1], rest[2], 1.0) / away;
    }

    // Whether a place in the picture is on the surface that another one near it is on.
    bool _isOnWith(const GfVec2f& on, const GfVec2f& p) const
    {
        if (p[0] < 0.0f || p[1] < 0.0f || p[0] >= float(_tone.width) || p[1] >= float(_tone.height))
            return false;
        const GfVec2i known = _pixelOf(on), pixel = _pixelOf(p), off = pixel - known;
        const Slope &slope = _slopes[_indexOf(known[0], known[1])], &other = _slopes[_indexOf(pixel[0], pixel[1])];
        if (_tone.at(pixel[0], pixel[1]).instance != _tone.at(known[0], known[1]).instance)
            return false;
        // As far as the two planes let one expect, which are different ones on something round.
        const float size = float(_pixel) * (_isParallel ? 1.0f : std::abs(slope.z));
        const float one = slope.x * float(off[0]) + slope.y * float(off[1]);
        const float two = other.x * float(off[0]) + other.y * float(off[1]);
        const float slack = 3.0f * size + 0.5f * (std::abs(one) + std::abs(two));
        const float change = other.z - slope.z;
        return change >= std::min(one, two) - slack && change <= std::max(one, two) + slack;
    }

    // Makes a mark end where its object does, on both sides of it: a wide line that runs into an outline at an angle
    // would stick out on one side, and leave paper on the other.
    void _fit(bool startsAtEdge, bool endsAtEdge, std::vector<Point>* points) const
    {
        std::vector<Point> fitted;
        const auto wayAt = [&](size_t i) {
            const size_t from = i > 0 ? i - 1 : 0, to = std::min(i + 1, points->size() - 1);
            return ((*points)[to].p - (*points)[from].p).GetNormalized();
        };
        const auto goOn = [&](const Point& end, const GfVec2f& way) {
            std::vector<Point> more;
            for (float along = 0.5f; along <= 1.5f * end.width + 1.0f; along += 1.0f)
            {
                Point next = end;
                next.p += way * along;
                if (!_fitAcross(end, way, &next))
                    break;
                more.push_back(next);
            }
            return more;
        };
        if (startsAtEdge)
        {
            fitted = goOn(points->front(), -wayAt(0));
            std::reverse(fitted.begin(), fitted.end());
        }
        for (size_t i = 0; i < points->size(); ++i)
        {
            Point point = (*points)[i];
            if (_fitAcross(point, wayAt(i), &point))
                fitted.push_back(point);
        }
        if (endsAtEdge)
        {
            const std::vector<Point> more = goOn(points->back(), wayAt(points->size() - 1));
            fitted.insert(fitted.end(), more.begin(), more.end());
        }
        *points = std::move(fitted);
    }

    // Narrows a point to what lies on the surface that `on` is on. False if nothing does.
    bool _fitAcross(const Point& on, const GfVec2f& way, Point* point) const
    {
        const GfVec2f side(-way[1], way[0]);
        const float half = 0.5f * point->width;
        // A dot may lie over a seam between two parts, but a line would go on in the middle of what the other part has.
        const auto isOn = [&](float aside) {
            const GfVec2f p = point->p + side * aside;
            const GfVec2i known = _pixelOf(on.p), pixel = _pixelOf(p);
            return _isOnWith(on.p, p) && _isCloseAtRest(_indexOf(known[0], known[1]), _indexOf(pixel[0], pixel[1]), pixel - known);
        };
        constexpr float kStep = 0.5f;
        const int steps = int(std::ceil(half / kStep));
        // The part of it that is on the surface and nearest to the middle.
        int from = 0;
        while (from <= steps && !isOn(std::min(float(from) * kStep, half)) && !isOn(-std::min(float(from) * kStep, half)))
            ++from;
        if (from > steps)
            return false;
        const float begin = std::min(float(from) * kStep, half);
        const float sign = isOn(begin) ? 1.0f : -1.0f;
        float low = sign * begin, high = sign * begin;
        while (high < half && isOn(std::min(high + kStep, half)))
            high = std::min(high + kStep, half);
        while (low > -half && isOn(std::max(low - kStep, -half)))
            low = std::max(low - kStep, -half);
        if (!(high - low > 0.0f))
            return false;
        point->p += side * (0.5f * (low + high));
        point->width = high - low;
        return true;
    }

    const Scene& _scene;
    const Frame& _frame;
    const std::vector<int>& _styleBases;
    StyleTable& _styles;
    Frame _fine;  // the one that is looked at, with a margin
    GfVec2d _finer{1.0, 1.0}, _origin{0.0, 0.0};
    double _scale = 1.0;  // pixels of it for each one of the settings
    double _widest = 0.0;
    float _widestGap = 0.0f;
    double _beyond = 0.0;  // half the length of a stroke, if there are any
    int _margin = 0, _layers = 0;
    std::map<int, Look> _looks;  // by the instance
    std::vector<std::vector<GfVec3f>> _palettes;  // each once
    std::vector<std::vector<GfVec3f>> _pigmentColors;  // each once
    std::vector<Pigments> _pigments;  // for each of them
    std::map<std::tuple<SdfPath, float, PaintBrush>, std::array<int, kBrushes>> _brushStyles;  // by the style, the spacing and the brush
    std::vector<const Look*> _lookOfInstance;
    SurfaceTone _tone;
    std::vector<Slope> _slopes;
    std::vector<float> _filled;  // how far it is from a pixel that is filled to one that is not. Empty if
                                // nothing is, and kNoGap in a gap, where no mark is to be
    std::vector<Rest> _rests;  // empty if nothing has one
    bool _isParallel = false;
    double _pixel = 0.0;
    GfVec3d _near{0.0}, _nearX{0.0}, _nearY{0.0}, _far{0.0}, _farX{0.0}, _farY{0.0};
};

}  // namespace

namespace {

// Whether no marks but paint and paper are in a scene. Lines are too thin to be found on fewer pixels than there are.
bool isAllPaint(const Scene& scene)
{
    const std::vector<Instance>& instances = scene.instances();
    return std::all_of(instances.begin(), instances.end(), [](const Instance& instance) {
        const MarkEdits& says = instance.mesh->placement.styles[size_t(instance.styles)].marks;
        return !says.marks || *says.marks == SurfaceMarks::kNone || isInColor(*says.marks);
    });
}

}  // namespace

bool addSurfaceMarks(const Scene& scene, const Frame& frame, double fineness, const std::vector<int>& styleBases,
                     const std::function<bool()>& cancelled, StyleTable* styles, Strokes* strokes, size_t* count,
                     std::vector<SeenSurface>* seen, CutPaper* paper, bool wantsShapes)
{
    *count = 0;
    if ((frame.settings.preview || frame.isRough) && isAllPaint(scene))
        fineness *= kPreviewFineness;
    if (!Marker(scene, frame, fineness, styleBases, styles).run(cancelled, strokes, count, seen, paper, wantsShapes))
        return false;
    scene.curvatures().endPicture();
    return true;
}

}  // namespace usdcc_npr
