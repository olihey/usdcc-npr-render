// A painted frame that others follow, without Hydra: what comes back as it was painted, what goes along, and what is made up.
#include "core/paintOver.h"
#include "core/renderer.h"
#include "core/scene.h"
#include "solids.h"

#include <pxr/base/gf/rotation.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

using namespace pxr;
using namespace usdcc_npr;

namespace {

constexpr int kSide = 200;
const SdfPath kBall("/Ball"), kGround("/Ground"), kOther("/Other");

Frame frameFor(const GfVec3d& light = GfVec3d(0, 0, 1))
{
    Frame frame = frameOf(kSide, kSide);
    frame.settings.styles.line.show = false;
    frame.settings.pickSurfaces = false;
    frame.settings.markLight = light;
    return frame;
}

void place(Scene* scene, const SdfPath& id, const MeshInput& input, const GfMatrix4d& transform = GfMatrix4d(1.0))
{
    const auto mesh = std::make_shared<Mesh>();
    mesh->build(input);
    Placement placement;
    placement.instances = {transform};
    placement.styles = {{}};
    placement.instanceStyles = {0};
    placement.primId = id == kBall ? 1 : id == kGround ? 2 : 3;
    scene->setMesh(id, mesh, placement);
    scene->applyEdits();
}

GfMatrix4d movedBy(double x, double y = 0.0, double z = 0.0) { return GfMatrix4d().SetTranslate(GfVec3d(x, y, z)); }

// A square of `size` to each side, at a depth.
MeshInput board(float size, float z = 0.0f) { return quad({-size, -size, z}, {size, -size, z}, {size, size, z}, {-size, size, z}); }

PaintKey keyOf(Scene* scene, const Frame& frame)
{
    PaintKey key;
    check(scene->commit(frame, kGoOn) && findPaintKey(*scene, frame, kGoOn, &key), "a key is found");
    return key;
}

using Colors = std::function<GfVec3f(int x, int y, int object)>;

std::shared_ptr<const Painting> paint(const PaintKey& key, const Colors& colors)
{
    std::vector<float> color;
    for (int y = 0; y < key.height; ++y)
        for (int x = 0; x < key.width; ++x)
        {
            const int object = key.object[size_t(y) * size_t(key.width) + size_t(x)];
            const GfVec3f one = colors(x, y, object);
            color.insert(color.end(), {one[0], one[1], one[2], 1.0f});
        }
    return makePainting(key, std::move(color));
}

Image follow(Scene* scene, const Frame& frame, const Painting& painting)
{
    Image image;
    image.reset(frame.width, frame.height);
    check(scene->commit(frame, kGoOn) && layPainting(*scene, frame, painting, kGoOn, &image), "the painting is laid over a frame");
    return image;
}

GfVec3f at(const Image& image, int x, int y)
{
    const float* const color = &image.color[4 * (size_t(y) * size_t(image.width) + size_t(x))];
    return GfVec3f(color[0], color[1], color[2]);
}

// Colors that are different everywhere.
GfVec3f mottled(int x, int y, int)
{
    return GfVec3f(0.5f + 0.4f * std::sin(0.7f * float(x)), 0.5f + 0.4f * std::cos(0.9f * float(y)), float((x * 7 + y * 13) % 17) / 17.0f);
}

// Where something is in a picture: the middle of all that has nearly a color.
GfVec2d middleOf(const Image& image, const GfVec3f& color, size_t* count = nullptr)
{
    GfVec2d sum(0.0);
    size_t all = 0;
    for (int y = 0; y < image.height; ++y)
        for (int x = 0; x < image.width; ++x)
            if ((at(image, x, y) - color).GetLength() < 0.3f)
            {
                sum += GfVec2d(x + 0.5, y + 0.5);
                ++all;
            }
    if (count)
        *count = all;
    return all ? sum / double(all) : GfVec2d(-1.0);
}

void testSame()
{
    Scene scene;
    place(&scene, kGround, board(1.2f, -1.0f));
    place(&scene, kBall, board(0.5f));
    const Frame frame = frameFor(GfVec3d(0.5, 0.5, 1));
    const PaintKey key = keyOf(&scene, frame);
    check(key.objects.size() == 2, "two objects are seen");
    size_t behind = 0;
    for (const int object : key.object)
        behind += object < 0;
    check(behind > 100 && behind < key.size() * 3 / 4, "and something behind them: " + std::to_string(behind));
    const auto painting = paint(key, mottled);
    const Image image = follow(&scene, frame, *painting);
    size_t wrong = 0;
    for (int y = 0; y < kSide; ++y)
        for (int x = 0; x < kSide; ++x)
            wrong += at(image, x, y) != mottled(x, y, 0);
    check(wrong == 0, "the painted frame comes back as it was painted: " + std::to_string(wrong));
    const size_t middle = size_t(kSide / 2) * kSide + kSide / 2;
    check(image.primId[middle] == 1 && image.depth[middle] < 1.0f, "a pixel has the id and the depth of what it shows");
    // In a preview as well.
    Frame preview = frame;
    preview.settings.preview = true;
    check(follow(&scene, preview, *painting).color == image.color, "a preview does, too");
}

void testFile()
{
    Scene scene;
    place(&scene, kGround, board(1.2f, -1.0f));
    place(&scene, kBall, ball(16, 0.5), GfMatrix4d().SetRotate(GfRotation(GfVec3d(1, 2, 0), 40)));
    const PaintKey key = keyOf(&scene, frameFor(GfVec3d(0.5, 0.5, 1)));
    const std::string bytes = packPaintKey(key);
    PaintKey read;
    check(unpackPaintKey(bytes, &read), "a key is read");
    check(read.width == key.width && read.height == key.height && read.window == key.window && read.view == key.view &&
              read.projection == key.projection && read.light == key.light, "with the same camera and light");
    check(read.object == key.object && read.place == key.place && read.away == key.away, "and the same places");
    bool isAlike = read.objects.size() == key.objects.size();
    for (size_t i = 0; i < read.objects.size() && isAlike; ++i)
        isAlike = read.objects[i].path == key.objects[i].path && read.objects[i].instance == key.objects[i].instance &&
                  read.objects[i].scale == key.objects[i].scale;
    check(isAlike, "of the same objects");
    for (size_t i = 0; i < key.size() && isAlike; ++i)
        isAlike = (read.normal[i] - key.normal[i]).GetLength() < 0.02f && std::abs(read.lit[i] - key.lit[i]) < 0.003f;
    check(isAlike, "which face the same way in the same light, nearly");
    check(bytes.size() < key.size() * 12, "it is smaller than what is in it: " + std::to_string(bytes.size()));

    check(!unpackPaintKey("", &read) && !unpackPaintKey("a picture", &read), "what is no key is none");
    check(!unpackPaintKey(bytes.substr(0, bytes.size() / 2), &read), "nor is half of one");
    for (size_t i = 0; i < 40; ++i)
    {
        // Whatever comes out of it, nothing is read from outside.
        std::string damaged = bytes;
        damaged[(i * 7919 + 23) % damaged.size()] ^= char(0x55);
        PaintKey other;
        if (unpackPaintKey(damaged, &other))
            check(other.object.size() == other.size(), "a damaged one is whole or none");
    }

    PaintingCache cache;
    std::string problem;
    check(!cache.find("nothing.png", "nothing.key", &problem) && !problem.empty(), "files that are not there are a problem");
    std::string again;
    check(!cache.find("nothing.png", "nothing.key", &again) && again == problem, "each time");
}

// A cross on a board goes where the board goes.
void testFollows()
{
    const GfVec3f white(1.0f), red(0.8f, 0.05f, 0.05f), blue(0.05f, 0.05f, 0.8f);
    Scene scene;
    place(&scene, kGround, board(5.0f, -1.0f));
    place(&scene, kBall, board(0.5f));
    const Frame frame = frameFor();
    const PaintKey key = keyOf(&scene, frame);
    const int front = key.object[size_t(kSide / 2) * kSide + kSide / 2];
    const int mark = kSide / 2 + 10;
    const auto painting = paint(key, [&](int x, int y, int object) {
        return object == front ? (std::abs(x - mark) < 4 && std::abs(y - mark) < 4 ? white : red) : blue;
    });
    const Image before = follow(&scene, frame, *painting);
    const GfVec2d was = middleOf(before, white);
    place(&scene, kBall, board(0.5f), movedBy(-0.3));
    const Image after = follow(&scene, frame, *painting);
    size_t count = 0, reds = 0, redsBefore = 0;
    const GfVec2d is = middleOf(after, white, &count);
    middleOf(before, red, &redsBefore);
    middleOf(after, red, &reds);
    check(count > 25 && count < 80, "a mark that was painted is there once: " + std::to_string(count));
    check(is[0] < was[0] - 5 && std::abs(is[1] - was[1]) < 0.5, "and went along");
    check(std::abs(double(reds) - double(redsBefore)) < 0.05 * double(redsBefore), "with all that is around it: " + std::to_string(reds) +
                                                                                      " of " + std::to_string(redsBefore));
    size_t open = 0;
    for (int y = 0; y < kSide; ++y)
        for (int x = 0; x < kSide; ++x)
        {
            const GfVec3f color = at(after, x, y);
            open += (color - white).GetLength() > 0.35f && color[0] + color[2] < 0.75f;
        }
    check(open == 0, "what it hid is painted as well: " + std::to_string(open) + " are not");

    // A camera that moves, too: the mark is where that place is now.
    place(&scene, kBall, board(0.5f));
    Frame aside = frame;
    aside.view = GfMatrix4d().SetRotate(GfRotation(GfVec3d(0, 1, 0), 12)) * frame.view;
    const GfVec3d own(key.place[size_t(was[1]) * kSide + size_t(was[0])]);
    const GfVec3d clip = (aside.view * aside.projection).Transform(own);
    const GfVec2d wanted((0.5 * clip[0] + 0.5) * kSide, (0.5 * clip[1] + 0.5) * kSide), found = middleOf(follow(&scene, aside, *painting), white);
    check((found - wanted).GetLength() < 1.0, "the camera turns, and it stays on its place: " + std::to_string((found - wanted).GetLength()));
}

// With points at rest it follows a mesh that bends.
void testBends()
{
    const GfVec3f white(1.0f), red(0.8f, 0.05f, 0.05f);
    const auto strip = [](double bend) {
        constexpr int kParts = 20;
        MeshInput input;
        for (int i = 0; i <= kParts; ++i)
            for (const float y : {-0.3f, 0.3f})
            {
                const float x = 1.4f * (float(i) / kParts - 0.5f);
                input.points.push_back(GfVec3f(x, y + float(bend) * x * x, 0.0f));
                input.rest.push_back(GfVec3f(x, y, 0.0f));
            }
        for (int i = 0; i < kParts; ++i)
        {
            input.triangles.push_back({2 * i, 2 * i + 2, 2 * i + 3});
            input.triangles.push_back({2 * i, 2 * i + 3, 2 * i + 1});
            input.triangleFaces.push_back(i);
            input.triangleFaces.push_back(i);
        }
        return input;
    };
    Scene scene;
    place(&scene, kBall, strip(0.0));
    const Frame frame = frameFor();
    const PaintKey key = keyOf(&scene, frame);
    int x = 0;
    for (int i = 0; i < kSide; ++i)
        if (key.object[size_t(kSide / 2) * kSide + size_t(i)] >= 0)
            x = i;
    x -= 12;
    const auto painting = paint(key, [&](int px, int py, int) { return std::abs(px - x) < 4 && std::abs(py - kSide / 2) < 4 ? white : red; });
    const GfVec3f own = key.place[size_t(kSide / 2) * kSide + size_t(x)];
    place(&scene, kBall, strip(1.0));
    const Image image = follow(&scene, frame, *painting);
    const GfVec3d clip = (frame.view * frame.projection).Transform(GfVec3d(own[0], own[1] + own[0] * own[0], 0));
    const GfVec2d wanted((0.5 * clip[0] + 0.5) * kSide, (0.5 * clip[1] + 0.5) * kSide), found = middleOf(image, white);
    check(wanted[1] > kSide / 2 + 10, "the place goes up");
    check((found - wanted).GetLength() < 1.5, "and the mark with it: " + std::to_string((found - wanted).GetLength()));
}

// A shadow that goes away takes its paint along, and where it gets to there is paint from a shadow.
void testShadows()
{
    const GfVec3f bright(0.9f, 0.8f, 0.3f), dark(0.1f, 0.1f, 0.3f);
    Scene scene;
    place(&scene, kGround, board(5.0f, -0.6f));
    place(&scene, kBall, board(0.3f), movedBy(-0.35, 0.3));
    const Frame frame = frameFor(GfVec3d(0, 1, 1));
    const PaintKey key = keyOf(&scene, frame);
    int ground = -1;
    for (size_t i = 0; i < key.objects.size(); ++i)
        ground = key.objects[i].path == kGround.GetString() ? int(i) : ground;
    const auto painting = paint(key, [&](int x, int y, int object) {
        // As strokes do, the dark ones go a bit beyond the border of the shadow.
        bool isDark = false;
        for (int dy = -3; dy <= 3; ++dy)
            for (int dx = -3; dx <= 3; ++dx)
            {
                const int ox = std::clamp(x + dx, 0, kSide - 1), oy = std::clamp(y + dy, 0, kSide - 1);
                const size_t other = size_t(oy) * kSide + size_t(ox);
                isDark = isDark || (key.object[other] == ground && key.lit[other] < 0.1f);
            }
        return object != ground ? GfVec3f(0.9f, 0.1f, 0.9f) : isDark ? dark : bright;
    });
    place(&scene, kBall, board(0.3f), movedBy(0.45, 0.3));
    const PaintKey now = keyOf(&scene, frame);
    const Image image = follow(&scene, frame, *painting);
    size_t left = 0, missing = 0, shaded = 0, open = 0;
    for (int y = 0; y < kSide; ++y)
        for (int x = 0; x < kSide; ++x)
        {
            const size_t pixel = size_t(y) * kSide + size_t(x);
            if (now.object[pixel] < 0 || now.objects[size_t(now.object[pixel])].path != kGround.GetString())
                continue;
            // Not along the border of the shadow, whose pixels show some of both.
            bool isBorder = false;
            for (int i = 0; i < 25; ++i)
            {
                const int ox = std::clamp(x + i % 5 - 2, 0, kSide - 1), oy = std::clamp(y + i / 5 - 2, 0, kSide - 1);
                isBorder = isBorder || std::abs(now.lit[size_t(oy) * kSide + size_t(ox)] - now.lit[pixel]) > 0.1f;
            }
            if (isBorder)
                continue;
            const bool isDark = at(image, x, y)[0] < 0.5f;
            (now.lit[pixel] < 0.1f ? shaded : open) += 1;
            left += now.lit[pixel] >= 0.1f && isDark;
            missing += now.lit[pixel] < 0.1f && !isDark;
        }
    check(shaded > 300, "there is a shadow: " + std::to_string(shaded));
    check(missing < shaded / 20, "it is painted as one: " + std::to_string(missing) + " are not");
    check(left < 20, "and none is left where it was: " + std::to_string(left));
}

// What the painted frame does not show stays as it is drawn.
void testUnknown()
{
    const GfVec3f blue(0.05f, 0.05f, 0.8f);
    Scene scene;
    place(&scene, kGround, board(5.0f, -1.0f));
    const Frame frame = frameFor();
    const auto painting = paint(keyOf(&scene, frame), [&](int, int, int) { return blue; });
    place(&scene, kOther, board(0.4f));
    scene.commit(frame, kGoOn);
    Image image;
    image.reset(kSide, kSide);
    for (size_t i = 0; i < image.color.size(); i += 4)
        image.color[i] = image.color[i + 3] = 1.0f;
    check(layPainting(scene, frame, *painting, kGoOn, &image), "the painting is laid over it");
    check(at(image, kSide / 2, kSide / 2) == GfVec3f(1, 0, 0), "something new is as it was drawn");
    check((at(image, 5, 5) - blue).GetLength() < 1e-5f, "and the rest is painted");
    check(!layPainting(scene, frame, *painting, [] { return true; }, &image), "it can be stopped");
}

}  // namespace

int main(int argc, char** argv)
{
    const std::map<std::string, void (*)()> tests = {{"same", testSame},       {"file", testFile},       {"follows", testFollows},
                                                     {"bends", testBends},     {"shadows", testShadows}, {"unknown", testUnknown}};
    const auto test = tests.find(argc > 1 ? argv[1] : "");
    if (test == tests.end())
    {
        std::fprintf(stderr, "usage: paint_over_test <case>\n");
        return 2;
    }
    test->second();
    return failures > 0;
}
