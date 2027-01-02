// Marks on solid surfaces, without Hydra: how much ink there is, where it is, and what stays as it is.
#include "core/cutPaper.h"
#include "core/dotPattern.h"
#include "core/pigments.h"
#include "core/renderer.h"
#include "core/scene.h"
#include "core/surfaceTone.h"
#include "solids.h"

#include <pxr/base/gf/rotation.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <vector>

using namespace pxr;
using namespace usdcc_npr;

namespace {

const GfVec3d kAslant = GfVec3d(-0.8, 0.9, 1.0).GetNormalized();

// What the cases are about that go for all marks.
SurfaceMarks kind = SurfaceMarks::kEngraving;

MarkEdits marked(float spacing = 9.0f)
{
    MarkEdits marks;
    marks.marks = kind;
    marks.spacing = spacing;
    return marks;
}

// Each mesh has the next number as its id.
struct Things
{
    Scene scene;
    int count = 0;

    void add(const MeshInput& input, const MarkEdits& marks, const std::vector<GfMatrix4d>& instances = {GfMatrix4d(1.0)},
             const std::optional<float>& through = std::nullopt)
    {
        const auto mesh = std::make_shared<Mesh>();
        mesh->build(input);
        Placement placement;
        placement.instances = instances;
        placement.styles = {{}};
        placement.styles[0].marks = marks;
        placement.instanceStyles.assign(instances.size(), 0);
        placement.primId = count;
        placement.transmission = through;
        scene.setMesh(SdfPath("/Mesh" + std::to_string(count++)), mesh, placement);
        scene.applyEdits();
    }
};

// Marks alone, whose lengths are pixels of the picture.
Frame marksOnly(Frame frame, const GfVec3d& light = kAslant)
{
    frame.settings.styles.referenceHeight = 0.0f;
    frame.settings.styles.line.show = false;
    frame.settings.pickSurfaces = false;
    frame.settings.markLight = light;
    return frame;
}

Frame turned(Frame frame, double degrees)
{
    frame.view = GfMatrix4d().SetRotate(GfRotation(GfVec3d(0.2, 1, 0), degrees)) * frame.view;
    return frame;
}

Image draw(Scene* scene, const Frame& frame, RenderStats* stats = nullptr)
{
    Image image;
    RenderStats own;
    check(render(*scene, frame, kGoOn, &image, stats ? stats : &own), "a picture is drawn");
    return image;
}

std::string fileOf(Scene* scene, const Frame& frame)
{
    std::string svg;
    check(renderSvg(*scene, frame, kGoOn, &svg), "a file is made");
    return svg;
}

float inkAt(const Image& image, int x, int y) { return image.color[4 * (size_t(y) * size_t(image.width) + size_t(x)) + 3]; }

// The mean of the ink in the middle part of a picture, `part` of it to each side.
double inkOf(const Image& image, double part = 1.0)
{
    double sum = 0.0;
    size_t count = 0;
    for (int y = int(image.height * 0.5 * (1.0 - part)); y < int(image.height * 0.5 * (1.0 + part)); ++y)
        for (int x = int(image.width * 0.5 * (1.0 - part)); x < int(image.width * 0.5 * (1.0 + part)); ++x)
            sum += double(inkAt(image, x, y)), ++count;
    return sum / double(count);
}

// How much ink there is where the tone is 1.
double mostInk()
{
    return kind == SurfaceMarks::kDots ? 0.4 : kind == SurfaceMarks::kHatching ? 0.55 : kind == SurfaceMarks::kPaint || kind == SurfaceMarks::kPaper ? 1.01 : 0.86;
}

// The light by which an open place that looks this way has a tone.
GfVec3d lightFor(const GfVec3d& normal, double tone)
{
    const double facing = std::pow(std::max(0.66 - tone, 0.0) / 0.78, 1.25);
    return normal * facing +
           GfCross(normal, GfVec3d(0.1, 0.9, 0.2)).GetNormalized() * std::sqrt(1.0 - facing * facing);
}

// Its lines cover as much of a sheet as its tone says, however far apart they are and from wherever it is seen.
void testInk()
{
    const double tones[] = {0.35, 0.5, 0.66};
    for (const bool isParallel : {true, false})
        for (const float spacing : {5.0f, 9.0f, 20.0f})
            for (const double tilt : {0.0, 50.0, 75.0})
                for (const double tone : tones)
                {
                    const GfRotation turn(GfVec3d(1, 0.3, 0), tilt);
                    const GfVec3d normal = turn.TransformDir(GfVec3d(0, 0, 1));
                    Things things;
                    things.add(sheet(30.0f), marked(spacing), {GfMatrix4d().SetRotate(turn)});
                    const Frame frame = marksOnly(frameOf(360, 360, isParallel), lightFor(normal, tone));
                    const double ink = inkOf(draw(&things.scene, frame), 0.8);
                    const double due = 0.86 * std::pow(tone, 1.25);
                    // Lines that are thinner than a pixel can show are left out, which are more where they are close.
                    if (!isNear(ink, due, (spacing < 6.0f ? 0.1 : 0.05) * due + 0.01))
                        check(false, "tone " + text(tone) + " spacing " + text(spacing) + " tilt " + text(tilt) +
                                         (isParallel ? "" : " perspective") + ": " + text(ink) + " for " + text(due));
                }
    // A pale pen on a dark ground, and two layers.
    Things things;
    things.add(sheet(30.0f), marked());
    const Frame lit = marksOnly(frameOf(360, 360), GfVec3d(0, 0, 1)), dark = marksOnly(frameOf(360, 360), GfVec3d(1, 0, -1));
    check(inkOf(draw(&things.scene, lit)) == 0.0, "where all light falls is no ink");
    const double plain = inkOf(draw(&things.scene, dark), 0.8);
    MarkEdits pale = marked();
    pale.isOfLight = true;
    Things others;
    others.add(sheet(30.0f), pale);
    check(isNear(inkOf(draw(&others.scene, lit), 0.8), 0.86, 0.03), "marks of light are widest there");
    MarkEdits crossed = marked();
    crossed.isCrossed = true;
    Things both;
    both.add(sheet(30.0f), crossed);
    RenderStats one, two;
    draw(&things.scene, dark, &one);
    const double inkOfBoth = inkOf(draw(&both.scene, dark, &two), 0.8);
    check(two.surfaceMarks > one.surfaceMarks * 3 / 2, "crossed ones have a second layer where it is dark: " +
                                                           std::to_string(one.surfaceMarks) + ", " +
                                                           std::to_string(two.surfaceMarks));
    check(plain > 0.4 && inkOfBoth > 0.3, "and both have ink: " + text(plain) + ", " + text(inkOfBoth));
}

// Dots cover as much of a sheet as its tone says, too, however it is stretched.
void testDots()
{
    struct Turn
    {
        GfVec3d axis;
        double degrees;
        GfVec3d scale;
        bool isOwn;  // whether the points themselves are turned, and not the object with its axes
    };
    const GfVec3d one(1.0), across(1, 0.3, 0);
    // The one of 54.7 degrees looks along all three axes the same.
    const Turn turns[] = {{across, 0.0, one, false},          {across, 50.0, one, false},
                          {across, 75.0, one, false},         {across, 30.0, {-0.5, 3.0, 1.0}, false},
                          {across, 40.0, one, true},          {{1, -1, 0}, 54.7356, one, true},
                          {across, 75.0, one, true}};
    std::vector<double> all;
    for (const bool isParallel : {true, false})
        for (const float spacing : {5.0f, 9.0f, 20.0f})
            for (const Turn& turn : turns)
                for (const double tone : {0.2, 0.35, 0.5, 0.66})
                {
                    const GfRotation rotation(turn.axis, turn.degrees);
                    Things things;
                    const GfMatrix4d turned = GfMatrix4d().SetScale(turn.scale) * GfMatrix4d().SetRotate(rotation);
                    MeshInput input = sheet(60.0f);
                    if (turn.isOwn)
                        for (GfVec3f& p : input.points)
                            p = GfVec3f(turned.Transform(GfVec3d(p)));
                    things.add(input, marked(spacing), {turn.isOwn ? GfMatrix4d(1.0) : turned});
                    const GfVec3d light = lightFor(rotation.TransformDir(GfVec3d(0, 0, 1)), tone);
                    const double ink = inkOf(draw(&things.scene, marksOnly(frameOf(360, 360, isParallel), light)), 0.8);
                    const double due = 0.4 * std::pow(tone, 1.25);
                    all.push_back(ink / due);
                    // Few large dots are not spread as evenly as many small ones.
                    if (!isNear(ink, due, (spacing > 10.0f ? 0.16 : 0.12) * due))
                        check(false, "tone " + text(tone) + " spacing " + text(spacing) + " turned " + text(turn.degrees) +
                                         (turn.isOwn ? " in its own axes" : "") +
                                         (isParallel ? "" : " perspective") + ": " + text(ink) + " for " + text(due));
                }
    const auto [low, high] = std::minmax_element(all.begin(), all.end());
    check(*low > 0.8, "from " + text(*low) + " to " + text(*high) + " of the ink that is due");
    // Where it is lighter there are fewer of them, and those are smaller.
    double inks[2];
    size_t counts[2];
    for (const int i : {0, 1})
    {
        Things things;
        things.add(sheet(30.0f), marked(20.0f));
        RenderStats stats;
        const GfVec3d light = lightFor(GfVec3d(0, 0, 1), i ? 0.6 : 0.2);
        inks[i] = inkOf(draw(&things.scene, marksOnly(frameOf(360, 360), light), &stats));
        counts[i] = stats.surfaceMarks;
    }
    const double each = inks[0] / double(counts[0]) / (inks[1] / double(counts[1]));
    check(counts[0] * 5 < counts[1] * 3 && each < 0.7,
          "in the light are fewer and smaller ones: " + std::to_string(counts[0]) + " of " + std::to_string(counts[1]) +
              ", and " + text(each) + " of the size");
    // A pale pen on a dark ground. What says how lines lie does nothing here.
    const Frame lit = marksOnly(frameOf(360, 360), GfVec3d(0, 0, 1)), dark = marksOnly(frameOf(360, 360), GfVec3d(1, 0, -1));
    MarkEdits pale = marked();
    pale.isOfLight = true;
    Things things, others, more;
    things.add(sheet(30.0f), marked());
    others.add(sheet(30.0f), pale);
    MarkEdits lines = marked();
    lines.isCrossed = true;
    lines.axis = GfVec3f(1, 0, 0);
    more.add(sheet(30.0f), lines);
    check(inkOf(draw(&things.scene, lit)) == 0.0, "where all light falls is no ink");
    check(isNear(inkOf(draw(&others.scene, lit), 0.8), 0.4, 0.04), "marks of light are widest there");
    check(draw(&things.scene, dark).color == draw(&more.scene, dark).color, "they have no axis and no second layer");
}

// Strokes, too: the lighter it is, the fewer there are, and what is in a picture is as long as it should be.
void testStrokes()
{
    std::vector<double> all;
    for (const bool isParallel : {true, false})
        for (const float spacing : {5.0f, 9.0f, 20.0f})
            for (const double tilt : {0.0, 50.0, 75.0})
                for (const double tone : {0.2, 0.35, 0.5, 0.66})
                {
                    const GfRotation turn(GfVec3d(1, 0.3, 0), tilt);
                    Things things;
                    things.add(sheet(60.0f), marked(spacing), {GfMatrix4d().SetRotate(turn)});
                    const GfVec3d light = lightFor(turn.TransformDir(GfVec3d(0, 0, 1)), tone);
                    const double ink = inkOf(draw(&things.scene, marksOnly(frameOf(360, 360, isParallel), light)), 0.9);
                    const double due = mostInk() * std::pow(tone, 1.25);
                    all.push_back(ink / due);
                    if (!isNear(ink, due, 0.2 * due))
                        check(false, "tone " + text(tone) + " spacing " + text(spacing) + " tilt " + text(tilt) +
                                         (isParallel ? "" : " perspective") + ": " + text(ink) + " for " + text(due));
                }
    const auto [low, high] = std::minmax_element(all.begin(), all.end());
    check(*low > 0.75, "from " + text(*low) + " to " + text(*high) + " of the ink that is due");

    const auto marksOf = [](const MeshInput& input, const MarkEdits& marks, const Frame& frame, Image* image = nullptr) {
        Things things;
        things.add(input, marks);
        RenderStats stats;
        const Image drawn = draw(&things.scene, frame, &stats);
        if (image)
            *image = drawn;
        return stats.surfaceMarks;
    };
    // In the light there are fewer, and not only thinner ones.
    const auto countAt = [&](double tone) {
        return marksOf(sheet(30.0f), marked(), marksOnly(frameOf(360, 360), lightFor(GfVec3d(0, 0, 1), tone)));
    };
    const size_t light = countAt(0.2), dark = countAt(0.66);
    check(light * 7 < dark * 5, "in the light are fewer: " + std::to_string(light) + " of " + std::to_string(dark));
    const Frame unlit = marksOnly(frameOf(360, 360), GfVec3d(1, 0, -1));
    MarkEdits crossed = marked();
    crossed.isCrossed = true;
    const size_t plain = marksOf(sheet(30.0f), marked(), unlit), both = marksOf(sheet(30.0f), crossed, unlit);
    check(both > plain * 5 / 4, "crossed ones are more: " + std::to_string(plain) + ", " + std::to_string(both));

    Image image;
    // Where the tone goes to and fro over the faintest one within a stroke, that is one stroke and not some pieces of it.
    MeshInput waves;
    constexpr int kWaves = 240;
    for (int i = 0; i <= kWaves; ++i)
        for (const float y : {-2.5f, 2.5f})
        {
            const float x = 5.0f * float(i) / float(kWaves) - 2.5f;
            waves.points.push_back({x, y, 0.004f * std::sin(18.0f * x)});
        }
    for (int i = 0; i < kWaves; ++i)
    {
        waves.triangles.push_back({2 * i, 2 * i + 2, 2 * i + 3});
        waves.triangles.push_back({2 * i, 2 * i + 3, 2 * i + 1});
    }
    MarkEdits level = marked();
    level.axis = GfVec3f(0, 1, 0);
    const size_t pieces = marksOf(waves, level, marksOnly(frameOf(360, 360), lightFor(GfVec3d(0, 0, 1), 0.065)), &image);
    const double each = 360.0 * 360.0 * inkOf(image, 1.0) / double(std::max<size_t>(pieces, 1));
    check(pieces > 40 && each > 18.0, "a faint tone does not break them: " + std::to_string(pieces) + " with " + text(each) + " pixels");

    // A wall in the shadow beside one in the light: a stroke does not carry the shadow over the edge.
    MeshInput roof = quad({-1.5f, -1.5f, -0.68f}, {0, -1.5f, 0}, {0, 1.5f, 0}, {-1.5f, 1.5f, -0.68f});
    const MeshInput other = quad({0, -1.5f, 0}, {1.5f, -1.5f, -0.68f}, {1.5f, 1.5f, -0.68f}, {0, 1.5f, 0});
    for (const GfVec3i& triangle : other.triangles)
        roof.triangles.push_back(triangle + GfVec3i(int(roof.points.size())));
    for (const GfVec3f& p : other.points)
        roof.points.push_back(p);
    roof.triangleFaces.clear();
    // Turned within the object so that strokes on both go by the same axis, and nothing but the edge ends them.
    const GfRotation aside(GfVec3d(0, 1, 0), 36.87);
    for (GfVec3f& p : roof.points)
        p = GfVec3f(aside.TransformDir(GfVec3d(p)));
    Things house;
    house.add(roof, level, {GfMatrix4d().SetRotate(aside.GetInverse())});
    image = draw(&house.scene, marksOnly(frameOf(400, 400), GfVec3d(-1.0, 0.0, 0.9)));
    double sides[2] = {0.0, 0.0};
    for (int y = 80; y < 320; ++y)
        for (int x = 60; x < 340; ++x)
            sides[x > 200] += double(inkAt(image, x, y)) * (std::abs(x - 200) > 2) / (240.0 * 140.0);
    check(sides[0] < 0.002 && sides[1] > 0.1, "none goes over an edge into the light: " + text(sides[0]) + ", " + text(sides[1]));
    double beside = 0.0, away = 0.0;
    for (int y = 80; y < 320; ++y)
        for (int x = 0; x < 30; ++x)
        {
            beside += double(inkAt(image, 203 + x, y));
            away += double(inkAt(image, 270 + x, y));
        }
    check(isNear(beside / away, 1.0, 0.15), "and it is as dark beside the edge as elsewhere: " + text(beside / away));

    // One that looks along the axis at rest has strokes of the next one, however it is turned now.
    MeshInput turned = sheet(1.0f);
    turned.rest = turned.points;
    for (GfVec3f& p : turned.points)
        p = GfVec3f(p[0], 0.5f * p[1], 0.87f * p[1]);
    MarkEdits facing = marked();
    facing.axis = GfVec3f(0, 0, 1);
    const size_t atRest = marksOf(turned, facing, unlit);
    check(atRest > 20, "the next axis goes by how it is at rest: " + std::to_string(atRest));

    // Where a ball looks along the axis, the planes of it make rings. The strokes there go by the next axis, straight on.
    MarkEdits toCamera = marked();
    toCamera.axis = GfVec3f(0, 0, 1);
    marksOf(ball(120, 1.5), toCamera, unlit, &image);
    // Along a ring the ink of strokes on rings is all or nothing, and what goes straight crosses it often.
    int changes = 0;
    for (const double radius : {8.0, 12.0, 16.0, 20.0, 24.0})
        for (int i = 0; i < 360; ++i)
        {
            const auto isInk = [&](int degrees) {
                const double turn = GfDegreesToRadians(double(degrees));
                return inkAt(image, int(180 + radius * std::cos(turn)), int(180 + radius * std::sin(turn))) > 0.5f;
            };
            changes += isInk(i) != isInk(i + 1);
        }
    check(changes > 60, "no target where it looks along the axis: " + std::to_string(changes));

    // Lines all around it begin somewhere, and a stroke that goes over that place is one. With the camera on its side they
    // begin elsewhere.
    const Frame upright = marksOnly(frameOf(360, 360), GfVec3d(1, 0.3, 0.2));
    Frame onSide = upright;
    onSide.view = upright.view * GfMatrix4d().SetRotate(GfRotation(GfVec3d(0, 0, 1), 90.0));
    Image other90;
    marksOf(ball(120, 1.5), toCamera, upright, &image);
    marksOf(ball(120, 1.5), toCamera, onSide, &other90);
    double off = 0.0, offOther = 0.0;
    for (int y = 0; y < 360; ++y)
        for (int x = 0; x < 360; ++x)
        {
            off += double(std::abs(inkAt(image, x, y) - inkAt(other90, 359 - y, x)));
            offOther += double(std::abs(inkAt(image, x, y) - inkAt(other90, y, 359 - x)));
        }
    check(std::min(off, offOther) < 60.0, "nor does one have a seam: " + text(off) + ", " + text(offOther));
}

// The pattern that dots are taken from.
void testPattern()
{
    // From four threads and in another order, or one after another.
    constexpr int kLevel = -3, kBlocks = 12;
    for (const int64_t from : {int64_t(-6), int64_t(1) << 40})
    {
        const auto allOf = [&](DotPattern* pattern, uint32_t sheet, int level, int64_t first, int64_t blocks) {
            std::vector<DotPattern::Dot> dots;
            for (int64_t y = first; y < first + blocks; ++y)
                for (int64_t x = first; x < first + blocks; ++x)
                {
                    const DotPattern::Block& block = pattern->block(sheet, level, x, y);
                    dots.insert(dots.end(), block.dots.begin(), block.dots.end());
                }
            return dots;
        };
        DotPattern pattern, other;
        const std::vector<DotPattern::Dot> dots = allOf(&pattern, 1, kLevel, from, kBlocks);
        std::vector<std::thread> threads;
        for (int64_t i = 0; i < 4; ++i)
            threads.emplace_back([&other, from, i] {
                for (int64_t k = kBlocks * kBlocks - 1; k >= 0; --k)
                    other.block(1, kLevel, from + (k + 37 * i) % kBlocks, from + k / kBlocks);
            });
        for (std::thread& thread : threads)
            thread.join();
        const std::vector<DotPattern::Dot> again = allOf(&other, 1, kLevel, from, kBlocks);
        const auto isSame = [](const DotPattern::Dot& a, const DotPattern::Dot& b) {
            return a.at == b.at && a.apart == b.apart && a.id == b.id;
        };
        check(dots.size() == again.size() && std::equal(dots.begin(), dots.end(), again.begin(), isSame),
              "whoever asks gets the same dots: " + std::to_string(dots.size()));

        const double size = double(kBlocks) * double(DotPattern::kBlock) * DotPattern::sideOf(kLevel);
        for (const double apart : {0.125, 0.15, 0.2, 0.249, 0.25, 0.3, 0.45})
        {
            double least = 1e9;
            size_t count = 0;
            for (size_t i = 0; i < dots.size(); ++i)
            {
                if (dots[i].apart < apart)
                    continue;
                ++count;
                for (size_t k = 0; k < i; ++k)
                    if (dots[k].apart >= apart)
                        least = std::min(least, (dots[i].at - dots[k].at).GetLength());
            }
            const double due = DotPattern::kDensity * size * size / (apart * apart);
            check(least >= apart * 0.999 && std::abs(double(count) - due) < 0.03 * due + 3.0 * std::sqrt(due) * 0.5,
                  text(apart) + " apart are " + std::to_string(count) + " of " + text(due) + ", none closer than " +
                      text(least));
        }
        // Those of the next level are all among them.
        const std::vector<DotPattern::Dot> above = allOf(&pattern, 1, kLevel + 1, from / 2, kBlocks / 2);
        size_t found = 0, coarse = 0;
        for (const DotPattern::Dot& dot : above)
            found += std::any_of(dots.begin(), dots.end(), [&](const DotPattern::Dot& one) { return isSame(one, dot); });
        for (const DotPattern::Dot& dot : dots)
            coarse += dot.apart > std::ldexp(1.0, kLevel + 1);
        check(found == above.size() && coarse == above.size(), "closer ones only come in between: " + std::to_string(found));
        const std::vector<DotPattern::Dot> second = allOf(&pattern, 2, kLevel, from, kBlocks);
        size_t both = 0;
        for (const DotPattern::Dot& dot : second)
            both += std::any_of(dots.begin(), dots.end(), [&](const DotPattern::Dot& one) { return one.at == dot.at; });
        check(both == 0, "another sheet has others");
    }
}

// Both in one mesh.
MeshInput joined(MeshInput a, const MeshInput& b)
{
    const int first = int(a.points.size()), face = int(a.triangles.size());
    a.points.insert(a.points.end(), b.points.begin(), b.points.end());
    for (size_t i = 0; i < b.triangles.size(); ++i)
    {
        a.triangles.push_back(b.triangles[i] + GfVec3i(first));
        a.triangleFaces.push_back(face + b.triangleFaces[i]);
    }
    return a;
}

// Wide marks end where their object does on both of their sides, at a slant as well.
void testEnds()
{
    MarkEdits wide = marked(40.0f);
    wide.axis = GfVec3f(1, 1, 0);
    Things things;
    things.add(sheet(1.0f), wide);
    const Image image = draw(&things.scene, marksOnly(frameOf(400, 400), GfVec3d(1, 0, -1)));
    double outside = 0.0, inside = 0.0, atSide = 0.0;
    for (int y = 0; y < 400; ++y)
        for (int x = 0; x < 400; ++x)
        {
            const bool isOn = x >= 99 && x < 301 && y >= 99 && y < 301;
            (isOn ? inside : outside) += double(inkAt(image, x, y));
            if (x >= 104 && x < 108 && y >= 120 && y < 280)
                atSide += double(inkAt(image, x, y)) / (4.0 * 160.0);
        }
    inside /= 202.0 * 202.0;
    const bool isDots = kind == SurfaceMarks::kDots;
    check(inside > 0.4 * mostInk() && outside < (isDots ? 5.0 : 300.0),
          "none of a wide mark is beside the sheet: " + text(outside));
    check(isNear(atSide, inside, isDots ? 0.1 : 0.14), "and they go up to its side: " + text(atSide) + " of " + text(inside));
}

// Where one part of a mesh covers another, lines end as if they were two.
void testFold()
{
    const MeshInput below = sheet(1.8f, -0.5f), above = sheet(0.8f, 0.7f);
    Things one, two;
    one.add(joined(below, above), marked());
    two.add(below, marked());
    two.add(above, marked());
    for (const bool isParallel : {true, false})
    {
        const Frame frame = turned(marksOnly(frameOf(400, 400, isParallel), GfVec3d(1, 0, -1)), 35.0);
        RenderStats ofOne, ofTwo;
        const Image a = draw(&one.scene, frame, &ofOne), b = draw(&two.scene, frame, &ofTwo);
        size_t off = 0;
        for (int y = 0; y < 400; ++y)
            for (int x = 0; x < 400; ++x)
                off += std::abs(inkAt(a, x, y) - inkAt(b, x, y)) > 0.5f;
        check(ofTwo.surfaceMarks > 40 && ofOne.surfaceMarks == ofTwo.surfaceMarks && off < 100,
              "lines end at a fold: " + std::to_string(ofOne.surfaceMarks) + " and " + std::to_string(ofTwo.surfaceMarks) +
                  ", " + std::to_string(off) + " pixels");
    }
}

// Every mark is on the object that asks for it, and where that is seen.
void testInside()
{
    for (const bool isParallel : {true, false})
    {
        Things things;
        things.add(sheet(6.0f, -1.0f), marked());
        things.add(ball(60, 0.8), marked(6.0f), {GfMatrix4d().SetTranslate(GfVec3d(-0.6, 0.4, 0.3)),
                                                   GfMatrix4d().SetScale(GfVec3d(-0.7, 0.5, 0.6)) *
                                                       GfMatrix4d().SetTranslate(GfVec3d(0.9, 0.9, 0.0))});
        things.add(quad({0.1f, -1.5f, 0.4f}, {1.6f, -1.4f, 0.6f}, {1.5f, 0.1f, 0.2f}, {0.2f, 0.0f, 0.9f}), {});
        const Frame frame = marksOnly(frameOf(500, 500, isParallel));
        const Image image = draw(&things.scene, frame);
        std::vector<int> seen(500 * 500, -1);
        const std::vector<char> all(things.scene.instances().size(), 1);
        SurfaceTone tone;
        findTone(things.scene, frame, all, kAslant, kGoOn, &tone);
        for (size_t i = 0; i < seen.size(); ++i)
            if (tone.places[i].instance >= 0)
                seen[i] = things.scene.instances()[size_t(tone.places[i].instance)].mesh->placement.primId;
        size_t inked = 0, wrong = 0, onBare = 0;
        std::map<int, size_t> ink;
        // Paint gets a bit farther, but a pixel has the id of what is there, or none on what is not painted.
        const int reach = kind == SurfaceMarks::kPaint ? 4 : 2;
        for (int y = reach; y < 500 - reach; ++y)
            for (int x = reach; x < 500 - reach; ++x)
            {
                if (inkAt(image, x, y) < 0.5f)
                    continue;
                ++inked;
                const int id = image.primId[size_t(y) * 500 + size_t(x)];
                ++ink[id];
                onBare += id == 2;
                // As far as half the width of an outline, which lies over it.
                bool isThere = false;
                for (int dy = -reach; dy <= reach; ++dy)
                    for (int dx = -reach; dx <= reach; ++dx)
                    {
                        const int there = seen[size_t(y + dy) * 500 + size_t(x + dx)];
                        isThere = isThere || (id < 0 ? kind == SurfaceMarks::kPaint && there >= 0 : there == id);
                    }
                wrong += !isThere || (kind == SurfaceMarks::kPaint && id >= 0 && seen[size_t(y) * 500 + size_t(x)] != id);
            }
        const size_t due = kind == SurfaceMarks::kEngraving ? 2 : 1;
        check(inked > 15000 * due && ink[0] > 5000 * due && ink[1] > 2500 * due, "both have marks: " + std::to_string(inked));
        check(wrong == 0, "none is beside its object or on what covers it: " + std::to_string(wrong));
        check(onBare == 0, "what asks for none has none");
    }
}

// Whether a pixel of one picture is ink and one of another is paper, or for paint, whether they have clearly other colors.
bool isOther(const Image& a, int ax, int ay, const Image& b, int bx, int by)
{
    if (kind != SurfaceMarks::kPaint)
        return (inkAt(a, ax, ay) > 0.5f) != (inkAt(b, bx, by) > 0.5f);
    float most = 0.0f;
    for (size_t c = 0; c < 3; ++c)
        most = std::max(most, std::abs(a.color[4 * (size_t(ay) * size_t(a.width) + size_t(ax)) + c] -
                                       b.color[4 * (size_t(by) * size_t(b.width) + size_t(bx)) + c]));
    return most > 0.1f;
}

// How many places on the objects are ink in one picture and paper in the next, as a part of all.
double changedOf(Things* things, const Frame& from, const Frame& to)
{
    const Image a = draw(&things->scene, from);
    SurfaceTone first, second;
    const std::vector<char> all(things->scene.instances().size(), 1);
    findTone(things->scene, from, all, kAslant, kGoOn, &first);
    const Image b = draw(&things->scene, to);
    findTone(things->scene, to, all, kAslant, kGoOn, &second);
    size_t count = 0, changed = 0;
    for (int y = 0; y < from.height; ++y)
        for (int x = 0; x < from.width; ++x)
        {
            const SurfaceTone::Place& place = first.at(x, y);
            if (place.instance < 0)
                continue;
            const GfMatrix4d& transform = things->scene.instances()[size_t(place.instance)].transform;
            const GfVec3d p = (to.view * to.projection).Transform(transform.Transform(GfVec3d(place.own)));
            const int tx = int(std::floor((p[0] + 1.0) * 0.5 * to.width)), ty = int(std::floor((p[1] + 1.0) * 0.5 * to.height));
            if (tx < 0 || ty < 0 || tx >= to.width || ty >= to.height || second.at(tx, ty).instance != place.instance ||
                (second.at(tx, ty).own - place.own).GetLength() > 0.05f)
                continue;
            ++count;
            changed += isOther(a, x, y, b, tx, ty);
        }
    check(count > 10000, "places are seen in both: " + std::to_string(count));
    return double(changed) / double(count);
}

// Marks stay where they are on an object when the camera moves.
void testStill()
{
    Things things;
    things.add(ball(60, 1.0), marked(), {GfMatrix4d().SetTranslate(GfVec3d(0.3, 0.2, 0.2))});
    things.add(sheet(1.7f, -1.0f), marked());
    const Frame frame = marksOnly(frameOf(400, 400, false));
    double most = 0.0;
    for (int i = 0; i < 6; ++i)
        most = std::max(most, changedOf(&things, turned(frame, i * 1.0), turned(frame, i * 1.0 + 1.0)));
    check(most < 0.1, "a turn of a degree changes little: " + text(most));

    // By whole pixels, all of it moves along.
    const Frame still = marksOnly(frameOf(400, 400));
    Frame moved = still;
    moved.view = GfMatrix4d().SetTranslate(GfVec3d(0.13, 0.05, 0.0)) * still.view;  // 13 and 5 pixels
    const Image a = draw(&things.scene, still), b = draw(&things.scene, moved);
    size_t off = 0;
    for (int y = 20; y < 380; ++y)
        for (int x = 20; x < 380; ++x)
            off += std::abs(inkAt(a, x, y) - inkAt(b, x + 13, y + 5)) > 0.1f;
    check(off < 400, "and a move by whole pixels nothing: " + std::to_string(off));

    // Coming closer, lines appear between those that are there, bit by bit.
    Things flat;
    flat.add(sheet(30.0f), marked());
    const GfVec3d dark(1, 0, -1);
    std::vector<double> inks;
    double jump = 0.0;
    std::optional<Image> last;
    for (int i = 0; i <= 24; ++i)
    {
        Frame closer = marksOnly(frameOf(300, 300), dark);
        closer.view = GfMatrix4d().SetScale(std::exp2(double(i) / 12.0)) * closer.view;
        const Image image = draw(&flat.scene, closer);
        inks.push_back(inkOf(image, 0.8));
        last = image;
    }
    const auto [low, high] = std::minmax_element(inks.begin(), inks.end());
    for (size_t i = 1; i < inks.size(); ++i)
        jump = std::max(jump, std::abs(inks[i] - inks[i - 1]));
    check(*high - *low < 0.03, "at every distance is as much ink: " + text(*low) + " to " + text(*high));
}

// A ball that is long, and bent about z by so many degrees for each unit of x.
MeshInput bent(double degrees, bool hasRest)
{
    MeshInput input = ball(80, 1.0);
    for (GfVec3f& p : input.points)
        p[0] *= 1.6f;
    if (hasRest)
        input.rest = input.points;
    if (degrees != 0.0)
        for (GfVec3f& p : input.points)
        {
            const double turn = GfDegreesToRadians(degrees) * p[0], radius = 1.0 / GfDegreesToRadians(degrees);
            p = GfVec3f(float(std::sin(turn) * (radius - p[1])), float(radius - std::cos(turn) * (radius - p[1])), p[2]);
        }
    return input;
}

// How many places are ink in the picture of one mesh and paper in that of another with the same triangles.
double changedBetween(Things* one, Things* two, const Frame& frame)
{
    SurfaceTone first, second;
    const Image a = draw(&one->scene, frame), b = draw(&two->scene, frame);
    findTone(one->scene, frame, {1}, kAslant, kGoOn, &first);
    findTone(two->scene, frame, {1}, kAslant, kGoOn, &second);
    const Mesh &from = *one->scene.instances()[0].mesh, &to = *two->scene.instances()[0].mesh;
    size_t count = 0, changed = 0;
    for (int y = 0; y < frame.height; ++y)
        for (int x = 0; x < frame.width; ++x)
        {
            const SurfaceTone::Place& place = first.at(x, y);
            if (place.instance < 0)
                continue;
            const GfVec3i &corners = from.triangles()[size_t(place.triangle)], &others = to.triangles()[size_t(place.triangle)];
            const GfVec3d p0(from.points()[size_t(corners[0])]), u = GfVec3d(from.points()[size_t(corners[1])]) - p0,
                v = GfVec3d(from.points()[size_t(corners[2])]) - p0, way = GfVec3d(place.own) - p0, normal = GfCross(u, v);
            const double s = GfDot(GfCross(way, v), normal) / normal.GetLengthSq();
            const double t = GfDot(GfCross(u, way), normal) / normal.GetLengthSq();
            const GfVec3d there = GfVec3d(to.points()[size_t(others[0])]) * (1.0 - s - t) +
                                  GfVec3d(to.points()[size_t(others[1])]) * s + GfVec3d(to.points()[size_t(others[2])]) * t;
            const GfVec3d p = (frame.view * frame.projection).Transform(there);
            const int tx = int(std::floor((p[0] + 1.0) * 0.5 * frame.width)), ty = int(std::floor((p[1] + 1.0) * 0.5 * frame.height));
            if (tx < 0 || ty < 0 || tx >= frame.width || ty >= frame.height || second.at(tx, ty).instance < 0 ||
                (GfVec3d(second.at(tx, ty).own) - there).GetLength() > 0.05)
                continue;
            ++count;
            changed += isOther(a, x, y, b, tx, ty);
        }
    check(count > 10000, "places are seen in both: " + std::to_string(count));
    return double(changed) / double(count);
}

// Marks stay where they are on an object that bends, if it is known where its points are at rest.
void testBend()
{
    const Frame frame = marksOnly(frameOf(400, 400, false));
    double most[2] = {0.0, 0.0}, least = 1.0;
    for (const bool hasRest : {false, true})
        for (int i = 0; i < 4; ++i)
        {
            Things one, two;
            one.add(bent(i * 12.0, hasRest), marked());
            two.add(bent(i * 12.0 + 4.0, hasRest), marked());
            const double changed = changedBetween(&one, &two, frame);
            most[hasRest] = std::max(most[hasRest], changed);
            if (!hasRest)
                least = std::min(least, changed);
        }
    check(most[1] < 0.1 && most[1] < 0.6 * least,
          "bending changes " + text(most[1]) + " at most, and without a rest " + text(least) + " at least");

    // One that is at rest looks as if nothing was said of it, and so does one whose rest is no use.
    Things plain, resting, wrong, broken;
    plain.add(bent(0.0, false), marked());
    resting.add(bent(0.0, true), marked());
    MeshInput input = bent(0.0, true);
    input.rest.resize(input.rest.size() - 1);
    wrong.add(input, marked());
    input = bent(0.0, true);
    input.rest[7][1] = std::numeric_limits<float>::quiet_NaN();
    broken.add(input, marked());
    const Image image = draw(&plain.scene, frame), other = draw(&resting.scene, frame);
    size_t off = 0;
    for (int y = 0; y < 400; ++y)
        for (int x = 0; x < 400; ++x)
            off += std::abs(inkAt(image, x, y) - inkAt(other, x, y)) > 0.02f;
    check(off < 20, "at rest it has the marks that it has without: " + std::to_string(off) + " differ");
    check(image.color == draw(&wrong.scene, frame).color, "too few points at rest are none");
    check(image.color == draw(&broken.scene, frame).color, "and so are ones that are no numbers");

    // However it is stretched since, there is as much ink as is due, and as many marks as fit.
    const double tone = 0.5, due = mostInk() * std::pow(tone, 1.25);
    for (const GfVec3f& scale : {GfVec3f(1, 1, 1), GfVec3f(3, 0.7f, 1), GfVec3f(0.2f, 0.2f, 1), GfVec3f(-1, 4, 1)})
        for (const double tilt : {0.0, 55.0})
        {
            MeshInput stretched = sheet(30.0f);
            const GfRotation turn(GfVec3d(1, 0.3, 0), tilt), fold(GfVec3d(0.3, 1, 0), 35.0);
            for (const GfVec3f& p : stretched.points)
                stretched.rest.push_back(GfVec3f(fold.TransformDir(GfVec3d(p[0] * scale[0], p[1] * scale[1], 0.0))));
            Things things;
            things.add(stretched, marked(), {GfMatrix4d().SetRotate(turn)});
            const Frame seen = marksOnly(frameOf(360, 360), lightFor(turn.TransformDir(GfVec3d(0, 0, 1)), tone));
            const double ink = inkOf(draw(&things.scene, seen), 0.8);
            check(isNear(ink, due, 0.15 * due), "stretched by " + text(scale[0]) + ", " + text(scale[1]) + " and turned by " +
                                                    text(tilt) + " it has " + text(ink) + " for " + text(due));
        }

    // Two halves that touch now and are apart at rest: no mark goes over from one to the other, or along the seam.
    for (const float apart : {0.35f, 0.8f, 7.3f})
    {
        MeshInput halves = quad({-2, -2, 0}, {0, -2, 0}, {0, 2, 0}, {-2, 2, 0});
        const MeshInput right = quad({0, -2, 0}, {2, -2, 0}, {2, 2, 0}, {0, 2, 0});
        const int first = int(halves.points.size());
        halves.rest = halves.points;
        for (const GfVec3f& p : right.points)
        {
            halves.points.push_back(p);
            halves.rest.push_back(p + GfVec3f(0, apart, 0));
        }
        for (const GfVec3i& triangle : right.triangles)
            halves.triangles.push_back(triangle + GfVec3i(first));
        halves.triangleFaces.clear();
        Things things;
        things.add(halves, marked());
        const Image image = draw(&things.scene, marksOnly(frameOf(360, 360), lightFor(GfVec3d(0, 0, 1), tone)));
        double seam = 0.0;
        for (int y = 60; y < 300; ++y)
            for (int x = 178; x < 182; ++x)
                seam += double(inkAt(image, x, y)) / (240.0 * 4.0);
        const double ink = inkOf(image, 0.6);
        check(isNear(ink, due, 0.15 * due) && isNear(seam, due, 0.3 * due),
              "parts that only touch now have their own marks: " + text(ink) + " and at the seam " + text(seam) + " for " + text(due));
    }
}

// A tile has what the whole picture has there, and every run the same.
void testParts()
{
    Things things;
    things.add(ball(60, 1.0), marked());
    MarkEdits crossed = marked(7.0f);
    crossed.isCrossed = true;
    things.add(sheet(3.0f, -1.0f), crossed);
    Frame whole = marksOnly(frameOf(300, 300, false));
    // Paint feels the paper, and a tile has its own.
    whole.settings.styles.paper.isOnLines = true;
    const Image all = draw(&things.scene, whole), again = draw(&things.scene, whole);
    check(all.color == again.color && all.primId == again.primId, "every run is the same");
    Frame tile = whole;
    tile.width = 120;
    tile.height = 90;
    for (const auto& [left, below] : {std::pair(101, 131), {20, 60}, {160, 33}})
    {
        tile.window = GfRect2i(GfVec2i(-left, -below), 300, 300);
        const Image part = draw(&things.scene, tile);
        size_t off = 0;
        for (int y = 0; y < 90; ++y)
            for (int x = 0; x < 120; ++x)
                for (size_t c = 0; c < 4; ++c)
                    if (std::abs(part.color[4 * (size_t(y) * 120 + size_t(x)) + c] -
                                 all.color[4 * (size_t(y + below) * 300 + size_t(x + left)) + c]) > 0.02f)
                    {
                        ++off;
                        break;
                    }
        check(off < (kind == SurfaceMarks::kPaint ? 300 : 20), "a tile has what the whole has there: " + std::to_string(off));
    }
}

// What is dark enough is all ink, whatever draws the rest.
void testFill()
{
    const auto filled = [](float fill, float spacing = 9.0f) {
        MarkEdits marks = marked(spacing);
        marks.fill = fill;
        return marks;
    };
    const GfVec3d ahead(0, 0, 1);
    // A sheet is filled from the tone on that the setting says, and far below it nothing changes.
    for (const float fill : {0.2f, 0.4f, 0.6f})
        for (const double off : {-0.03, 0.03})
        {
            const double tone = 1.0 - double(fill) + off;
            if (tone > 0.66)
                continue;
            Things things;
            things.add(sheet(30.0f), filled(fill));
            const double ink = inkOf(draw(&things.scene, marksOnly(frameOf(300, 300), lightFor(ahead, tone))), 0.8);
            check(off > 0.0 ? ink > 0.9999 : ink < 0.99, "fill " + text(fill) + " tone " + text(tone) + ": " + text(ink));
        }
    Things plain, some, none;
    plain.add(sheet(30.0f), marked());
    some.add(sheet(30.0f), filled(0.4f));
    none.add(sheet(30.0f), filled(0.0f));
    const Frame pale = marksOnly(frameOf(300, 300), lightFor(ahead, 0.25));
    const Image usual = draw(&plain.scene, pale);
    check(usual.color == draw(&some.scene, pale).color, "where it is light all is as without it");
    const Frame darker = marksOnly(frameOf(300, 300), lightFor(ahead, 0.55));
    check(draw(&plain.scene, darker).color == draw(&none.scene, darker).color, "with 0 nothing is filled");

    // On a ball the area is that of the tone, and has no holes, whatever the size of the picture.
    Things round;
    round.add(ball(96, 1.6), filled(0.5f));
    for (const int size : {150, 400})
    {
        const Frame frame = marksOnly(frameOf(size, size));
        const Image image = draw(&round.scene, frame);
        SurfaceTone tone;
        check(findTone(round.scene, frame, {1}, kAslant, kGoOn, &tone), "its tone is found");
        size_t dark = 0, open = 0, light = 0, closed = 0, ids = 0;
        for (size_t i = 0; i < tone.places.size(); ++i)
        {
            const float ink = image.color[4 * i + 3];
            // Not where the picture has a part of a pixel.
            const size_t row = size_t(size);
            if (i < row || i + row >= tone.places.size() || tone.places[i].instance < 0 || tone.places[i - 1].instance < 0 ||
                tone.places[i + 1].instance < 0 || tone.places[i - row].instance < 0 || tone.places[i + row].instance < 0)
                continue;
            if (tone.dark.values[i] > 0.6f)
                ++dark, open += ink < 0.98f, ids += image.primId[i] != 0;
            if (tone.dark.values[i] < 0.15f)
                ++light, closed += ink > 0.98f;
        }
        check(dark > tone.places.size() / 20 && open < dark / 100, "the dark side is filled: " + std::to_string(open) + " of " +
                                                                       std::to_string(dark) + " are open");
        check(light > 100 && closed < light / 50, "and the light one is not: " + std::to_string(closed));
        check(ids == 0, "a click on it picks the ball: " + std::to_string(ids));
    }

    // Two objects side by side are one area, but each has its own ids. One that does not ask for it has none.
    Things two;
    two.add(quad({-1.5f, -1.0f, 0}, {0, -1.0f, 0}, {0, 1.0f, 0}, {-1.5f, 1.0f, 0}), filled(0.5f));
    two.add(quad({0, -1.0f, 0}, {1.5f, -1.0f, 0}, {1.5f, 1.0f, 0}, {0, 1.0f, 0}), filled(0.5f));
    const Frame dim = marksOnly(frameOf(300, 300), lightFor(ahead, 0.6));
    const Image both = draw(&two.scene, dim);
    size_t open = 0, wrong = 0;
    for (int y = 100; y < 200; ++y)
        for (int x = 80; x < 220; ++x)
        {
            const size_t i = size_t(y) * 300 + size_t(x);
            open += inkAt(both, x, y) < 0.9999f;
            // A piece of a stroke has the ids of where it begins.
            if (x < 144 || x > 155)
                wrong += both.primId[i] != (x < 150 ? 0 : 1);
        }
    check(open == 0 && wrong == 0, "no seam between two objects: " + std::to_string(open) + ", " + std::to_string(wrong));
    Things other;
    other.add(quad({-1.5f, -1.0f, 0}, {0, -1.0f, 0}, {0, 1.0f, 0}, {-1.5f, 1.0f, 0}), filled(0.5f));
    other.add(quad({0, -1.0f, 0}, {1.5f, -1.0f, 0}, {1.5f, 1.0f, 0}, {0, 1.0f, 0}), marked());
    const Image one = draw(&other.scene, dim);
    double left = 0.0, right = 0.0;
    for (int y = 110; y < 190; ++y)
        for (int x = 0; x < 60; ++x)
            left += double(inkAt(one, 80 + x, y)) / 4800.0, right += double(inkAt(one, 160 + x, y)) / 4800.0;
    check(left > 0.9999 && right < 0.95, "only what asks for it is filled: " + text(left) + ", " + text(right));

    // An area ends where its object does, to a part of a pixel.
    Things alone;
    alone.add(quad({-1.52f, -1.04f, 0}, {1.52f, -1.04f, 0}, {1.52f, 1.04f, 0}, {-1.52f, 1.04f, 0}), filled(0.5f));
    const Frame close = marksOnly(frameOf(300, 300), lightFor(ahead, 0.6));
    const GfMatrix4d toClip = close.view * close.projection;
    const double pixels = 150.0 * 150.0 * (toClip.Transform(GfVec3d(1.52, 0, 0))[0] - toClip.Transform(GfVec3d(-1.52, 0, 0))[0]) *
                          (toClip.Transform(GfVec3d(0, 1.04, 0))[1] - toClip.Transform(GfVec3d(0, -1.04, 0))[1]);
    const double inked = inkOf(draw(&alone.scene, close)) * 90000.0;
    check(isNear(inked / pixels, 1.0, 0.003), "it is as large as what it fills: " + text(inked) + " of " + text(pixels));

    // It goes right up to the edge between a dark wall and a light one.
    MeshInput walls;
    walls.points = {{-1.5f, -1.5f, -1.5f}, {0, -1.5f, 0}, {1.5f, -1.5f, -1.5f}, {-1.5f, 1.5f, -1.5f}, {0, 1.5f, 0}, {1.5f, 1.5f, -1.5f}};
    walls.triangles = {{0, 1, 4}, {0, 4, 3}, {1, 2, 5}, {1, 5, 4}};
    walls.triangleFaces = {0, 0, 1, 1};
    Things corner;
    corner.add(walls, filled(0.4f));
    const Image house = draw(&corner.scene, marksOnly(frameOf(300, 300), GfVec3d(-1, 0, 0.9)));
    size_t beside = 0;
    for (int y = 100; y < 200; ++y)
        for (int x = 152; x < 160; ++x)
            beside += inkAt(house, x, y) < 0.98f;
    check(beside == 0, "a dark wall is filled up to its edge: " + std::to_string(beside));
    double onLight = 0.0;
    for (int y = 100; y < 200; ++y)
        for (int x = 138; x < 148; ++x)
            onLight += double(inkAt(house, x, y)) / 1000.0;
    check(onLight < 0.5, "and the light one is not: " + text(onLight));

    // Lines and strokes run into it.
    if (kind != SurfaceMarks::kDots)
    {
        Things usually;
        usually.add(ball(96, 1.6), marked());
        const Frame frame = marksOnly(frameOf(400, 400));
        const Image with = draw(&round.scene, frame), without = draw(&usually.scene, frame);
        SurfaceTone tone;
        check(findTone(round.scene, frame, {1}, kAslant, kGoOn, &tone), "its tone is found");
        double more = 0.0, away = 0.0, count = 0.0, awayCount = 0.0;
        for (size_t i = 0; i < tone.places.size(); ++i)
        {
            const double off = double(with.color[4 * i + 3]) - double(without.color[4 * i + 3]);
            const float dark = tone.dark.values[i];
            if (dark > 0.38f && dark < 0.47f)
                more += off, count += 1.0;
            if (dark > 0.05f && dark < 0.18f)
                away += off, awayCount += 1.0;
        }
        check(more / count > 0.35 && std::abs(away / awayCount) < 0.02,
              "marks get wider towards it: " + text(more / count) + ", and not far from it: " + text(away / awayCount));
    }

    // Of the light, a place without any stays as it is.
    MarkEdits ofLight = filled(0.3f);
    ofLight.isOfLight = true;
    Things lit;
    lit.add(sheet(30.0f), ofLight);
    check(inkOf(draw(&lit.scene, marksOnly(frameOf(200, 200), ahead)), 0.8) > 0.9999, "a pale pen fills the light");
    check(inkOf(draw(&lit.scene, marksOnly(frameOf(200, 200), GfVec3d(1, 0, -1))), 0.8) < 0.5, "and not the shadow");

    // A part of a picture has what the whole has there, and a file is filled as well.
    const Frame whole = marksOnly(frameOf(300, 300, false));
    const Image all = draw(&round.scene, whole);
    Frame tile = whole;
    tile.width = 120;
    tile.height = 90;
    for (const auto& [x0, y0] : {std::pair(101, 131), {20, 60}, {160, 33}})
    {
        tile.window = GfRect2i(GfVec2i(-x0, -y0), 300, 300);
        const Image part = draw(&round.scene, tile);
        size_t off = 0;
        for (int y = 0; y < 90; ++y)
            for (int x = 0; x < 120; ++x)
                off += std::abs(inkAt(part, x, y) - inkAt(all, x + x0, y + y0)) > 0.1f;
        check(off < 20, "a tile has what the whole has there: " + std::to_string(off));
    }
    Things bare;
    bare.add(ball(96, 1.6), marked());
    check(fileOf(&round.scene, whole) != fileOf(&bare.scene, whole), "a file has it, too");

    // A turn of a degree moves its border, and no more.
    double most = 0.0;
    for (int i = 0; i < 3; ++i)
        most = std::max(most, changedOf(&round, turned(whole, i * 1.0), turned(whole, i * 1.0 + 1.0)));
    check(most < 0.1, "a turn of a degree changes little: " + text(most));

    // It can be stopped anywhere, too.
    for (int last = 1; last < 20000; last = last * 2 + 1)
    {
        std::atomic<int> calls{0};
        Image image;
        RenderStats stats;
        if (render(round.scene, whole, [&] { return ++calls > last; }, &image, &stats))
            break;
    }
    check(draw(&round.scene, whole).color == all.color, "stopped anywhere, it starts again");
}

void testGap()
{
    const auto dark = [](float gap) {
        MarkEdits marks = marked();
        marks.fill = 0.6f;
        marks.gap = gap;
        return marks;
    };
    const auto card = [](float half, float z) { return quad({-half, -half, z}, {half, -half, z}, {half, half, z}, {-half, half, z}); };
    const Frame frame = marksOnly(frameOf(300, 300), lightFor(GfVec3d(0, 0, 1), 0.6));
    // How much paper a row through the middle has from there to the right.
    const auto paperOf = [](const Image& image, int y = 150, int from = 150) {
        double paper = 0.0;
        for (int x = from; x < 300; ++x)
            paper += 1.0 - double(inkAt(image, x, y));
        return paper;
    };
    // How many pixels have ink of an object.
    const auto sizeOf = [](const Image& image, int id) { return double(std::count(image.primId.begin(), image.primId.end(), id)); };
    for (const float gap : {0.0f, 2.0f, 4.0f, 9.5f})
    {
        Things cards;
        cards.add(sheet(30.0f), dark(gap));
        cards.add(card(1.0f, 0.5f), dark(gap));
        const Image image = draw(&cards.scene, frame);
        const double paper = paperOf(image);
        check(isNear(paper, double(gap), 0.7), "a gap of " + text(double(gap)) + " is as wide: " + text(paper));
        // The one in front has all of its size. Without a gap a piece of a stroke has the ids of where it begins.
        if (gap > 0.0f)
            check(isNear(sizeOf(image, 1), 22500.0, 100.0), "what is in front stays whole: " + text(sizeOf(image, 1)));
        // An outline lies over the end, and the gap begins beside it. Ink goes on under one that wobbles.
        for (const float wobble : {0.0f, 0.4f})
        {
            Frame lined = frame;
            lined.settings.styles.line.show = true;
            lined.settings.styles.line.width = 6.0f;
            lined.settings.styles.line.wobble = wobble;
            lined.settings.styles.line.pressure = wobble;
            lined.settings.styles.line.wobbleLength = 6.0f;
            const Image drawn = draw(&cards.scene, lined);
            const double beside = paperOf(drawn);
            size_t hairs = 0;
            for (int y = 100; y < 200; ++y)
            {
                int runs = 0;
                for (int x = 151; x < 300; ++x)
                    runs += inkAt(drawn, x, y) < 0.97f && inkAt(drawn, x - 1, y) >= 0.97f;
                hairs += runs > 1;
            }
            check(hairs == 0, "there is no other paper beside it: " + std::to_string(hairs));
            check(isNear(beside, double(gap), wobble > 0.0f ? 2.2 : 0.6), "beside an outline, too: " + text(beside));
        }
    }

    // One that is not filled, or does not ask, or has nothing filled behind it, leaves all as it is.
    const auto pictureOf = [&](const MarkEdits& behind, const MarkEdits& before) {
        Things cards;
        cards.add(sheet(30.0f), behind);
        cards.add(card(1.0f, 0.5f), before);
        return draw(&cards.scene, frame);
    };
    const auto differ = [](const Image& a, const Image& b) {
        size_t count = 0;
        for (size_t i = 3; i < a.color.size(); i += 4)
            count += std::abs(a.color[i] - b.color[i]) > 0.1f;
        return count;
    };
    const MarkEdits lines = marked();
    const size_t before = differ(pictureOf(lines, dark(4.0f)), pictureOf(lines, dark(0.0f)));
    const size_t around = differ(pictureOf(dark(4.0f), lines), pictureOf(dark(0.0f), lines));
    const size_t behind = differ(pictureOf(dark(4.0f), dark(0.0f)), pictureOf(dark(0.0f), dark(0.0f)));
    check(before < 20, "no gap before what is not filled: " + std::to_string(before));
    check(around < 20, "none around what is not filled: " + std::to_string(around));
    check(behind < 20, "the one in front decides: " + std::to_string(behind));
    check(isNear(paperOf(pictureOf(dark(0.0f), dark(4.0f))), 4.0, 0.4), "and nobody else");

    // With another pen it is the same.
    MarkEdits other = dark(4.0f);
    other.spacing = 12.0f;
    check(isNear(paperOf(pictureOf(dark(4.0f), other)), 4.0, 0.4), "another spacing has it, too");

    // One body has none in itself, neither over an edge nor where it is round.
    Things body;
    MeshInput walls;
    walls.points = {{-1.5f, -1.5f, -1.5f}, {0, -1.5f, 0}, {1.5f, -1.5f, -1.5f}, {-1.5f, 1.5f, -1.5f}, {0, 1.5f, 0}, {1.5f, 1.5f, -1.5f}};
    walls.triangles = {{0, 1, 4}, {0, 4, 3}, {1, 2, 5}, {1, 5, 4}};
    walls.triangleFaces = {0, 0, 1, 1};
    MarkEdits all = dark(4.0f);
    all.fill = 1.0f;
    body.add(walls, all);
    body.add(ball(96, 0.9), all, {GfMatrix4d().SetTranslate(GfVec3d(0, 0, 4))});
    const Image inOne = draw(&body.scene, frame);
    size_t open = 0;
    for (int y = 120; y < 180; ++y)
        for (int x = 120; x < 180; ++x)
            open += inkAt(inOne, x, y) < 0.98f;
    check(open == 0, "a body has no gap in itself: " + std::to_string(open));

    // A ball on the ground is before it all around, also where they touch, and so is a wall that stands on it.
    for (const bool isParallel : {true, false})
    {
        Frame down = marksOnly(frameOf(300, 300, isParallel));
        down.view = GfMatrix4d().SetRotate(GfRotation(GfVec3d(1, 0, 0), 20.0)) * down.view;
        const auto ground = quad({-20, -1, 20}, {20, -1, 20}, {20, -1, -20}, {-20, -1, -20});
        Things scene;
        scene.add(ground, all);
        scene.add(ball(96, 1.0), all);
        const Image image = draw(&scene.scene, down);
        size_t ends = 0, touching = 0;
        for (int y = 1; y < 299; ++y)
            for (int x = 1; x < 299; ++x)
            {
                const size_t i = size_t(y) * 300 + size_t(x);
                if (image.primId[i] != 1)
                    continue;
                for (const auto& [dx, dy] : {std::pair(1, 0), {-1, 0}, {0, 1}, {0, -1}})
                    if (image.primId[size_t(y + dy) * 300 + size_t(x + dx)] != 1)
                        ++ends, touching += inkAt(image, x + 2 * dx, y + 2 * dy) > 0.6f;
            }
        check(ends > 200 && touching < ends / 50, "a ball on the ground has it all around: " + std::to_string(touching) + " of " +
                                                      std::to_string(ends));
        const double part = sizeOf(image, 1) / (3.14159 * 75.0 * 75.0);
        check(isNear(part, 1.0, 0.02), "and is whole: " + text(part));
        Things house;
        house.add(ground, all);
        house.add(quad({-1, -1, 0}, {1, -1, 0}, {1, 1, 0}, {-1, 1, 0}), all);
        const Image wall = draw(&house.scene, down);
        double least = 1e9;
        for (int x = 130; x < 170; ++x)
        {
            double paper = 0.0;
            for (int y = 0; y < 300; ++y)
                paper += 1.0 - double(inkAt(wall, x, y));
            least = std::min(least, paper);
        }
        Things alone;
        alone.add(quad({50, 50, 0}, {51, 50, 0}, {51, 51, 0}, {50, 51, 0}), all);
        alone.add(quad({-1, -1, 0}, {1, -1, 0}, {1, 1, 0}, {-1, 1, 0}), all);
        const double size = sizeOf(draw(&alone.scene, down), 1);
        check(least > 7.0 && isNear(sizeOf(wall, 1) / size, 1.0, 0.01), "a wall that stands on it, too: " + text(least) + ", " +
                                                                            text(sizeOf(wall, 1)) + " of " + text(size));
    }

    // What a gap leaves of a narrow strip is not worth a stroke.
    Things strip;
    strip.add(quad({-1.5f, -1.5f, 0}, {1.12f, -1.5f, 0}, {1.12f, 0.16f, 0}, {-1.5f, 0.16f, 0}), dark(4.0f));
    strip.add(quad({-2.0f, -0.2f, 0.5f}, {1.0f, -0.2f, 0.5f}, {1.0f, 2.0f, 0.5f}, {-2.0f, 2.0f, 0.5f}), dark(4.0f));
    strip.add(quad({0.5f, -2.0f, 0.5f}, {2.0f, -2.0f, 0.5f}, {2.0f, 0.0f, 0.5f}, {0.5f, 0.0f, 0.5f}), dark(4.0f));
    const Image crumbs = draw(&strip.scene, frame);
    size_t specks = 0;
    for (size_t i = 0; i < crumbs.primId.size(); ++i)
        specks += i % 300 > 215 && crumbs.primId[i] == 0 && crumbs.color[4 * i + 3] > 0.5f;
    check(specks < 5, "no crumbs: " + std::to_string(specks));

    // A tile has what the whole has there, also of an object that is beyond it, and a file has it as well.
    Things scene;
    scene.add(sheet(30.0f), dark(9.0f));
    MarkEdits wide = all;
    wide.gap = kMostMarkGap;
    scene.add(ball(96, 0.8), wide, {GfMatrix4d().SetTranslate(GfVec3d(0, 0, 2))});
    const Image entire = draw(&scene.scene, frame);
    Frame tile = frame;
    tile.width = 100;
    tile.height = 60;
    for (const auto& [x0, y0] : {std::pair(101, 131), {20, 60}, {160, 33}, {195, 120}, {100, 236}})
    {
        tile.window = GfRect2i(GfVec2i(-x0, -y0), 300, 300);
        const Image part = draw(&scene.scene, tile);
        size_t off = 0;
        for (int y = 0; y < 60; ++y)
            for (int x = 0; x < 100; ++x)
                off += std::abs(inkAt(part, x, y) - inkAt(entire, x + x0, y + y0)) > 0.1f;
        check(off < 20, "a tile has what the whole has there: " + std::to_string(off));
    }
    Things none;
    none.add(sheet(30.0f), dark(0.0f));
    none.add(ball(96, 1.0), dark(0.0f), {GfMatrix4d().SetTranslate(GfVec3d(0, 0, 2))});
    check(fileOf(&scene.scene, frame) != fileOf(&none.scene, frame), "a file has it, too");

    for (int last = 1; last < 20000; last = last * 2 + 1)
    {
        std::atomic<int> calls{0};
        Image image;
        RenderStats stats;
        if (render(scene.scene, frame, [&] { return ++calls > last; }, &image, &stats))
            break;
    }
    check(draw(&scene.scene, frame).color == entire.color, "stopped anywhere, it starts again");
}

size_t countOf(const std::string& svg, const std::string& what)
{
    size_t count = 0;
    for (size_t at = svg.find(what); at != std::string::npos; at = svg.find(what, at + 1))
        ++count;
    return count;
}

// Each dot of a file is a circle with its middle where no other has it.
void testCircles()
{
    // Waves that are nowhere as steep as 45 degrees, so all dots are of one pattern.
    MeshInput waves;
    constexpr int kSide = 40;
    for (int y = 0; y <= kSide; ++y)
        for (int x = 0; x <= kSide; ++x)
        {
            const float u = 4.0f * float(x) / kSide - 2.0f, v = 4.0f * float(y) / kSide - 2.0f;
            waves.points.push_back(GfVec3f(u, v, 0.2f * std::sin(3.0f * u) * std::cos(3.0f * v)));
            if (x == kSide || y == kSide)
                continue;
            const int i = y * (kSide + 1) + x;
            for (const GfVec3i& triangle : {GfVec3i(i, i + 1, i + kSide + 2), GfVec3i(i, i + kSide + 2, i + kSide + 1)})
            {
                waves.triangleFaces.push_back(int(waves.triangles.size()));
                waves.triangles.push_back(triangle);
            }
        }
    Things things;
    things.add(waves, marked(12.0f));
    const std::string svg = fileOf(&things.scene, turned(marksOnly(frameOf(900, 900), GfVec3d(1, 0, -1)), 60.0));
    std::vector<GfVec3d> circles;
    for (size_t at = svg.find("d=\"M"); at != std::string::npos; at = svg.find("d=\"M", at + 1))
    {
        double x = 0.0, y = 0.0, radius = 0.0, other = 0.0;
        if (std::sscanf(svg.c_str() + at, "d=\"M%lf %lfa%lf %lf 0 1 0 ", &x, &y, &radius, &other) == 4 && radius == other)
            circles.push_back(GfVec3d(x + radius, y, radius));
    }
    size_t same = 0;
    for (size_t i = 0; i < circles.size(); ++i)
        for (size_t k = 0; k < i; ++k)
            same += (circles[i] - circles[k]).GetLength() < 1.0;
    check(circles.size() > 500 && circles.size() == countOf(svg, "<path"),
          "all dots are circles: " + std::to_string(circles.size()));
    check(same == 0, "and none is there twice: " + std::to_string(same));
}

// A file has the marks, as many at every size, and under the lines.
void testFile()
{
    Things things;
    things.add(ball(60, 1.0), marked(30.0f));
    things.add(sheet(1.8f, -1.0f), marked(30.0f));
    size_t counts[2];
    int i = 0;
    for (const int size : {300, 900})
    {
        Frame frame = marksOnly(frameOf(size, size));
        frame.settings.styles.referenceHeight = 1080.0f;
        frame.fullHeight = size;
        RenderStats stats;
        draw(&things.scene, frame, &stats);
        const std::string svg = fileOf(&things.scene, frame);
        counts[i] = countOf(svg, "<path") + countOf(svg, "<poly");
        check(counts[i] > 0 && stats.surfaceMarks > 30, "a file has marks: " + std::to_string(counts[i]) + " for " +
                                                          std::to_string(stats.surfaceMarks));
        ++i;
    }
    check(counts[0] == counts[1], "as many in a larger one");
    if (kind == SurfaceMarks::kDots)
        testCircles();
    Frame frame = marksOnly(frameOf(300, 300));
    frame.settings.styles.line.show = true;
    frame.settings.styles.line.color = GfVec3f(1, 0, 0);
    const std::string svg = fileOf(&things.scene, frame);
    const size_t line = svg.find("#ff0000");
    check(countOf(svg, "<g id=\"marks\"") == 1 && countOf(svg, "<g id=\"outline\"") == 1, "they have a group of their own");
    check(line != std::string::npos && svg.rfind("#1", line) != std::string::npos && svg.find("#1", line) == std::string::npos,
          "and all of them before the lines, which so lie over them");
}

// Light goes through what is clear, for marks only: no line changes.
void testClear()
{
    const auto build = [](Things* things, const MarkEdits& marks, bool hasRoof, const std::optional<float>& through) {
        things->add(sheet(1.9f, -1.0f), marks);
        things->add(ball(40, 0.4), {}, {GfMatrix4d().SetTranslate(GfVec3d(-0.8, 0.8, -0.8))});
        // In the way of the light and not of the camera.
        if (hasRoof)
            things->add(sheet(1.2f), {}, {GfMatrix4d().SetTranslate(GfVec3d(-4.0, 4.5, 4.0))}, through);
    };
    MarkEdits axes = marked();
    Things open, closed, clear;
    build(&open, axes, false, std::nullopt);
    build(&closed, axes, true, std::nullopt);
    build(&clear, axes, true, 1.0f);
    const Frame frame = marksOnly(frameOf(300, 300));
    const double none = inkOf(draw(&open.scene, frame)), roof = inkOf(draw(&closed.scene, frame));
    const double glass = inkOf(draw(&clear.scene, frame));
    check(roof > none + (kind == SurfaceMarks::kEngraving ? 0.1 : 0.05), "a roof throws a shadow: " + text(none) + ", " + text(roof));
    check(isNear(glass, none, 0.02), "one of glass does not: " + text(glass));

    // Glass before the camera hides lines, whether or not there are marks.
    const auto linesOf = [&](const MarkEdits& marks) {
        Things things;
        build(&things, marks, false, std::nullopt);
        things.add(sheet(1.0f, 2.0f), {}, {GfMatrix4d(1.0)}, 1.0f);
        Frame lines = frameOf(300, 300);
        RenderStats stats;
        draw(&things.scene, lines, &stats);
        check(!things.scene.hasClear(), "no lines are asked for behind it");
        check((stats.surfaceMarks > 0) == marks.marks.has_value(), "marks where they are asked for");
        return std::make_pair(stats.segments, stats.strokes);
    };
    check(linesOf(axes) == linesOf({}), "and the lines are the same with marks and without");
}

// What has no surface, no size or no numbers leaves no mark, and does no harm to others.
void testOdd()
{
    Things things;
    MeshInput none;
    none.points = {{0, 0, 0}};
    things.add(none, marked());
    things.add(ball(12, 1.0), marked(), {GfMatrix4d().SetScale(0.0), GfMatrix4d().SetScale(GfVec3d(1, 1, 0))});
    const float nan = std::numeric_limits<float>::quiet_NaN();
    things.add(quad({nan, 0, 0}, {1, 0, 0}, {1, 1, 0}, {0, 1, 0}), marked());
    const Frame frame = marksOnly(frameOf(200, 200));
    RenderStats stats;
    draw(&things.scene, frame, &stats);
    check(stats.surfaceMarks == 0, "what is not there has no marks: " + std::to_string(stats.surfaceMarks));
    things.add(ball(60, 1.0), marked(), {GfMatrix4d().SetTranslate(GfVec3d(0, 0, -3))});
    draw(&things.scene, frame, &stats);
    check(stats.surfaceMarks > (kind == SurfaceMarks::kPaper ? 1 : 10), "but the ball beside it does");

    // Along one of the planes there is no line, whatever rounding says. Dots have no planes, and strokes go by another axis.
    const bool isLines = kind == SurfaceMarks::kEngraving;
    for (const double away : {0.0, 1e6})
    {
        MarkEdits along = marked();
        along.axis = GfVec3f(0, 0, 5);
        Things level;
        level.add(sheet(1.0f), along, {GfMatrix4d().SetTranslate(GfVec3d(away, 0, 0))});
        Frame there = frame;
        there.view = GfMatrix4d().SetTranslate(GfVec3d(-away, 0, 0)) * frame.view;
        draw(&level.scene, there, &stats);
        // So far away rounding is larger than the sheet, and strokes know that.
        const bool isNone = isLines || (kind == SurfaceMarks::kHatching && away > 0.0);
        check((stats.surfaceMarks == 0) == isNone, "a sheet along the planes has no lines: " + std::to_string(stats.surfaceMarks));
    }

    MarkEdits across = marked();
    across.axis = GfVec3f(0.31f, 0.17f, 0.93f);
    const GfVec3f right = GfCross(GfVec3f(0, 1, 0), *across.axis).GetNormalized(), up = GfCross(*across.axis, right).GetNormalized();
    // Through the origin, where one of the planes is.
    const GfVec3f middle(0.0f);
    Things slanted;
    slanted.add(quad(middle - right - up, middle + right - up, middle + right + up, middle - right + up), across);
    draw(&slanted.scene, frame, &stats);
    check((stats.surfaceMarks == 0) == isLines, "nor has one at a slant: " + std::to_string(stats.surfaceMarks));

    // From inside of a ball, and very near to a sheet.
    Things inside;
    inside.add(ball(60, 30.0), marked());
    const double within = inkOf(draw(&inside.scene, marksOnly(frameOf(200, 200, false))));
    check(within > 0.45 * mostInk() && within < mostInk(), "the inside of a ball has them: " + text(within));

    // Large and small things have as many, as their distance goes by the picture.
    std::vector<size_t> counts;
    for (const double size : {1e-4, 1.0, 1e5})
    {
        Things sized;
        sized.add(ball(60, size), marked());
        Frame at = marksOnly(frameOf(200, 200));
        at.view = GfMatrix4d().SetScale(1.0 / size) * at.view;
        draw(&sized.scene, at, &stats);
        counts.push_back(stats.surfaceMarks);
    }
    check(counts[0] > (kind == SurfaceMarks::kPaper ? 1 : 10) && counts[0] < 2 * counts[1] && counts[1] < 2 * counts[2] && counts[2] < 2 * counts[0],
          "at any size: " + std::to_string(counts[0]) + ", " + std::to_string(counts[1]) + ", " + std::to_string(counts[2]));

    // A pen that draws nothing, and one that stops.
    Things stopped;
    stopped.add(ball(60, 1.0), marked());
    Image image;
    int calls = 0;
    check(!render(stopped.scene, frame, [&] { return ++calls > 3; }, &image, &stats), "it stops when asked to");
}

// The mean color of the middle part of a picture, `part` of it to each side, from one part of its width to another.
GfVec3f meanOf(const Image& image, double part, double from = 0.0, double to = 1.0)
{
    GfVec3d sum(0.0);
    size_t count = 0;
    for (int y = int(image.height * 0.5 * (1.0 - part)); y < int(image.height * 0.5 * (1.0 + part)); ++y)
        for (int x = int(image.width * from); x < int(image.width * to); ++x, ++count)
            for (int c = 0; c < 3; ++c)
                sum[c] += double(image.color[4 * (size_t(y) * size_t(image.width) + size_t(x)) + size_t(c)]);
    return GfVec3f(sum / double(count));
}

// How much a picture changes from pixel to pixel along its rows, and along its columns.
GfVec2d changeIn(const Image& image)
{
    GfVec2d change(0.0);
    const auto at = [&](int x, int y) { return double(image.color[4 * (size_t(y) * size_t(image.width) + size_t(x)) + 1]); };
    for (int y = 40; y < image.height - 40; ++y)
        for (int x = 40; x < image.width - 40; ++x)
            change += GfVec2d(std::abs(at(x + 1, y) - at(x, y)), std::abs(at(x, y + 1) - at(x, y)));
    return change;
}

// Strokes of a brush cover all of a surface in the color of its material, and in the light.
void testPaint()
{
    const SdfPath red("/Red"), blue("/Blue"), style("/Style");
    const auto colored = [&](Things* things, MeshInput input, const MarkEdits& marks, const std::vector<int>& faceParts = {}) {
        const auto mesh = std::make_shared<Mesh>();
        mesh->build(input);
        Placement placement;
        placement.instances = {GfMatrix4d(1.0)};
        placement.styles = {{}};
        placement.styles[0].marks = marks;
        placement.instanceStyles = {0};
        placement.mirror.material = red;
        if (!faceParts.empty())
        {
            placement.mirror.faceParts = std::make_shared<const std::vector<int>>(faceParts);
            placement.mirror.partMaterials = {red, blue};
        }
        things->scene.setColorMaterial(red, {GfVec3f(0.7f, 0.1f, 0.1f), nullptr, ""});
        things->scene.setColorMaterial(blue, {GfVec3f(0.1f, 0.1f, 0.7f), nullptr, ""});
        things->scene.setMesh(SdfPath("/Colored"), mesh, placement);
        things->scene.applyEdits();
    };
    const Frame lit = marksOnly(frameOf(300, 300), GfVec3d(0, 0, 1)), dark = marksOnly(frameOf(300, 300), GfVec3d(1, 0, -1));

    Things things;
    colored(&things, sheet(30.0f), marked());
    const Image bright = draw(&things.scene, lit), dim = draw(&things.scene, dark);
    check(inkOf(bright) > 0.999 && inkOf(dim) > 0.999, "nothing is open: " + text(inkOf(bright)) + " and " + text(inkOf(dim)));
    const GfVec3f inLight = meanOf(bright, 0.9), inShadow = meanOf(dim, 0.9);
    check(inLight[0] > 0.35f && inLight[0] > 4.0f * inLight[1] && inLight[0] > 4.0f * inLight[2], "it has the color of the material");
    check(inShadow[0] < 0.6f * inLight[0], "and is darker where no light falls");
    check(inShadow[2] / inShadow[0] > 1.2f * inLight[2] / inLight[0], "and cooler");

    MarkEdits plaster = marked();
    plaster.material = 0.0f;
    colored(&things, sheet(30.0f), plaster);
    const GfVec3f white = meanOf(draw(&things.scene, lit), 0.9);
    check(white[0] > 0.6f && white[1] > 0.6f, "with none of its material it is white");

    // A style says the medium and the color. Its width does not count.
    StyleEdits edits;
    edits.color = GfVec3f(0.1f, 0.5f, 0.1f);
    edits.width = 0.5f;
    things.scene.setStyle(style, edits);
    MarkEdits styled = marked();
    styled.style = style;
    colored(&things, sheet(30.0f), styled);
    RenderStats stats, other;
    const Image green = draw(&things.scene, lit, &stats);
    const GfVec3f mean = meanOf(green, 0.9);
    check(mean[1] > 3.0f * mean[0] && inkOf(green) > 0.999, "a color of the style takes the place of the material's");
    edits.medium = Medium::kPastel;
    things.scene.setStyle(style, edits);
    things.scene.applyEdits();
    const double chalk = inkOf(draw(&things.scene, lit, &other));
    check(chalk > 0.5 && chalk < 0.97 && other.surfaceMarks > 100, "chalk leaves some paper: " + text(chalk));
    edits.medium = Medium::kWatercolor;
    things.scene.setStyle(style, edits);
    things.scene.applyEdits();
    const double washed = inkOf(draw(&things.scene, lit, &other));
    check(washed > 0.999 && other.surfaceMarks < 200 && other.surfaceMarks < stats.surfaceMarks, "watercolor has flat tones alone");
    // What is thin keeps its light beside something of the same color, and leaves no paper open.
    Things strips;
    strips.scene.setStyle(style, edits);
    strips.add(sheet(30.0f, -1.0f), styled);
    strips.add(quad({-0.02f, -1.0f, 0.02f}, {0.02f, -1.0f, -0.02f}, {0.02f, 1.0f, -0.02f}, {-0.02f, 1.0f, 0.02f}), styled);
    const Frame aside = marksOnly(frameOf(300, 300), GfVec3d(-0.7, 0, 0.7));
    const GfVec3f strip = meanOf(draw(&strips.scene, aside), 0.3, 0.498, 0.502), beside = meanOf(draw(&strips.scene, aside), 0.3, 0.6, 0.9);
    check(std::abs(strip[1] - beside[1]) > 0.1f, "a strip of four pixels has its own tone: " + text(double(strip[1])) + " beside " +
                                                     text(double(beside[1])));
    Things wire;
    wire.scene.setStyle(style, edits);
    wire.add(quad({0.0f, -1.0f, 0}, {0.01f, -1.0f, 0}, {0.01f, 1.0f, 0}, {0.0f, 1.0f, 0}), styled);
    const Image thin = draw(&wire.scene, lit);
    size_t bare = 0;
    for (int y = 80; y < 220; ++y)
        bare += std::max(inkAt(thin, 149, y), inkAt(thin, 150, y)) < 0.5f;
    check(bare == 0, "one of a pixel is painted: " + std::to_string(bare) + " are open");
    edits.show = false;
    things.scene.setStyle(style, edits);
    things.scene.applyEdits();
    check(inkOf(draw(&things.scene, lit)) == 0.0, "one that shows nothing paints nothing");

    // Two materials side by side: no stroke takes its color along to the other.
    MeshInput halves;
    halves.points = {{-5, -5, 0}, {0, -5, 0}, {5, -5, 0}, {-5, 5, 0}, {0, 5, 0}, {5, 5, 0}};
    halves.triangles = {{0, 1, 4}, {0, 4, 3}, {1, 2, 5}, {1, 5, 4}};
    halves.triangleFaces = {0, 0, 1, 1};
    colored(&things, halves, marked(), {0, 1});
    const Image both = draw(&things.scene, lit);
    size_t wrong = 0;
    for (int y = 0; y < 300; ++y)
        for (int x = 0; x < 300; ++x)
            if (std::abs(x - 150) > 9)
            {
                const float* const color = &both.color[4 * (size_t(y) * 300 + size_t(x))];
                wrong += (color[0] > color[2]) != (x < 150);
            }
    check(wrong == 0, "each part keeps its color: " + std::to_string(wrong));

    // What is painted throws and gets shadows as all else.
    Things shaded;
    colored(&shaded, sheet(3.0f), marked());
    const double open = double(meanOf(draw(&shaded.scene, marksOnly(frameOf(300, 300))), 0.3, 0.35, 0.65)[0]);
    shaded.add(sheet(1.2f), {}, {GfMatrix4d().SetTranslate(GfVec3d(-4.0, 4.5, 5.0))});
    const double shadow = double(meanOf(draw(&shaded.scene, marksOnly(frameOf(300, 300))), 0.3, 0.35, 0.65)[0]);
    check(shadow < 0.7 * open, "a shadow falls on it: " + text(shadow) + " for " + text(open));
}

// How many strokes there are, and which way they go.
void testBrushes()
{
    const Frame lit = marksOnly(frameOf(400, 400), GfVec3d(0, 0, 1));
    const auto drawn = [&](const MeshInput& input, const MarkEdits& marks, RenderStats* stats) {
        Things things;
        things.add(input, marks);
        return draw(&things.scene, lit, stats);
    };
    MarkEdits marks = marked();
    marks.axis = GfVec3f(0, 1, 0);
    RenderStats stats;
    const GfVec2d level = changeIn(drawn(sheet(30.0f), marks, &stats));
    check(level[1] > 1.4 * level[0], "strokes go along the planes: " + text(level[1] / level[0]));
    marks.along = MarksAlong::kAcross;
    const GfVec2d upright = changeIn(drawn(sheet(30.0f), marks, &stats));
    check(upright[0] > 1.4 * upright[1], "or across them: " + text(upright[0] / upright[1]));

    // A tube that lies along x: around it, and along it.
    MeshInput tube;
    constexpr int kAround = 48, kAlong = 24;
    for (int i = 0; i <= kAlong; ++i)
        for (int j = 0; j < kAround; ++j)
            tube.points.push_back(GfVec3f(float(i) * 0.5f - 6.0f, 3.0f * float(std::cos(j * 2.0 * M_PI / kAround)),
                                          3.0f * float(std::sin(j * 2.0 * M_PI / kAround))));
    for (int i = 0; i < kAlong; ++i)
        for (int j = 0; j < kAround; ++j)
        {
            const int a = i * kAround + j, b = i * kAround + (j + 1) % kAround;
            tube.triangles.push_back(GfVec3i(a, b, b + kAround));
            tube.triangles.push_back(GfVec3i(a, b + kAround, a + kAround));
            tube.triangleFaces.insert(tube.triangleFaces.end(), 2, i * kAround + j);
        }
    MarkEdits form = marked();
    form.along = MarksAlong::kCurvature;
    const GfVec2d around = changeIn(drawn(tube, form, &stats));
    form.along = MarksAlong::kAcross;
    const GfVec2d lengthwise = changeIn(drawn(tube, form, &stats));
    check(around[0] > 1.3 * around[1] && lengthwise[1] > 1.3 * lengthwise[0],
          "around a tube and along it: " + text(around[0] / around[1]) + " and " + text(lengthwise[1] / lengthwise[0]));

    // More detail is more strokes, all over at 1, and none of the smaller ones at 0.
    std::vector<size_t> counts;
    for (const float detail : {0.0f, 0.1f, 0.5f, 0.8f, 1.0f})
    {
        MarkEdits some = marked();
        some.detail = detail;
        drawn(sheet(30.0f), some, &stats);
        counts.push_back(stats.surfaceMarks);
    }
    std::string all;
    for (const size_t count : counts)
        all += " " + std::to_string(count);
    check(std::is_sorted(counts.begin(), counts.end()) && counts[0] > 60 && counts[4] > 10 * counts[0] && counts[1] < 2 * counts[0],
          "the more detail the more strokes:" + all);
    MarkEdits usual = marked();
    drawn(sheet(30.0f), usual, &stats);
    check(stats.surfaceMarks == counts[2], "0.5 is the usual one");

    // A move by whole pixels moves all of it along.
    Things things;
    things.add(ball(60, 1.0), marked(), {GfMatrix4d().SetTranslate(GfVec3d(0.3, 0.2, 0.2))});
    things.add(sheet(1.7f, -1.0f), marked());
    Frame still = marksOnly(frameOf(400, 400));
    still.settings.styles.paper.isOnLines = true;
    Frame moved = still;
    moved.view = GfMatrix4d().SetTranslate(GfVec3d(0.13, 0.05, 0.0)) * still.view;  // 13 and 5 pixels
    const Image a = draw(&things.scene, still), b = draw(&things.scene, moved);
    size_t off = 0;
    for (int y = 20; y < 380; ++y)
        for (int x = 20; x < 380; ++x)
            for (size_t c = 0; c < 3; ++c)
                if (std::abs(a.color[4 * (size_t(y) * 400 + size_t(x)) + c] -
                             b.color[4 * (size_t(y + 5) * 400 + size_t(x + 13)) + c]) > 0.1f)
                {
                    ++off;
                    break;
                }
    check(off < 360 * 360 / 100, "a move by whole pixels moves all of it: " + std::to_string(off));
}

// Strokes stay where they are on an object, and come and go bit by bit.
void testCalm()
{
    const SdfPath style("/Style");
    const auto flat = [&](Things* things) {
        // The hairs and the relief of oil paint are as fine as a pixel.
        StyleEdits edits;
        edits.medium = Medium::kOil;
        edits.relief = edits.bristles = edits.mix = edits.runOut = 0.0f;
        things->scene.setStyle(style, edits);
        MarkEdits marks = marked(7.0f);
        marks.style = style;
        return marks;
    };
    Things things;
    const MarkEdits marks = flat(&things);
    things.add(ball(60, 1.0), marks, {GfMatrix4d().SetTranslate(GfVec3d(0.3, 0.2, 0.2))});
    things.add(sheet(2.2f, -1.0f), marks);
    Frame frame = marksOnly(frameOf(400, 400, false));
    frame.settings.markLight = GfVec3d(-1, 1, 1);
    double turning = 0.0, nearing = 0.0;
    for (int i = 0; i < 4; ++i)
    {
        turning = std::max(turning, changedOf(&things, turned(frame, i * 0.25), turned(frame, i * 0.25 + 0.25)));
        const auto closer = [&](int step) {
            Frame moved = frame;
            moved.view = frame.view * GfMatrix4d().SetTranslate(GfVec3d(0.0, 0.0, 0.03 * step));
            return moved;
        };
        nearing = std::max(nearing, changedOf(&things, closer(i), closer(i + 1)));
    }
    check(turning < 0.021 && nearing < 0.027, "little changes as the camera turns or gets closer: " + text(turning) + ", " + text(nearing));
    Frame lit = frame;
    lit.settings.markLight = GfVec3d(-0.98, 1, 1);
    const double lighting = changedOf(&things, frame, lit);
    check(lighting < 0.0075, "or as the light moves: " + text(lighting));

    double most = 0.0, least = 1.0;
    for (int i = 0; i < 4; ++i)
        for (const bool hasRest : {false, true})
        {
            Things one, two;
            one.add(bent(i * 12.0, hasRest), flat(&one));
            two.add(bent(i * 12.0 + 2.0, hasRest), flat(&two));
            const double changed = changedBetween(&one, &two, frame);
            (hasRest ? most : least) = hasRest ? std::max(most, changed) : std::min(least, changed);
        }
    check(most < 0.04 && most < 0.5 * least,
          "bending changes " + text(most) + " at most, and without a rest " + text(least) + " at least");
}

// A preview has the same lines, with a tone from fewer rays.
// A square with the coordinates of a texture, once all over it.
MeshInput textured(float half, const TfToken& name)
{
    MeshInput input = sheet(half);
    const GfVec2f corners[4] = {{0, 0}, {1, 0}, {1, 1}, {0, 1}};
    TextureCoordinates coordinates;
    coordinates.name = name;
    for (const GfVec3i& triangle : input.triangles)
        for (int k = 0; k < 3; ++k)
            coordinates.corners.push_back(corners[triangle[k]]);
    input.coordinates = {coordinates};
    return input;
}

// Paint has the colors of a texture where they are.
void testTexture()
{
    const SdfPath material("/Textured"), style("/Style");
    const TfToken st("st");
    const GfVec3f red(0.7f, 0.05f, 0.05f), blue(0.05f, 0.05f, 0.7f);
    int maps = 0, means = 0;
    // Columns of red and blue, so many of each.
    const auto columns = [&](int count) {
        ColorMaterial color;
        color.key = "columns " + std::to_string(count);
        color.load = [&means, red, blue] {
            ++means;
            return std::optional<GfVec3f>((red + blue) * 0.5f);
        };
        color.loadMap = [&maps, red, blue, count] {
            ++maps;
            std::vector<GfVec3f> values;
            for (int y = 0; y < 256; ++y)
                for (int x = 0; x < 256; ++x)
                    values.push_back(x * 2 * count / 256 % 2 ? blue : red);
            return std::make_shared<const ColorMap>(256, 256, std::move(values), ClearMap::Layout(), GfVec3f(0.0f));
        };
        color.coordinates = TfToken("st");
        color.fallback = GfVec2d(0.25, 0.5);
        return color;
    };
    const auto place = [&](Things* things, const MeshInput& input, const MarkEdits& marks, const ColorMaterial& color) {
        const auto mesh = std::make_shared<Mesh>();
        mesh->build(input);
        Placement placement;
        placement.instances = {GfMatrix4d(1.0)};
        placement.styles = {{}};
        placement.styles[0].marks = marks;
        placement.instanceStyles = {0};
        placement.mirror.material = material;
        things->scene.setColorMaterial(material, color);
        things->scene.setMesh(SdfPath("/Textured"), mesh, placement);
        things->scene.applyEdits();
    };
    // How many pixels have the color of the other column, farther from a border than so many.
    const auto wrongIn = [](const Image& image, int count, double beside) {
        size_t wrong = 0;
        for (int y = 0; y < image.height; ++y)
            for (int x = 0; x < image.width; ++x)
            {
                const double at = (x + 0.5) * 2 * count / image.width, off = std::abs(at - std::round(at)) * image.width / (2 * count);
                const float* const color = &image.color[4 * (size_t(y) * size_t(image.width) + size_t(x))];
                wrong += off > beside && (color[0] > color[2]) != (int(at) % 2 == 0);
            }
        return double(wrong) / double(image.width * image.height);
    };
    const Frame lit = marksOnly(frameOf(400, 400), GfVec3d(0, 0, 1));
    Things things;
    place(&things, textured(2.0f, st), marked(), columns(1));
    RenderStats calm, busy;
    const Image two = draw(&things.scene, lit, &calm);
    check(wrongIn(two, 1, 9.0) < 0.001, "each half has its own color: " + text(wrongIn(two, 1, 9.0)));
    check(inkOf(two) > 0.999, "nothing is open");
    check(maps == 1 && means == 0, "the texture is read once, and no mean is asked for");
    place(&things, textured(2.0f, st), marked(), columns(6));
    const Image many = draw(&things.scene, lit, &busy);
    check(wrongIn(many, 6, 9.0) < 0.01, "so have narrow ones: " + text(wrongIn(many, 6, 9.0)));
    check(busy.surfaceMarks > calm.surfaceMarks * 5 / 4, "smaller brushes come to where the color changes: " +
                                                             std::to_string(busy.surfaceMarks) + " for " + std::to_string(calm.surfaceMarks));

    // Columns that are far smaller than a brush are one color, and no noise.
    place(&things, textured(2.0f, st), marked(), columns(128));
    const Image fine = draw(&things.scene, lit, &busy);
    size_t own = 0;
    for (size_t i = 0; i < fine.color.size(); i += 4)
        own += fine.color[i] > 3.0f * fine.color[i + 2] || fine.color[i + 2] > 3.0f * fine.color[i];
    check(own == 0, "what is smaller than a brush is mixed: " + std::to_string(own));
    check(busy.surfaceMarks < calm.surfaceMarks * 5 / 4, "and calls for no small ones");

    // Flat areas have the few colors of the texture.
    StyleEdits edits;
    edits.medium = Medium::kWatercolor;
    things.scene.setStyle(style, edits);
    MarkEdits washed = marked();
    washed.style = style;
    place(&things, textured(2.0f, st), washed, columns(6));
    const Image flat = draw(&things.scene, lit);
    check(wrongIn(flat, 6, 3.0) < 0.001 && inkOf(flat) > 0.999, "so has watercolor: " + text(wrongIn(flat, 6, 3.0)));

    // Without what it takes to look a place up.
    const auto isAll = [&](const Image& image, bool isRed) {
        const GfVec3f mean = meanOf(image, 0.9);
        return isRed ? mean[0] > 4.0f * mean[2] : std::abs(mean[0] - mean[2]) < 0.3f * mean[0];
    };
    MeshInput bare = sheet(2.0f);
    place(&things, bare, marked(), columns(1));
    check(isAll(draw(&things.scene, lit), false), "it has the mean color with coordinates that can't be read");
    bare.absentCoordinates = {st};
    place(&things, bare, marked(), columns(1));
    check(isAll(draw(&things.scene, lit), true), "and that of the material's own place without any");
    ColorMaterial lost = columns(1);
    lost.key = "lost";
    lost.loadMap = [] { return std::shared_ptr<const ColorMap>(); };
    place(&things, textured(2.0f, st), marked(), lost);
    const GfVec3f white = meanOf(draw(&things.scene, lit), 0.9);
    check(white[0] > 0.6f && white[1] > 0.6f && white[2] > 0.5f, "one that can't be read is white");
    ColorMaterial apart = columns(1);
    apart.key = "apart";
    apart.loadMap = nullptr;
    place(&things, textured(2.0f, st), marked(), apart);
    check(isAll(draw(&things.scene, lit), false) && means == 1, "one without a map has its mean");

    // Some of it, and none.
    MarkEdits some = marked();
    some.material = 0.0f;
    place(&things, textured(2.0f, st), some, columns(1));
    const GfVec3f plaster = meanOf(draw(&things.scene, lit), 0.9);
    check(plaster[1] > 0.6f, "none of it is white");

    // It stays on the object as the camera moves, and as evenly as paint of one color.
    Things moving;
    edits.medium = Medium::kOil;
    edits.relief = edits.bristles = edits.mix = edits.runOut = 0.0f;
    moving.scene.setStyle(style, edits);
    MarkEdits marks = marked(7.0f);
    marks.style = style;
    place(&moving, textured(1.8f, st), marks, columns(4));
    Frame frame = marksOnly(frameOf(400, 400, false));
    frame.settings.markLight = GfVec3d(-1, 1, 1);
    double turning = 0.0, nearing = 0.0;
    for (int i = 0; i < 4; ++i)
    {
        turning = std::max(turning, changedOf(&moving, turned(frame, i * 0.25), turned(frame, i * 0.25 + 0.25)));
        const auto closer = [&](int step) {
            Frame moved = frame;
            moved.view = frame.view * GfMatrix4d().SetTranslate(GfVec3d(0.0, 0.0, 0.03 * step));
            return moved;
        };
        nearing = std::max(nearing, changedOf(&moving, closer(i), closer(i + 1)));
    }
    check(turning < 0.05 && nearing < 0.05, "little changes as the camera turns or gets closer: " + text(turning) + ", " + text(nearing));
}

// A rough picture has everything in its place, whatever part of the image the camera sees.
void testRough()
{
    Things things;
    MarkEdits marks = marked();
    marks.marks = SurfaceMarks::kPaint;
    things.add(ball(60, 2.0), marks);
    things.add(sheet(3.0f, -1.0f), marks);
    for (const GfRect2i& window : {GfRect2i(GfVec2i(0), 301, 303), GfRect2i(GfVec2i(40, 31), 221, 240), GfRect2i(GfVec2i(-51, -20), 400, 343)})
        for (const double fullHeight : {0.0, 540.0})
        {
            Frame frame = marksOnly(frameOf(301, 303), GfVec3d(-1, 1, 1));
            frame.window = window;
            frame.fullHeight = fullHeight;
            frame.settings.styles.referenceHeight = 1080.0f;
            const Image whole = draw(&things.scene, frame);
            Image rough;
            RenderStats stats;
            check(renderRough(things.scene, frame, kGoOn, &rough, &stats) && stats.isPainted, "it is drawn");
            check(rough.width == whole.width && rough.height == whole.height && rough.color.size() == whole.color.size(), "as large");
            double off = 0.0;
            size_t others = 0, painted = 0;
            for (size_t p = 0; p < whole.primId.size(); ++p)
            {
                painted += whole.primId[p] >= 0;
                others += (whole.color[4 * p + 3] > 0.5f) != (rough.color[4 * p + 3] > 0.5f) || whole.primId[p] != rough.primId[p];
                for (size_t c = 4 * p; c < 4 * p + 3; ++c)
                    off += std::abs(double(whole.color[c]) - double(rough.color[c])) / double(3 * whole.primId.size());
            }
            check(painted > whole.primId.size() / 5 && double(others) < 0.02 * double(whole.primId.size()) && off < 0.08,
                  "in the same places: " + text(double(others) / double(whole.primId.size())) + " elsewhere, " + text(off) + " off");
        }
}

// What paint is laid on with, what it is mixed from, and how far it is finished.
void testLooks()
{
    const SdfPath green("/Green");
    const GfVec3f own(0.2f, 0.5f, 0.25f);
    const auto drawn = [&](const MarkEdits& marks, const std::function<void(Frame*)>& edit = {}) {
        Scene scene;
        const auto mesh = std::make_shared<Mesh>();
        mesh->build(sheet(30.0f));
        Placement placement;
        placement.instances = {GfMatrix4d(1.0)};
        placement.styles = {{}};
        placement.styles[0].marks = marks;
        placement.instanceStyles = {0};
        placement.mirror.material = green;
        scene.setColorMaterial(green, {own, nullptr, ""});
        scene.setMesh(SdfPath("/Sheet"), mesh, placement);
        scene.applyEdits();
        Frame frame = marksOnly(frameOf(300, 300), GfVec3d(0, 0, 1));
        if (edit)
            edit(&frame);
        return draw(&scene, frame);
    };
    // How far colors are from their mean.
    const auto spreadOf = [&](const Image& image) {
        const GfVec3f mean = meanOf(image, 0.9);
        double sum = 0.0;
        for (size_t i = 0; i < image.color.size(); i += 4)
            sum += double((GfVec3f(&image.color[i]) - mean).GetLength());
        return sum / double(image.color.size() / 4);
    };
    MarkEdits strokes = marked(), touches = marked(), knife = marked();
    touches.brush = PaintBrush::kTouches;
    knife.brush = PaintBrush::kKnife;
    const Image usual = drawn(strokes), touched = drawn(touches), slabs = drawn(knife);
    check(inkOf(touched) > 0.999 && inkOf(slabs) > 0.999, "touches and slabs leave nothing open");
    check(spreadOf(touched) > 2.0 * spreadOf(usual), "touches are of purer colors: " + text(spreadOf(touched)) + " and " + text(spreadOf(usual)));
    const GfVec3f from = meanOf(touched, 0.9), to = meanOf(usual, 0.9);
    check((from - to).GetLength() < 0.06f, "which are the same one from far away: " + text(double((from - to).GetLength())));
    check(slabs.color != usual.color, "a knife paints otherwise");
    touches.variety = 0.0f;
    check(spreadOf(drawn(touches)) < 0.5 * spreadOf(touched), "without variety they are alike");

    // No blue is on the palette.
    const std::vector<GfVec3f> few = {GfVec3f(0.9f), GfVec3f(0.5f, 0.04f, 0.02f), GfVec3f(0.01f)};
    const Pigments pigments(few);
    for (const GfVec3f& one : few)
        check((pigments.nearest(one) - one).GetLength() < 0.06f, "a pigment is there as it is");
    const GfVec3f gray = pigments.nearest(GfVec3f(0.1f, 0.2f, 0.6f));
    check(gray[2] < 1.3f * gray[0] + 0.02f, "a blue is a gray: " + text(double(gray[0])) + " and " + text(double(gray[2])));
    const GfVec3f mixed = mixPaint({GfVec3f(0.9f), GfVec3f(0.01f)}, {1.0f, 1.0f});
    check(mixed[0] < 0.2f, "black is stronger than white: " + text(double(mixed[0])));
    MarkEdits limited = marked();
    limited.pigments = few;
    const GfVec3f mean = meanOf(drawn(limited), 0.9);
    check(mean[1] < 1.15f * mean[0], "nothing is green without a green on the palette");

    // Left unfinished, it is open at the border and not around its focus.
    const auto openAt = [](const Image& image, int x, int y) {
        size_t open = 0;
        for (int dy = -10; dy <= 10; ++dy)
            for (int dx = -10; dx <= 10; ++dx)
                open += inkAt(image, x + dx, y + dy) < 0.5f;
        return open;
    };
    const Image unfinished = drawn(strokes, [](Frame* frame) { frame->settings.unfinished = 0.6f; });
    check(openAt(unfinished, 150, 150) == 0 && openAt(unfinished, 12, 12) > 400 && openAt(unfinished, 287, 287) > 400, "only its middle is painted");
    const Image aside = drawn(strokes, [](Frame* frame) {
        frame->settings.unfinished = 0.6f;
        frame->settings.paintFocus = GfVec2f(0.1f, 0.1f);
    });
    check(openAt(aside, 30, 30) == 0 && openAt(aside, 287, 287) > 400, "or another part of it");
}

// Paint can have a few colors from shadow to light in place of those of the materials.
void testColors()
{
    const SdfPath style("/Style");
    const std::vector<GfVec3f> colors = {{0.0f, 0.0f, 0.6f}, {0.6f, 0.0f, 0.0f}, {0.0f, 0.6f, 0.0f}};
    StyleEdits edits;
    edits.medium = Medium::kOil;
    edits.color = GfVec3f(1.0f);
    edits.relief = edits.bristles = edits.mix = edits.runOut = 0.0f;
    const auto drawn = [&](const MarkEdits& marks, const GfVec3d& light) {
        Things things;
        things.scene.setStyle(style, edits);
        things.add(sheet(30.0f), marks);
        return draw(&things.scene, marksOnly(frameOf(300, 300), light));
    };
    // How much of a picture each color has, if no other one is in it. Strokes are a bit lighter or darker than it.
    const auto sharesOf = [](const Image& image, const std::vector<GfVec3f>& wanted) {
        std::vector<double> shares(wanted.size() + 1, 0.0);
        for (size_t i = 0; i < image.color.size(); i += 4)
        {
            const GfVec3f color(&image.color[i]);
            size_t is = wanted.size();
            for (size_t k = 0; k < wanted.size(); ++k)
                if ((color - wanted[k]).GetLength() < 0.08f * wanted[k].GetLength())
                    is = k;
            shares[is] += 4.0 / double(image.color.size());
        }
        return shares;
    };
    MarkEdits marks = marked();
    marks.style = style;
    marks.colors = colors;
    const std::vector<double> lit = sharesOf(drawn(marks, GfVec3d(0, 0, 1)), colors), dark = sharesOf(drawn(marks, GfVec3d(1, 0, -1)), colors);
    check(lit[2] > 0.98, "the last one is that of the light, whatever the style says: " + text(lit[2]));
    check(dark[0] > 0.2 && dark[0] + dark[1] > 0.9 && dark[2] == 0.0, "the shadow has the others: " + text(dark[0]) + ", " + text(dark[1]));

    // In watercolor there are as many flat tones as colors.
    edits.medium = Medium::kWatercolor;
    Things round;
    round.scene.setStyle(style, edits);
    round.add(ball(60, 1.0), marks);
    round.add(sheet(30.0f, -1.0f), marks);
    const std::vector<double> flat = sharesOf(draw(&round.scene, marksOnly(frameOf(300, 300), GfVec3d(-1, 1, 0.4))), colors);
    check(flat[0] > 0.01 && flat[1] > 0.05 && flat[2] > 0.05 && flat[3] < 0.05,
          "a ball before a wall has each of them: " + text(flat[0]) + ", " + text(flat[1]) + ", " + text(flat[2]) + " and " + text(flat[3]) + " else");

    // Eight are the most, and none is the material again, also below a prim with some.
    MarkEdits many = marks;
    many.colors->resize(kMostMarkColors, GfVec3f(0.5f, 0.5f, 0.0f));
    check(inkOf(drawn(many, GfVec3d(0, 0, 1))) > 0.999, "as many as there can be");
    MarkEdits none;
    none.colors.emplace();
    const MarkEdits own = none.over(marks), passed = MarkEdits().over(marks);
    check(own.colors && own.colors->empty() && passed.colors == marks.colors, "a prim has those of the ones above, or none");
    check(own < marks && !(marks < own) && !(marks < passed) && !(passed < marks), "other colors are other marks");
    MarkEdits plain = marks;
    plain.colors.reset();
    check(drawn(own, GfVec3d(0, 0, 1)).color == drawn(plain, GfVec3d(0, 0, 1)).color, "none of them is the color there was");
}

// Small strokes go along the border of an object, whatever the way of its surface is.
void testBorders()
{
    const SdfPath style("/Style");
    const Frame frame = marksOnly(frameOf(400, 400), GfVec3d(0, 0, 1));
    const auto drawn = [&](const MeshInput& input, float detail, bool isPreview) {
        Things things;
        StyleEdits edits;
        edits.medium = Medium::kOil;
        edits.relief = edits.bristles = edits.mix = edits.runOut = 0.0f;
        things.scene.setStyle(style, edits);
        MarkEdits marks = marked();
        marks.style = style;
        marks.detail = detail;
        marks.axis = GfVec3f(0, 1, 0);
        things.add(input, marks);
        Frame own = frame;
        own.settings.preview = isPreview;
        return draw(&things.scene, own);
    };
    // How much the color changes from a pixel to the next one along the sides that strokes meet head-on, and how far they
    // get over them, in pixels.
    const auto seen = [](const Image& image) {
        double changes = 0.0, over = 0.0;
        for (int y = 70; y < 330; ++y)
            for (const auto [side, out] : {std::pair(50, -1), std::pair(349, 1)})
            {
                for (int i = 2; i < 6; ++i)
                {
                    const size_t at = 4 * (size_t(y) * 400 + size_t(side - out * i));
                    changes += std::abs(double(image.color[at] - image.color[at + 1600]));
                }
                for (int i = 1; i < 30; ++i)
                    over += double(inkAt(image, side + out * i, y));
            }
        return GfVec2d(changes / (4.0 * 260.0 * 2.0), over / (260.0 * 2.0));
    };
    const MeshInput square = sheet(1.5f);
    const Image whole = drawn(square, 0.5f, false), quick = drawn(square, 0.5f, true);
    const GfVec2d torn = seen(drawn(square, 0.0f, false)), held = seen(whole), quickly = seen(quick);
    check(held[0] < 0.007 && quickly[0] < 0.008,
          "strokes go along a border that the way of the surface meets: " + text(held[0]) + ", and in a preview " + text(quickly[0]));
    check(held[1] < 1.6 && quickly[1] < 1.6 && torn[1] > 2.0 * held[1],
          "they do not get far over it, as the widest brush does alone: " + text(held[1]) + " and " + text(torn[1]));

    // What is seen is the same for a preview, which looks at fewer pixels.
    size_t others = 0;
    for (size_t i = 0; i < whole.primId.size(); ++i)
        others += whole.primId[i] != quick.primId[i] || whole.elementId[i] != quick.elementId[i];
    check(others < whole.primId.size() / 50, "a preview has the same ids: " + std::to_string(others));

    // Something thin has a border on both sides, and is painted all the same.
    const Image thin = drawn(sheet(0.03f), 0.5f, false);
    check(inkAt(thin, 199, 199) > 0.9f && inkAt(thin, 201, 201) > 0.9f, "what is thinner than a brush is painted");
}

void testPreview()
{
    Things things;
    things.add(ball(60, 1.0), marked(), {GfMatrix4d().SetTranslate(GfVec3d(0.3, 0.2, 0.2))});
    things.add(sheet(1.7f, -1.0f), marked());
    const Frame whole = marksOnly(frameOf(400, 400, false));
    Frame quick = whole;
    quick.settings.preview = true;
    const Image a = draw(&things.scene, whole), b = draw(&things.scene, quick);
    size_t off = 0;
    for (int y = 0; y < 400; ++y)
        for (int x = 0; x < 400; ++x)
            off += std::abs(inkAt(a, x, y) - inkAt(b, x, y)) > 0.5f;
    check(a.color != b.color && off < 160000 / 50, "a preview is a bit different: " + std::to_string(off));
    check(isNear(inkOf(a), inkOf(b), 0.01), "with as much ink: " + text(inkOf(a)) + " and " + text(inkOf(b)));
    double most = 0.0;
    for (int i = 0; i < 4; ++i)
        most = std::max(most, changedOf(&things, turned(quick, i * 1.0), turned(quick, i * 1.0 + 1.0)));
    // The hairs of oil paint are as fine as a pixel.
    check(most < (kind == SurfaceMarks::kPaint ? 0.25 : 0.1), "a turn of a degree changes little there, too: " + text(most));
    check(fileOf(&things.scene, whole) == fileOf(&things.scene, quick), "a file is the same");

    // Wherever it is stopped, it says so, and the next picture is whole.
    size_t stops = 0;
    for (int last = 1; last < 20000; last = last * 3 / 2 + 1)
    {
        std::atomic<int> calls{0};
        Image image;
        RenderStats stats;
        if (render(things.scene, whole, [&] { return ++calls > last; }, &image, &stats))
            break;
        ++stops;
    }
    check(stops > 5 && draw(&things.scene, whole).color == a.color, "stopped anywhere, it starts again: " + std::to_string(stops));
}

size_t timesIn(const std::string& text, const std::string& what)
{
    size_t times = 0;
    for (size_t at = text.find(what); at != std::string::npos; at = text.find(what, at + what.size()))
        ++times;
    return times;
}

GfVec3f colorAt(const Image& image, int x, int y)
{
    const float* const color = &image.color[4 * (size_t(y) * size_t(image.width) + size_t(x))];
    return GfVec3f(color[0], color[1], color[2]);
}

// Sheets lie on each other as what they show does, and throw shadows to the lower right.
void testPaper()
{
    const GfVec3f red(0.8f, 0.05f, 0.05f), blue(0.05f, 0.05f, 0.8f);
    MarkEdits front = marked(), back = front;
    front.sheets = back.sheets = 1;
    front.curl = back.curl = 0.0f;
    front.shadow = 12.0f;
    front.colors = {red};
    back.colors = {blue};
    const Frame frame = marksOnly(frameOf(400, 400), GfVec3d(0, 0, 1));
    for (const bool isFirst : {false, true})
    {
        Things things;
        if (isFirst)
            things.add(sheet(0.8f, 1.0f), front);
        things.add(sheet(1.6f, -1.0f), back);
        if (!isFirst)
            things.add(sheet(0.8f, 1.0f), front);
        RenderStats stats;
        const Image image = draw(&things.scene, frame, &stats);
        check(stats.surfaceMarks == 2, "two sheets: " + std::to_string(stats.surfaceMarks));
        check(colorAt(image, 200, 200)[0] > 0.6f && colorAt(image, 200, 200)[2] < 0.1f, "the nearer one is on top");
        check(colorAt(image, 60, 200)[2] > 0.6f && colorAt(image, 60, 200)[0] < 0.1f, "the other one around it");
        check(image.primId[200 * 400 + 200] == (isFirst ? 0 : 1) && image.primId[200 * 400 + 60] == (isFirst ? 1 : 0), "each has its id");
        // Its sides are at 120 and 280.
        const float right = colorAt(image, 284, 200)[2], left = colorAt(image, 116, 200)[2], low = colorAt(image, 200, 116)[2],
                    high = colorAt(image, 200, 284)[2];
        check(right < 0.75f * left && low < 0.75f * high, "its shadow falls to the lower right: " + text(right) + " and " + text(left));
        // That of the other one falls on nothing, and is seen.
        check(inkAt(image, 363, 200) > 0.2f && inkAt(image, 363, 200) < 0.6f && inkAt(image, 30, 200) == 0.0f, "on nothing, too");
        check(colorAt(image, 363, 200).GetLength() < 0.02f, "where it is dark and has no color");
    }

    // One with a hole in what is before it shows no gap between the two, also where scissors cut simpler than that.
    Things things;
    front.spacing = back.spacing = 30.0f;
    front.shadow = back.shadow = 0.0f;
    things.add(sheet(1.6f, -1.0f), back);
    things.add(ball(40, 0.9), front);
    const Image image = draw(&things.scene, frame);
    float least = 1.0f;
    for (int y = 60; y < 340; ++y)
        for (int x = 60; x < 340; ++x)
            least = std::min(least, inkAt(image, x, y));
    check(least > 0.999f, "nothing is open between them: " + text(least));

    // As many sheets as tones, each in its place.
    MarkEdits lit = marked();
    lit.colors = {GfVec3f(0.1f, 0, 0), GfVec3f(0, 0.4f, 0), GfVec3f(0, 0, 0.9f)};
    Things round;
    round.add(ball(60, 1.6), lit);
    RenderStats stats;
    const Image tones = draw(&round.scene, marksOnly(frameOf(400, 400), GfVec3d(-1, 0, 0.3)), &stats);
    check(stats.surfaceMarks >= 2 && stats.surfaceMarks <= 3, "three tones are at most three sheets: " + std::to_string(stats.surfaceMarks));
    check(colorAt(tones, 90, 200)[2] > 0.7f && colorAt(tones, 340, 200)[1] > 0.25f && colorAt(tones, 340, 200)[2] < 0.05f,
          "the light is on the side of the light: " + text(colorAt(tones, 90, 200)[2]) + ", " + text(colorAt(tones, 340, 200)[1]));

    // The same paper goes along with the object, by whole pixels.
    const auto movedBy = [&](double pixels) {
        Things moved;
        moved.add(ball(60, 1.0), lit, {GfMatrix4d().SetTranslate(GfVec3d(pixels * 0.01, 0, 0))});
        return draw(&moved.scene, marksOnly(frameOf(400, 400), GfVec3d(-1, 0, 0.3)));
    };
    const Image here = movedBy(0), there = movedBy(20);
    double off = 0.0, most = 0.0;
    for (int y = 0; y < 400; ++y)
        for (int x = 0; x < 380; ++x)
        {
            const double one = double((colorAt(here, x, y) - colorAt(there, x + 20, y)).GetLength());
            off += one / (400.0 * 380.0);
            most += one > 0.05 ? 1.0 / (400.0 * 380.0) : 0.0;
        }
    check(off < 0.002 && most < 0.005, "its grain goes along: " + text(off) + ", " + text(most));
}

// A rough picture is made of larger pixels, which are not to be seen as steps in a border.
void testSmooth()
{
    MarkEdits plain = marked();
    plain.sheets = 1;
    plain.shadow = plain.curl = 0.0f;
    plain.colors = {GfVec3f(0.8f, 0.1f, 0.1f)};
    Things things;
    things.add(ball(120, 1.5), plain);
    Image image;
    RenderStats stats;
    check(renderRough(things.scene, marksOnly(frameOf(800, 800)), [] { return false; }, &image, &stats), "it is drawn");
    // How far the border is from the middle, in each direction.
    constexpr int kWays = 720;
    std::vector<double> away;
    for (int i = 0; i < kWays; ++i)
    {
        const double angle = 2.0 * M_PI * i / kWays;
        double at = 200.0;
        while (at < 395.0 && inkAt(image, int(400.0 + at * std::cos(angle)), int(400.0 + at * std::sin(angle))) > 0.5f)
            at += 0.25;
        away.push_back(at);
    }
    // By hand it goes in and out slowly. A step is off from what is around it.
    double off = 0.0;
    constexpr int kAround = 4;
    for (int i = 0; i < kWays; ++i)
    {
        double mean = 0.0;
        for (int k = -kAround; k <= kAround; ++k)
            mean += away[size_t((i + k + kWays) % kWays)] / (2 * kAround + 1);
        off += (away[size_t(i)] - mean) * (away[size_t(i)] - mean) / kWays;
    }
    check(std::sqrt(off) < 0.45, "its border has no steps: " + text(std::sqrt(off)));
}

// Which one lies on which, and what becomes of specks.
void testPile()
{
    using Pairs = std::map<std::pair<int, int>, float>;
    const auto is = [](const std::vector<int>& order, const std::vector<int>& due) { return order == due; };
    check(is(pileUp({1, 3, 2}, {}), {1, 2, 0}), "the farthest is the lowest");
    check(is(pileUp({1, 3, 2}, Pairs{{{0, 1}, 5.0f}}), {2, 0, 1}), "but for what is seen to lie on another one");
    check(is(pileUp({1, 3, 2}, Pairs{{{0, 1}, -5.0f}}), {1, 2, 0}), "or below it");
    check(is(pileUp({3, 2, 1}, Pairs{{{0, 1}, 9.0f}, {{1, 2}, 9.0f}, {{0, 2}, -1.0f}}), {0, 1, 2}), "the least of a circle is given up");
    check(pileUp({}, {}).empty(), "nothing is no pile");

    std::vector<PaperPiece> pieces(3);
    pieces[0].object = pieces[1].object = 4;
    pieces[2].object = 5;
    PaperView view;
    view.width = view.height = 20;
    view.pieces.assign(400, 0);
    view.pieces[20 * 5 + 5] = 1;
    view.pieces[20 * 5 + 15] = 2;
    for (int y = 10; y < 16; ++y)
        for (int x = 4; x < 10; ++x)
            view.pieces[size_t(20 * y + x)] = 1;
    joinSpecks(pieces, 9.0, &view);
    check(view.pieces[20 * 5 + 5] == 0, "a speck goes to the color around it");
    check(view.pieces[20 * 5 + 15] == 2, "but not to another object");
    check(view.pieces[20 * 12 + 6] == 1, "what is larger stays");
}

// Files have sheets as shapes, or the cuts alone.
void testCuts()
{
    MarkEdits front = marked(), back = front;
    front.colors = {GfVec3f(1, 0, 0)};
    back.colors = {GfVec3f(0, 0, 1)};
    Things things;
    things.add(sheet(1.6f, -1.0f), back);
    things.add(sheet(0.8f, 1.0f), front);
    Frame frame = marksOnly(frameOf(400, 400), GfVec3d(0, 0, 1));
    const std::string file = fileOf(&things.scene, frame);
    check(timesIn(file, "<g id=\"paper\">") == 1 && timesIn(file, "<g id=\"paper-") == 2, "a group for each piece");
    check(timesIn(file, "fill=\"#ff0000\"") == 1 && timesIn(file, "fill=\"#0000ff\"") == 1, "with a shape in its color");
    check(file.find("#0000ff") < file.find("#ff0000"), "from the lowest to the highest");
    check(timesIn(file, "opacity=") == 2, "each has a shadow");

    frame.settings.svgCuts = true;
    const std::string cuts = fileOf(&things.scene, frame);
    check(timesIn(cuts, "inkscape:groupmode=\"layer\"") == 2 && timesIn(cuts, "<path") == 2, "a layer with one path for each sheet");
    check(timesIn(cuts, "fill=\"#") == 0 && timesIn(cuts, "opacity") == 0, "and no areas");
    check(timesIn(cuts, "M") == 2, "nobody cuts a hole that nobody sees: " + std::to_string(timesIn(cuts, "M")));

    Things none;
    none.add(sheet(1.6f), MarkEdits());
    check(timesIn(fileOf(&none.scene, frame), "<path") == 0, "without paper there is nothing to cut");
}

}  // namespace

int main(int argc, char** argv)
{
    const std::map<std::string, void (*)()> cases = {{"ink", testInk},     {"inside", testInside}, {"still", testStill},
                                                     {"parts", testParts}, {"file", testFile},     {"clear", testClear},
                                                     {"odd", testOdd},     {"ends", testEnds},     {"fold", testFold},
                                                     {"preview", testPreview}, {"dots", testDots},
                                                     {"pattern", testPattern}, {"bend", testBend},
                                                     {"strokes", testStrokes}, {"fill", testFill}, {"gap", testGap},
                                                     {"paint", testPaint}, {"brushes", testBrushes}, {"calm", testCalm},
                                                     {"texture", testTexture},        {"borders", testBorders},
                                                     {"colors", testColors},
                                                     {"rough", testRough}, {"looks", testLooks}, {"paper", testPaper}, {"smooth", testSmooth}, {"pile", testPile}, {"cuts", testCuts}};
    const auto found = argc > 1 ? cases.find(argv[1]) : cases.end();
    if (found == cases.end())
    {
        std::fprintf(stderr, "usage: surface_marks_test <case> [dots|strokes|paint|paper]\n");
        return 2;
    }
    const std::string name = argv[1], of = argc > 2 ? argv[2] : name;
    if (of == "dots")
        kind = SurfaceMarks::kDots;
    if (of == "strokes")
        kind = SurfaceMarks::kHatching;
    if (of == "paint" || of == "brushes" || of == "calm" || of == "texture" || of == "borders" || of == "colors" || of == "rough" || of == "looks")
        kind = SurfaceMarks::kPaint;
    if (of == "paper" || of == "smooth" || of == "cuts")
        kind = SurfaceMarks::kPaper;
    found->second();
    return failures == 0 ? 0 : 1;
}
