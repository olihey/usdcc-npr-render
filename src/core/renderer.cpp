#include "core/renderer.h"

#include "core/hairFlow.h"
#include "core/hand.h"
#include "core/lens.h"
#include "core/motionLines.h"
#include "core/overlap.h"
#include "core/rasterizer.h"
#include "core/round.h"
#include "core/stroke.h"
#include "core/styleFrame.h"
#include "core/surfaceMarks.h"
#include "core/svg.h"
#include "core/visibility.h"

#include <pxr/base/gf/vec4d.h>
#include <pxr/base/work/loops.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <vector>

using namespace pxr;

namespace usdcc_npr {

namespace {

StyleTable makeStyles(const Scene& scene, const StyleSettings& settings, const Frame& frame)
{
    return StyleTable(settings, [&scene](const pxr::SdfPath& id) { return scene.findStyle(id); }, frame.fullHeight);
}

// The strokes of a picture, not yet in dashes. `bases` gets the first style of each of the scene's instances.
bool findStrokes(Scene& scene, const Frame& frame, const std::function<bool()>& cancelled, StyleTable* table,
                 Strokes* strokes, RenderStats* stats, std::vector<int>* bases)
{
    if (!scene.commit(frame, cancelled))
        return false;

    StyleTable& styles = *table;
    std::vector<int>& styleBases = *bases;
    std::vector<int> ofMesh;
    const Mesh* mesh = nullptr;
    for (const Instance& instance : scene.instances())
    {
        // The instances of a mesh follow each other.
        if (instance.mesh != mesh)
        {
            mesh = instance.mesh;
            ofMesh.clear();
            for (const StyleBinding& binding : mesh->placement.styles)
                ofMesh.push_back(binding.fur.hidesLines() ? styles.addNone() : styles.add(binding));
        }
        styleBases.push_back(ofMesh[size_t(instance.styles)]);
    }

    // Where surfaces meet, for the instances that show it.
    std::vector<char> wanted;
    for (const int base : styleBases)
    {
        const int visible = base + StyleTable::index(kLineIntersection, false);
        wanted.push_back(styles.draws(visible) || styles.draws(base + StyleTable::index(kLineIntersection, true)) ||
                         (!scene.mirrors().empty() && styles.draws(StyleTable::reflectionOf(visible))) ||
                         (scene.hasClear() && styles.drawsThrough(visible)));
    }
    if (!scene.intersect(wanted, cancelled))
        return false;

    std::vector<Segment> segments;
    if (!findSegments(scene, frame, styles, styleBases, cancelled, &segments))
        return false;
    joinSegments(segments, styles, strokes, frame.settings.creaseAngle);
    stats->instances = scene.instances().size();
    stats->built = scene.builtCount();
    stats->mirrors = styles.drawsReflections() ? scene.mirrors().size() : 0;
    stats->leftOutMirrors = styles.drawsReflections() ? scene.leftOutMirrors() : std::string();
    stats->segments = segments.size();
    stats->strokes = strokes->strokes.size();
    return !cancelled();
}

// What moves, once the lines of the frame are as they stay.
bool addMotion(Scene& scene, const Frame& frame, const std::vector<int>& styleBases,
               const std::function<bool()>& cancelled, StyleTable* styles, Strokes* strokes, RenderStats* stats)
{
    MotionStats motion;
    if (!drawMotion(scene, frame, styleBases, cancelled, styles, strokes, &motion))
        return false;
    stats->motionLines = motion.lines;
    stats->multiples = motion.multiples;
    return true;
}

// See weighLine().
double middleDistance(const Scene& scene, const Frame& frame)
{
    const GfRange3d box = scene.bounds();
    if (frame.projection[3][3] != 0.0 || box.IsEmpty())
        return 0.0;
    const GfVec3d eye = frame.view.GetInverse().ExtractTranslation();
    // From within the scene its middle may be anywhere, even at the camera: a quarter of the size is the least.
    // Turning the camera changes nothing.
    const double least = 0.25 * box.GetSize().GetLength();
    return std::sqrt((box.GetMidpoint() - eye).GetLengthSq() + least * least);
}

// How many pixels a line lies before its place. It is as wide as its pixels are, but has the depth of
// its middle: half of it would be behind a surface that rises towards the camera, such as a host's
// grid or another renderer's picture, and come out dotted.
constexpr double kLift = 4.0;

void liftLines(const Frame& frame, Image* image)
{
    const GfMatrix4d& p = frame.projection;
    const double pixel = pixelSize(frame);
    WorkParallelForN(image->depth.size(), [&](size_t begin, size_t end) {
        for (size_t i = begin; i < end; ++i)
        {
            if (image->primId[i] < 0)
                continue;
            const double depth = 2.0 * double(image->depth[i]) - 1.0;
            double z = (p[3][2] - depth * p[3][3]) / (depth * p[2][3] - p[2][2]);
            // The clip space's w is the distance, or 1 without a perspective.
            z += kLift * pixel * std::abs(z * p[2][3] + p[3][3]);
            const double w = z * p[2][3] + p[3][3];
            const double lifted = w > 0.0 ? 0.5 * (z * p[2][2] + p[3][2]) / w + 0.5 : 0.0;
            image->depth[i] = std::clamp(float(lifted), 0.0f, image->depth[i]);
        }
    });
}

// The ids and the depth of the long hair that is seen at pixels without a line. It goes before surfaces.
void fillHair(const HairPixels& hair, Image* image)
{
    for (size_t i = 0; i < hair.all.size(); ++i)
    {
        const HairPixels::Pixel& from = hair.all[i];
        const int x = hair.window.GetMinX() + int(i % size_t(hair.window.GetWidth()));
        const int y = hair.window.GetMinY() + int(i / size_t(hair.window.GetWidth()));
        if (from.primId < 0 || x < 0 || y < 0 || x >= image->width || y >= image->height)
            continue;
        const size_t pixel = size_t(y) * size_t(image->width) + size_t(x);
        if (image->primId[pixel] >= 0)
            continue;
        image->depth[pixel] = from.depth;
        image->primId[pixel] = from.primId;
        image->instanceId[pixel] = from.instanceId;
        image->elementId[pixel] = from.elementId;
    }
}

// The surfaces are looked at in squares of this many pixels, and closer only where a square has a line or its corners
// see different things.
constexpr int kSurfaceTile = 4;

// The ids and the depth of the surface that is seen at every pixel without a line, through its middle. A line keeps
// its pixels: it is what is drawn there, and it is nearer than what it lies on.
//
// Depth changes evenly over a flat face in the picture, so the corners of a square say all about it where they see
// the same face and no line runs through it. What has no lines of its own and is smaller than a square can be missed.
//
// With `isCoarse` no square is looked at closer. Where its corners see different things, a pixel has what the corner
// nearest to it sees.
bool fillSurfaces(const Scene& scene, const Frame& frame, bool isCoarse, const std::function<bool()>& cancelled,
                  Image* image)
{
    const GfRect2i all = frame.window.GetIntersection(GfRect2i(GfVec2i(0), image->width, image->height));
    if (all.IsEmpty() || scene.instances().empty())
        return true;
    const GfMatrix4d worldToClip = frame.view * frame.projection, clipToWorld = worldToClip.GetInverse();
    struct Sample
    {
        int instance = -1, face = -1;
        float depth = 1.0f;
    };
    // Through the middle of a pixel, which may be outside of the picture.
    const auto look = [&](int x, int y) {
        const double u = 2.0 * (x + 0.5 - frame.window.GetMinX()) / frame.window.GetWidth() - 1.0;
        const double v = 2.0 * (y + 0.5 - frame.window.GetMinY()) / frame.window.GetHeight() - 1.0;
        const Seen seen =
            scene.firstSeen(clipToWorld.Transform(GfVec3d(u, v, -1.0)), clipToWorld.Transform(GfVec3d(u, v, 1.0)));
        Sample sample;
        if (seen.instance < 0)
            return sample;
        const GfVec4d clip = GfVec4d(seen.place[0], seen.place[1], seen.place[2], 1.0) * worldToClip;
        sample.instance = seen.instance;
        sample.face = scene.instances()[size_t(seen.instance)].mesh->triangleFaces()[size_t(seen.triangle)];
        sample.depth = clip[3] > 0.0 ? std::clamp(float(0.5 * clip[2] / clip[3] + 0.5), 0.0f, 1.0f) : 0.0f;
        return sample;
    };
    const auto write = [&](size_t pixel, const Sample& sample, float depth) {
        const Instance& instance = scene.instances()[size_t(sample.instance)];
        image->depth[pixel] = depth;
        image->primId[pixel] = instance.mesh->placement.primId;
        image->instanceId[pixel] = instance.index;
        image->elementId[pixel] = sample.face;
    };

    std::atomic<bool> isStopped{false};
    const auto stops = [&] {
        if (isStopped || (cancelled && cancelled()))
            isStopped = true;
        return isStopped.load();
    };
    // The corners of the squares, row by row.
    const int columns = (all.GetWidth() + kSurfaceTile - 1) / kSurfaceTile,
              rows = (all.GetHeight() + kSurfaceTile - 1) / kSurfaceTile;
    std::vector<Sample> corners(size_t(columns + 1) * size_t(rows + 1));
    WorkParallelForN(size_t(rows + 1), [&](size_t begin, size_t end) {
        for (size_t row = begin; row < end && !stops(); ++row)
            for (int column = 0; column <= columns; ++column)
                corners[row * size_t(columns + 1) + size_t(column)] =
                    look(all.GetMinX() + column * kSurfaceTile, all.GetMinY() + int(row) * kSurfaceTile);
    });
    WorkParallelForN(size_t(rows), [&](size_t begin, size_t end) {
        for (size_t row = begin; row < end && !stops(); ++row)
            for (int column = 0; column < columns; ++column)
            {
                const int left = all.GetMinX() + column * kSurfaceTile, bottom = all.GetMinY() + int(row) * kSurfaceTile;
                const int right = std::min(left + kSurfaceTile, all.GetMaxX() + 1),
                          top = std::min(bottom + kSurfaceTile, all.GetMaxY() + 1);
                const Sample* const below = &corners[row * size_t(columns + 1) + size_t(column)];
                const Sample* const above = below + columns + 1;
                const auto isSame = [&](const Sample& other) {
                    return other.instance == below->instance && other.face == below->face;
                };
                bool isEven = isSame(below[1]) && isSame(above[0]) && isSame(above[1]);
                for (int y = bottom; y < top && isEven && !isCoarse; ++y)
                    for (int x = left; x < right && isEven; ++x)
                        isEven = image->primId[size_t(y) * size_t(image->width) + size_t(x)] < 0;
                if (isEven && below->instance < 0)
                    continue;
                for (int y = bottom; y < top; ++y)
                    for (int x = left; x < right; ++x)
                    {
                        const size_t pixel = size_t(y) * size_t(image->width) + size_t(x);
                        if (image->primId[pixel] >= 0)
                            continue;
                        if (isEven)
                        {
                            const float u = float(x - left) / kSurfaceTile, v = float(y - bottom) / kSurfaceTile;
                            write(pixel, *below,
                                  (1.0f - v) * ((1.0f - u) * below[0].depth + u * below[1].depth) +
                                      v * ((1.0f - u) * above[0].depth + u * above[1].depth));
                            continue;
                        }
                        if (isCoarse)
                        {
                            const Sample* const side = 2 * (y - bottom) < kSurfaceTile ? below : above;
                            const Sample& nearest = side[2 * (x - left) < kSurfaceTile ? 0 : 1];
                            if (nearest.instance >= 0)
                                write(pixel, nearest, nearest.depth);
                            continue;
                        }
                        const Sample sample = x == left && y == bottom ? *below : look(x, y);
                        if (sample.instance >= 0)
                            write(pixel, sample, sample.depth);
                    }
            }
    });
    return !isStopped;
}

// The strokes as they are, on nothing but the sheet if it shows.
bool drawLines(const Scene& scene, const Frame& frame, const Strokes& strokes, const StyleTable& styles,
               const std::function<bool()>& cancelled, Image* image)
{
    if (!rasterize(strokes, styles, frame.window, image, cancelled))
        return false;
    // Where hidden lines are drawn, surfaces hide nothing.
    const bool hides = frame.settings.hideOccluded && !styles.drawsHidden();
    return !hasBlur(frame) || blurLines(frame, hides ? &scene : nullptr, cancelled, image);
}

// Image::reflected and Image::direct. `isWhole`: whether the color of the image has no sheet in it.
bool drawParts(const Scene& scene, const Frame& frame, StyleTable& styles, bool isWhole,
               const std::function<bool()>& cancelled, Strokes* strokes, Image* image)
{
    const std::vector<Stroke> all = std::move(strokes->strokes);
    std::vector<Stroke> parts[2];
    for (const Stroke& stroke : all)
        parts[StyleTable::isReflection(stroke.style) ? 0 : 1].push_back(stroke);
    std::vector<float>* const colors[2] = {&image->reflected, &image->direct};
    const bool isPaler = styles.showReflectionsWhole();
    for (int i = 0; i < 2; ++i)
    {
        if (isWhole && parts[i].size() == all.size() && !(i == 0 && isPaler))
        {
            *colors[i] = image->color;
            continue;
        }
        Image part;
        part.reset(image->width, image->height);
        strokes->strokes = std::move(parts[i]);
        if (!strokes->strokes.empty() && !drawLines(scene, frame, *strokes, styles, cancelled, &part))
            return false;
        *colors[i] = std::move(part.color);
    }
    return true;
}

// Marks in an SVG file are found on so many pixels for each one of the settings.
constexpr double kSvgMarkPixels = 2.0;

Settings previewOf(Settings settings)
{
    settings.curveTolerance = std::max(settings.curveTolerance, settings.previewTolerance);
    settings.depthOfField = false;
    return settings;
}

}  // namespace

void layPaper(const Scene& scene, const Frame& frame, Image* image)
{
    laySheet(makeStyles(scene, frame.settings.styles, frame).paper(), frame.window, image);
}

bool render(Scene& scene, const Frame& wanted, const std::function<bool()>& cancelled, Image* image,
            RenderStats* stats, const std::function<bool()>& isOutdated)
{
    const auto start = std::chrono::steady_clock::now();
    Frame frame = wanted;
    if (frame.settings.preview)
        frame.settings = previewOf(frame.settings);
    image->reset(frame.width, frame.height);
    // No lens blurs the sheet: the drawing is blurred, and then lies on it.
    const bool isBlurred = hasBlur(frame);
    StyleSettings look = frame.settings.styles;
    if (isBlurred)
        look.paper.show = false;
    StyleTable styles = makeStyles(scene, look, frame);
    Strokes strokes;
    std::vector<int> styleBases;
    if (!findStrokes(scene, frame, cancelled, &styles, &strokes, stats, &styleBases))
        return false;
    const bool hasHand = styles.hasHand();
    if (hasHand)
    {
        // Two plain lines at one place look like one. By hand they would be two that wobble apart.
        removeCovered(styles, frame.settings.curveTolerance, &strokes);
        joinEnds(styles, frame.settings.curveTolerance, &strokes);
    }
    if (frame.settings.roundMeshes == RoundMeshes::kAlways)
        roundLines(frame.settings.curveTolerance, &strokes);
    if (!addMotion(scene, frame, styleBases, cancelled, &styles, &strokes, stats))
        return false;
    // Before the smoke, which hides them as it hides lines.
    std::vector<SeenSurface> painted;
    CutPaper paper;
    if (!addSurfaceMarks(scene, frame, 1.0, styleBases, cancelled, &styles, &strokes, &stats->surfaceMarks, &painted, &paper))
        return false;
    // Cut paper lies between the lines and the sheet of the picture.
    const bool laysSheet = frame.settings.styles.paper.show && (isBlurred || !paper.isEmpty());
    if (laysSheet)
        styles.hideSheet();
    stats->isPainted = !painted.empty();
    // So are curves.
    if (!addStrands(scene, frame, cancelled, &styles, &strokes, &stats->strands))
        return false;
    if (!addTufts(scene, frame, cancelled, &styles, &strokes, &stats->tufts))
        return false;
    // Long hair hides all of these.
    HairPixels hair;
    if (!addHairFlow(scene, frame, cancelled, &styles, &strokes, &stats->strands,
                     frame.settings.pickSurfaces ? &hair : nullptr))
        return false;
    stats->volumes = {};
    if (!addVolumes(scene, frame, cancelled, &styles, &strokes, &stats->volumes))
        return false;
    addUnderlines(styles, &strokes);
    if (styles.hasHand())
        drawByHand(styles, pixelSize(frame), middleDistance(scene, frame), &strokes);
    cutDashes(styles, &strokes);
    if (!drawLines(scene, frame, strokes, styles, cancelled, image))
        return false;
    layUnder(paper, &image->color);
    // Before the sheet of such a picture, which is everywhere.
    for (size_t pixel = 0; pixel < painted.size(); ++pixel)
        if (const SeenSurface& seen = painted[pixel];
            seen.primId >= 0 && image->primId[pixel] < 0 && image->color[4 * pixel + 3] > 0.0f)
        {
            image->depth[pixel] = seen.depth;
            image->primId[pixel] = seen.primId;
            image->instanceId[pixel] = seen.instanceId;
            image->elementId[pixel] = seen.elementId;
        }
    if (frame.inParts)
    {
        const bool isWhole = !styles.paper().show && paper.isEmpty();
        styles.hideSheet();
        if (!drawParts(scene, frame, styles, isWhole, cancelled, &strokes, image))
            return false;
        layUnder(paper, &image->direct);
    }
    if (laysSheet)
    {
        Paper sheet = styles.paper();
        sheet.show = true;
        laySheet(sheet, frame.window, image);
    }
    if (frame.settings.isPaintedOver())
    {
        // It has all the lines that it needs.
        const std::shared_ptr<const Painting> painting =
            scene.paintings().find(frame.settings.paintedImage, frame.settings.paintedKey, &stats->paintProblem);
        if (painting && !layPainting(scene, frame, *painting, cancelled, image))
            return false;
        stats->isPainted = stats->isPainted || painting;
    }
    if (frame.writesPlaces && !frame.settings.writePaintKey.empty())
    {
        PaintKey key;
        if (!findPaintKey(scene, frame, cancelled, &key))
            return false;
        writePaintKey(frame.settings.writePaintKey, key, &stats->paintProblem);
    }
    liftLines(frame, image);
    if (frame.settings.pickSurfaces)
    {
        fillHair(hair, image);
        const bool isCoarse = frame.settings.preview && isOutdated && isOutdated();
        if (!fillSurfaces(scene, frame, isCoarse, cancelled, image))
            return false;
    }
    stats->seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    return true;
}

bool renderRough(Scene& scene, const Frame& frame, const std::function<bool()>& cancelled, Image* image, RenderStats* stats)
{
    constexpr int kSmaller = 2;
    const auto smaller = [](int pixels) { return (pixels + kSmaller - 1) / kSmaller; };
    Frame rough = frame;
    rough.isRough = true;
    rough.width = smaller(frame.width);
    rough.height = smaller(frame.height);
    const double wide = double(rough.width) / std::max(frame.width, 1), high = double(rough.height) / std::max(frame.height, 1);
    const int left = int(std::lround(frame.window.GetMinX() * wide)), low = int(std::lround(frame.window.GetMinY() * high));
    rough.window = GfRect2i(GfVec2i(left, low), std::max(int(std::lround(frame.window.GetWidth() * wide)), 1),
                            std::max(int(std::lround(frame.window.GetHeight() * high)), 1));
    // All that is so many pixels long is half as long, also if nothing says how high the whole picture is.
    rough.settings.styles.referenceHeight = 1000.0f;
    rough.fullHeight = 1000.0 * lengthScale(frame) * high;
    // Curves have the pieces that they have in the whole picture, so that no surface is made anew for this one.
    rough.settings.curveTolerance *= float(high);
    rough.settings.previewTolerance *= float(high);
    rough.settings.depthOfField = false;
    rough.settings.visibility = Visibility::kRounding;
    rough.inParts = false;
    Image small;
    if (!render(scene, rough, cancelled, &small, stats))
        return false;
    image->reset(frame.width, frame.height);
    upsampleRgbaBilinear(small.color, small.width, small.height, frame.width, frame.height, &image->color);
    WorkParallelForN(size_t(frame.height), [&](size_t begin, size_t end) {
        for (size_t y = begin; y < end; ++y)
            for (size_t x = 0; x < size_t(frame.width); ++x)
            {
                const size_t to = y * size_t(frame.width) + x;
                const size_t from = std::min(size_t(double(y) * high), size_t(small.height - 1)) * size_t(small.width) +
                                    std::min(size_t(double(x) * wide), size_t(small.width - 1));
                image->depth[to] = small.depth[from];
                image->primId[to] = small.primId[from];
                image->instanceId[to] = small.instanceId[from];
                image->elementId[to] = small.elementId[from];
            }
    });
    return true;
}

bool renderSvg(Scene& scene, const Frame& frame, const std::function<bool()>& cancelled, std::string* svg)
{
    Frame clipped = frame;
    clipped.settings.visibility = Visibility::kClip;
    clipped.settings.preview = false;
    StyleTable styles = makeStyles(scene, clipped.settings.styles, clipped);
    Strokes strokes;
    RenderStats stats;
    std::vector<int> styleBases;
    if (!findStrokes(scene, clipped, cancelled, &styles, &strokes, &stats, &styleBases))
        return false;
    // Curves that are the same can be this far from each other, as they are made of different pieces.
    removeCovered(styles, clipped.settings.curveTolerance, &strokes);
    joinEnds(styles, clipped.settings.curveTolerance, &strokes);
    if (clipped.settings.roundMeshes != RoundMeshes::kNever)
        roundLines(clipped.settings.curveTolerance, &strokes);
    if (!addMotion(scene, clipped, styleBases, cancelled, &styles, &strokes, &stats))
        return false;
    CutPaper paper;
    // Always on as many pixels, so that a larger picture has the same file, larger.
    if (!addSurfaceMarks(scene, clipped, kSvgMarkPixels / styles.scale(), styleBases, cancelled, &styles, &strokes,
                         &stats.surfaceMarks, nullptr, &paper, true))
        return false;
    if (clipped.settings.svgCuts)
    {
        *svg = toCuts(paper, clipped.window, clipped.settings.curveTolerance);
        return true;
    }
    // The coat of strands is as fine as the picture that is asked for.
    if (!addStrands(scene, clipped, cancelled, &styles, &strokes, &stats.strands))
        return false;
    if (!addTufts(scene, clipped, cancelled, &styles, &strokes, &stats.tufts) ||
        !addHairFlow(scene, clipped, cancelled, &styles, &strokes, &stats.strands, nullptr))
        return false;
    addUnderlines(styles, &strokes);
    drawByHand(styles, pixelSize(frame), middleDistance(scene, frame), &strokes);
    *svg = toSvg(strokes, styles, clipped.window, clipped.settings.curveTolerance, &paper);
    return true;
}

}  // namespace usdcc_npr
