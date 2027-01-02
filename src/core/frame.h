// What to render, and what comes out of it.
#pragma once

#include "core/motion.h"
#include "core/style.h"

#include <pxr/pxr.h>
#include <pxr/base/gf/matrix4d.h>
#include <pxr/base/gf/rect2i.h>
#include <pxr/base/gf/vec2f.h>
#include <pxr/base/gf/vec3d.h>
#include <pxr/base/tf/token.h>
#include <pxr/usd/sdf/path.h>

#include <algorithm>
#include <cmath>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace usdcc_npr {

// Full-frame stylization mode (opt-in; off keeps hdUsdccNpr lines-only).
enum class FrameStyleMode
{
    kOff,
    kWatercolor,
    kPainterly,
    kComic,
    kCel,
    kLigneClaire,
    kGouache,
    kOil,
    kSumie,
    kHatching,
    kWoodblock,
    kPastel,
    kPixel,
    kStylit,
};

inline bool frameStyleNeedsLpes(FrameStyleMode mode)
{
    switch (mode)
    {
    case FrameStyleMode::kPainterly:
    case FrameStyleMode::kComic:
    case FrameStyleMode::kCel:
    case FrameStyleMode::kLigneClaire:
    case FrameStyleMode::kGouache:
    case FrameStyleMode::kOil:
    case FrameStyleMode::kHatching:
    case FrameStyleMode::kStylit:
        return true;
    default:
        return false;
    }
}

// Where the colors of the style `pixel` come from.
enum class PixelPalette
{
    kEven,         // as many shades of red as of green and of blue
    kPicture,      // those that stand for the picture best
    kGrays,        // from black to white
    kGameBoy,
    kPico8,
    kCommodore64,
    kCustom,
};

// The look of FrameStyleMode::kPixel.
struct PixelStyle
{
    int size = 5;  // pixels of the picture
    PixelPalette palette = PixelPalette::kEven;
    int colors = 343;  // at most; for kEven, kPicture and kGrays
    std::vector<pxr::GfVec3f> customColors;  // for kCustom, as a screen shows them
    float dither = 0.5f;
    float outline = 0.5f;
};

// The look of FrameStyleMode::kHatching. Lengths are pixels of the picture.
struct HatchingStyle
{
    float angle = 45.0f;  // degrees, from the right and up
    float flow = 1.0f;  // how much lines follow a surface instead
    float spacing = 5.8f;
    float width = 2.2f;
    int layers = 4;  // directions, 1 to 4
    float tint = 0.12f;
    float outline = 0.5f;
    pxr::GfVec3f inkColor{0.009f, 0.006f, 0.009f};  // linear
    pxr::GfVec3f paperColor{0.89f, 0.83f, 0.7f};  // linear
};

struct FrameStyleSettings
{
    FrameStyleMode mode = FrameStyleMode::kOff;
    int baseSamples = 32;
    bool baseDenoise = true;
    // Whether the base render shows the map of a dome light behind the scene. It lights the scene either way.
    bool baseShowsDome = true;
    float lineMix = 0.7f;
    int seed = 0;

    float brushSize = 5.0f;
    float granulation = 0.45f;
    float edgeDarkening = 0.55f;
    float wetness = 0.35f;
    float paperScale = 4.0f;
    int lightSteps = 4;
    float shadowCoolness = 0.35f;
    // How far, in pixels, the style of an object goes on beyond it: about that, and as styleEdge() says.
    float overhang = 6.0f;

    PixelStyle pixel;
    HatchingStyle hatching;

    // StyLit (example-based illumination-guided stylization).
    std::string stylitPreset = "oil_impasto";
    std::string stylitExemplar;
    std::string stylitGuide;
    float stylitUniformity = 0.5f;
    float stylitStyleWeight = 0.45f;
    float stylitColorPreserve = 0.75f;
    float stylitPatchScale = 1.0f;
    bool stylitPreview = false;
};

// How to tell which parts of a line are hidden. Neither lets a face hide a line that lies on it, as
// far as rounding can tell.
enum class Visibility
{
    // Rays to the camera from points along a line.
    kRounding,
    // Every triangle's shadow is cut out of the line: no rays, no samples. Slower, and the same at any
    // resolution.
    kClip,
};

// Where lines are curves that a coarse mesh stands for. They leave its faces there, which shows in a picture if
// something else draws those.
enum class RoundMeshes
{
    kNever,
    kSvg,  // only in SVG files
    kAlways,
};

struct Settings
{
    StyleSettings styles;
    FrameStyleSettings frameStyle;
    // The styles that objects have in place of that one, by the path of the prim that says them. What a style says of
    // the base render and of the lines counts in `frameStyle` only.
    std::vector<std::pair<pxr::SdfPath, FrameStyleSettings>> objectStyles;
    float creaseAngle = 30.0f;  // degrees between two faces' normals
    // An outline that stands alone and is shorter than this is no line, in pixels as the widths of styles are. 0 draws
    // all of them.
    float outlineMinLength = 0.0f;
    // Pixels that a curve may be off, where it is drawn by straight pieces: those of the image, whatever its size.
    float curveTolerance = 0.1f;
    RoundMeshes roundMeshes = RoundMeshes::kSvg;
    // Hidden line removal. Without it every line counts as visible.
    bool hideOccluded = true;
    Visibility visibility = Visibility::kRounding;
    // Whether lines are as blurred as the frame's lens makes what they are on.
    bool depthOfField = false;
    // Draws pictures faster, for a viewport: with coarser curves, and all lines sharp. SVG files stay as they are.
    bool preview = false;
    // Pixels that a curve may be off in a preview, if `curveTolerance` does not allow more. The time goes into finding
    // lines and not into drawing them, and coarser surfaces have far fewer edges and faces to look at.
    float previewTolerance = 3.0f;
    MotionSettings motion;
    // Towards the light that the marks on surfaces go by, in the world. Without it that is the light of paint.
    std::optional<pxr::GfVec3d> markLight;
    // How much of the picture is left without paint, from 0 for none to 1 for nearly all. It is finished around a place, which
    // is a part of its width and of its height, from the lower left: further out there are only the widest strokes, and then none.
    float unfinished = 0.0f;
    pxr::GfVec2f paintFocus{0.5f, 0.5f};
    // The files of a painted frame, and of its key: see paintOver.h. Without both of them nothing is painted over.
    std::string paintedImage, paintedKey;
    // The file that the key of the frame goes to, if it is a picture that is rendered for good.
    std::string writePaintKey;
    bool isPaintedOver() const { return !paintedImage.empty() && !paintedKey.empty(); }
    // The most mirrors that show lines: the largest ones.
    int mirrors = 8;
    // Whether SVG files have nothing but the lines along which cut paper is cut.
    bool svgCuts = false;
    // Whether the ids and the depth are those of the surfaces where there is no line. Then a click between the lines
    // of something finds it, and what a host draws behind it is hidden.
    bool pickSurfaces = false;
    // A viewport shows a rough picture first if the last whole one with paint took more milliseconds than this. Never if it
    // is below 0.
    float roughAfter = 80.0f;

    // Whether anything in the picture has a full-frame style.
    bool isStylized() const { return frameStyle.mode != FrameStyleMode::kOff || !objectStyles.empty(); }
    bool needsLpes() const
    {
        return frameStyleNeedsLpes(frameStyle.mode) ||
               std::any_of(objectStyles.begin(), objectStyles.end(),
                           [](auto const& style) { return frameStyleNeedsLpes(style.second.mode); });
    }
};

// Of the camera, in the scene's unit.
struct Lens
{
    double radius = 0.0;  // of its opening. 0 is a pinhole: all is sharp
    double focus = 0.0;   // how far away things are sharp

    bool operator==(const Lens& other) const { return radius == other.radius && focus == other.focus; }
    bool operator!=(const Lens& other) const { return !(*this == other); }
};

struct Frame
{
    pxr::GfMatrix4d view = pxr::GfMatrix4d(1.0);
    pxr::GfMatrix4d projection = pxr::GfMatrix4d(1.0);
    int width = 0, height = 0;  // of the image
    // The pixels the projection covers. Rows count from the bottom.
    pxr::GfRect2i window;
    // The height of the whole picture in pixels, of which the image may be a part, as a tile is, or which is a part
    // of the image, as in a viewport that shows more than the camera sees. Lengths in pixels are larger or smaller
    // by it: see StyleSettings::referenceHeight. 0 if nothing says it: they are pixels of this image then.
    double fullHeight = 0.0;
    pxr::TfTokenVector renderTags;
    Lens lens;
    // Whether the image is wanted in two parts as well, for a host that lays them over a picture in its own way.
    bool inParts = false;
    // Which frame of the scene this is, if someone knows, and how many of them there are in a second. Only strokes that
    // smoke carries along need to know.
    std::optional<double> time;
    double framesPerSecond = 24.0;
    // Whether the places of those go to a file. Someone who only looks around must not write files.
    bool writesPlaces = false;
    // Whether it is drawn in a hurry: paint has its wide brushes alone. See renderRough().
    bool isRough = false;
    Settings settings;
};

// The size of a pixel at a distance of 1 from the camera, or at any distance without a perspective.
inline double pixelSize(const Frame& frame)
{
    return 2.0 / std::max(std::abs(frame.projection[1][1]) * frame.window.GetHeight(), 1e-30);
}

// How many pixels of the image a length of 1 pixel in the settings is.
inline double lengthScale(const Frame& frame)
{
    return lengthScale(frame.settings.styles.referenceHeight, frame.fullHeight);
}

// Rows from the bottom, as Hydra's buffers have them.
struct Image
{
    int width = 0, height = 0;
    std::vector<float> color;  // four floats a pixel, premultiplied, linear
    // Of the nearest line at a pixel; ids are -1 and the depth is 1 where there is none. A line is a
    // little nearer than what it lies on. With Settings::pickSurfaces, of the surface that is seen where no line is.
    std::vector<float> depth;
    std::vector<int> primId, instanceId, elementId;
    // Only if the frame asks for them, and as `color` is, but always without the sheet of paper: the lines in
    // mirrors, whole where others lie over them, and all the others. Those in mirrors are as strong as others unless
    // something gives them an opacity.
    std::vector<float> reflected, direct;

    void reset(int newWidth, int newHeight)
    {
        width = newWidth;
        height = newHeight;
        const size_t pixels = size_t(width) * size_t(height);
        color.assign(pixels * 4, 0.0f);
        depth.assign(pixels, 1.0f);
        primId.assign(pixels, -1);
        instanceId.assign(pixels, -1);
        elementId.assign(pixels, -1);
        reflected.clear();
        direct.clear();
    }
};

}  // namespace usdcc_npr
