// How lines look: by the reason they are drawn, by whether something hides them, and by what a prim
// asks for.
#pragma once

#include <pxr/pxr.h>
#include <pxr/base/gf/vec3f.h>
#include <pxr/usd/sdf/path.h>

#include <algorithm>
#include <array>
#include <functional>
#include <map>
#include <optional>
#include <utility>
#include <vector>

namespace usdcc_npr {

// Why a line is drawn. A line has one type; of several that apply, the last one here. That is also
// the order lines are drawn in, so an outline lies over a crease.
enum LineType : int
{
    kLineMotion,        // behind what moves: a line along its way, or its outline where it was
    kLineIntersection,  // where two surfaces run through each other
    kLineCrease,        // a sharp edge, or one between two parts of a mesh
    kLineBorder,        // the open edge of a surface
    kLineAuthored,      // a forced edge
    kLineOutline,       // where a surface turns away from the camera
    kLineTypeCount,
};

// A line that is seen through something clear is paler, the less of it comes through. Its opacity goes down in this
// many steps: lines of one opacity are drawn as one, and a step keeps them together.
constexpr int kThroughLevels = 8;

// "outline", say: what settings, stages and files call it.
const char* lineTypeName(LineType type);

// What a line is drawn with.
enum class Medium
{
    kInk,     // an even tone with a sharp border
    kPencil,  // a lead that touches only a part of the paper
    kOil,     // paint with a body, from a brush with hairs
    kWatercolor,  // pigment in water, which flows and dries on the paper
    kPastel,  // a soft stick of pigment, which hides what it covers
    kCrayon,  // a stick of wax, which has a body and lets some of what is under it through
    kAirbrush,  // paint in the air, which leaves soft borders and drops
};

struct Pencil
{
    float touch = 0.6f;      // the part of the paper that the lead touches in the middle of a line
    float darkness = 0.88f;  // how dark one stroke gets at most
    // These wait for a comparison with real pencils (see spikes/pencil), and no attribute sets them.
    float load = 2.2f;   // how fast a place gets dark the deeper the lead reaches there
    float soft = 0.35f;  // how gradually the contact begins, as a part of the paper's roughness
    float round = 2.5f;  // how the pressure falls to the sides: 2 is a parabola, more is flatter
};

// What a finger does to the dust of a pencil or a pastel after it is drawn.
struct Smudge
{
    float amount = 0.0f;  // the part of the dust that is loose and spreads
    float length = 1.0f;  // how far, as a multiple of the line's width
};

// The wax of a crayon.
struct Wax
{
    float relief = 1.0f;  // how high it stands, for the light that falls on it. 0 lies flat
    float gloss = 0.3f;   // how much it shines
};

// Paint as a brush leaves it. Lengths are multiples of the line's width.
struct Oil
{
    float load = 1.0f;      // how much paint the brush holds: with less it leaves the hollows of the ground open
    float runOut = 0.0f;    // how much of that is gone at the end of a stroke: at 1 many hairs give out before it
    float bristles = 0.5f;  // how unevenly the hairs hold paint, which makes the streaks along a stroke
    float relief = 1.0f;    // how high the paint stands, for the light that falls on it. 0 lies flat
    float gloss = 0.15f;    // how much it shines
    float mix = 0.0f;       // how much of a second color is on the brush, not mixed through
    pxr::GfVec3f mixColor = pxr::GfVec3f(1.0f);  // linear
    bool isKnife = false;   // spread with a palette knife, which has no hairs. Only strokes that fill a surface are
};

// Pigment in water. The paint's color is the one of an even wash of it on white paper, and its opacity is how
// much pigment the water holds.
struct Watercolor
{
    float load = 1.0f;         // how wet the brush is: with less it leaves the hollows of the paper dry
    float runOut = 0.0f;       // how much of that is gone at the end of a stroke
    float bristles = 0.0f;     // how much the hairs of the brush part, and hold more or less pigment
    float granulation = 0.5f;  // how much the pigment settles in the hollows of the paper
    bool wetInWet = false;     // laid while the watercolor before it is still wet, so the two run into each other
};

// Paint from an airbrush or a spray can.
struct Spray
{
    float load = 1.0f;      // how much paint arrives
    float softness = 0.8f;  // the part of the width on which it gets thinner: 0 is a sharp border
    float speckle = 0.1f;   // how much of it comes in drops
};

// What a sheet is made of.
enum class PaperKind
{
    kPlain,        // even grain without a direction
    kColdPressed,  // rounded bumps with creases between them, as of a watercolor sheet
    kRough,        // the same with deep pits
    kLaid,         // fine ribs, and a wider line across them now and then
    kCanvas,       // threads that go over and under each other
};

// What the lines of a picture are drawn on. Ink does not feel it.
struct Paper
{
    // Pixels from a bump to the next hollow, or from one thread or rib to the next, in a picture as high as
    // StyleSettings::referenceHeight.
    float grain = 1.5f;
    // How many pixels of the picture that is drawn each of those is. The table of a frame's styles says it.
    float scale = 1.0f;
    float fine = 0.65f;     // how strong each finer layer of bumps is, as a part of the one before
    int seed = 0;           // another sheet
    bool isOnLines = false;  // whether the grain moves with the lines, or stays where it is in the picture
    PaperKind kind = PaperKind::kPlain;
    bool show = false;  // whether the sheet is drawn too, under the lines: the picture is opaque then
    pxr::GfVec3f color = pxr::GfVec3f(0.93f, 0.92f, 0.87f);  // linear

    // Pixels from a bump to the next hollow in the picture that is drawn.
    double bump() const { return std::max(double(grain) * double(scale), 1e-3); }
};

struct LineStyle
{
    bool show = true;
    // Pixels. In what the settings say and in what a prim's style says, they are those of a picture as high as
    // the reference (see StyleSettings); in a style of a StyleTable, those of the picture that is drawn.
    float width = 1.5f;
    pxr::GfVec3f color = pxr::GfVec3f(0.0f);  // linear
    float opacity = 1.0f;
    // Lengths of dashes and gaps in turn, as multiples of the width. Empty for a solid line.
    std::vector<float> dashes;
    Medium medium = Medium::kInk;
    Pencil pencil;
    Pencil pastel = {0.75f, 0.97f, 3.5f, 0.5f, 4.0f};  // softer, and as broad at its sides as in the middle
    Smudge smudge;
    // Hard and smooth: it touches the bumps of the paper and nothing else, but leaves a lot there.
    Pencil crayon = {0.6f, 0.97f, 6.0f, 0.12f, 3.0f};
    Wax wax;
    Oil oil;
    Watercolor watercolor;
    Spray spray;
    float bleed = 0.0f;  // how far ink runs out of a line at most, as a multiple of the width

    // What a hand does to a line. Lengths are multiples of the width too, so one number scales a look.
    float taper = 0.0f;         // the length on which an end that nothing hides becomes thin
    float tip = 0.0f;           // how wide it is there, as a part of the width
    float gap = 0.0f;           // left free where a line goes behind another one
    float extend = 0.0f;        // how far a line goes beyond its end, or stops before it if negative
    float breakAngle = 180.0f;  // degrees: a sharper turn ends one stroke and starts another
    float pressure = 0.0f;      // how much the width goes up and down, as a part of it
    float wobble = 0.0f;        // how far the line strays to either side
    float wobbleLength = 50.0f;  // from one bulge of the wobble, or of the pressure, to the next
    float nibAngle = 40.0f;     // degrees from the horizontal, of the long side of a flat nib
    float nibContrast = 0.0f;   // 0 for a round nib, 1 for one without a thickness
    // How much the width goes with 1 over the distance from the camera: not at all, or up to 1 as much as the size
    // of things does. Without a perspective it does nothing.
    float distanceWeight = 0.0f;
    // Where a line has its width then, in the scene's unit of length. 0 is as far as the scene's middle.
    float fullDistance = 0.0f;
    // The part of the width that a line loses where its surface turns gently, or if negative where a curved one
    // turns sharply.
    float shapeWeight = 0.0f;
    int copies = 1;             // how often a line is drawn, each time with another wobble
    int seed = 0;               // another number gives another wobble
    bool flatEnds = false;      // cut off square, not round
    bool buildup = false;       // strokes that are not opaque add up where they overlap
    // Lines with a higher one are drawn over those with a lower one, whatever their types and colors. Visible lines
    // still lie over hidden ones and all the others: see StyleTable::drawOrder().
    int order = 0;

    // Whether lines need more than to be as wide as they are, where they are, in an even tone.
    bool isByHand() const;
    // Whether two styles do the same to a line with the same medium, but for its width, color and dashes.
    bool hasHandOf(const LineStyle& other) const;
};

// The same look without what a hand, a nib or the distance does to a line: strokes that fill an area side by side leave
// nothing open between them.
LineStyle steady(LineStyle look);

// The parts of a style that someone chose. The rest comes from the style underneath.
struct StyleEdits
{
    std::optional<bool> show;
    std::optional<float> width;
    // Of a prim's style: the height of the picture in which its width is right, in place of the settings' (see
    // StyleSettings::referenceHeight). 0 is a width in pixels of any picture. No setting for a type of line has one.
    std::optional<float> referenceHeight;
    std::optional<pxr::GfVec3f> color;
    std::optional<float> opacity;
    std::optional<std::vector<float>> dashes;
    std::optional<float> taper, tip, gap, extend, breakAngle, pressure, wobble, wobbleLength, nibAngle, nibContrast;
    std::optional<float> distanceWeight, fullDistance, shapeWeight;
    std::optional<int> copies, seed, order;
    std::optional<bool> flatEnds, buildup;
    std::optional<Medium> medium;
    std::optional<float> touch, darkness;  // of the pencil, the pastel or the crayon
    std::optional<float> smudge, smudgeLength;
    std::optional<float> load, runOut, bristles, relief, gloss, mix;  // of the paint, and two of the wax
    std::optional<pxr::GfVec3f> mixColor;
    std::optional<float> granulation;  // of the watercolor
    std::optional<bool> wetInWet;
    std::optional<float> softness, speckle;  // of the spray
    std::optional<float> bleed;              // of the ink

    void apply(LineStyle* style) const;
};

// What a pen draws on a surface to show light and form.
enum class SurfaceMarks
{
    kNone,
    kEngraving,  // parallel lines that are wider where it is darker
    kHatching,   // the same in strokes, and more of them where it is darker
    kDots,       // more and larger ones where it is darker
    kPaint,      // strokes of a brush all over it, in the color of its material
    kPaper,      // sheets of cut paper, one for each tone, in the color of its material
};

// Whether marks cover a surface with the color of its material, and the light does not count that.
inline bool isInColor(SurfaceMarks marks) { return marks == SurfaceMarks::kPaint || marks == SurfaceMarks::kPaper; }

// What lines, strokes and paint on a surface follow.
enum class MarksAlong
{
    kPlanes,     // planes that cut through the object
    kCurvature,  // the way that it is bent the most, as rings around a limb
    kAcross,     // at a right angle to that, and so along the limb
};

// What paint is laid on a surface with.
enum class PaintBrush
{
    kStrokes,  // a brush that is drawn along the form
    kTouches,  // the tip of a small brush: each touch is a purer color than the one that all of them make for the eye
    kKnife,    // a palette knife: broad straight slabs with a ridge where it is lifted
};

// How much a dark material counts for marks if nobody says it.
inline constexpr float kUsualMarkMaterial = 0.5f;

// How much the smaller brushes do in paint, if nobody says it.
inline constexpr float kUsualMarkDetail = 0.5f;

// How much one stroke of paint differs from the next in its color, and the most of that.
inline constexpr float kUsualMarkVariety = 1.0f, kMostMarkVariety = 2.0f;

// The most colors that paint can have from shadow to light.
inline constexpr size_t kMostMarkColors = 8;

// The widest gap between two things that are filled, as the time that takes goes with its square.
inline constexpr float kMostMarkGap = 50.0f;
// Of cut paper.
inline constexpr int kUsualSheets = 3;
inline constexpr float kUsualPaperShadow = 6.0f, kMostPaperShadow = 100.0f, kUsualCurl = 0.3f;

// What a prim says about that. What it leaves out is up to the prims above.
struct MarkEdits
{
    std::optional<SurfaceMarks> marks;
    pxr::SdfPath style;  // of the pen
    std::optional<bool> isCrossed;  // whether there is a second layer where it is dark
    std::optional<bool> isOfLight;  // whether marks are widest in the light
    std::optional<float> spacing;   // pixels from one to the next, as lengths of a style are
    // Across the planes that cut the lines out of the surface, in the object's own axes.
    std::optional<pxr::GfVec3f> axis;
    std::optional<MarksAlong> along;
    std::optional<bool> shades;  // whether it throws shadows, for whatever has marks
    std::optional<float> material;  // how much a dark material makes the tone darker, from 0 to 1
    std::optional<float> fill;  // how much of all tones is filled, from 0 to 1: with 0.4 the darkest four tenths
    std::optional<float> detail;  // how much the smaller brushes do, from 0 for nothing to 1 for all that they can
    // Of paint, from shadow to light, in place of those of the material. None in it is that of the material again.
    std::optional<std::vector<pxr::GfVec3f>> colors;
    std::optional<PaintBrush> brush;  // of paint
    std::optional<float> variety;     // of paint: how much one stroke differs from the next in its color. 1 is the usual one
    // Of paint: what all of its colors are mixed from. None in it is any color again.
    std::optional<std::vector<pxr::GfVec3f>> pigments;
    // Of cut paper: how many tones, how far a shadow falls in pixels, and how much edges bend up, from 0 to 1.
    std::optional<int> sheets;
    std::optional<float> shadow, curl;
    std::optional<float> gap;  // pixels of paper between what is filled and its outline, where it covers something filled

    MarkEdits over(const MarkEdits& above) const;
    bool operator<(const MarkEdits& other) const;
    // How much of its material counts. Paint and paper have all of its color if nobody says it.
    float materialPart() const
    {
        return material.value_or(isInColor(marks.value_or(SurfaceMarks::kNone)) ? 1.0f : kUsualMarkMaterial);
    }
};

// What is drawn of the fur on a surface that has no strands of its own.
enum class SurfaceFur
{
    kNone,
    kTufts,  // strokes that are made up where the form needs them: see tufts.h
    kPaint,  // strokes of a brush all over the skin, in its colors: see tufts.h
};

inline constexpr float kUsualFurSpacing = 6.0f, kUsualFurShadow = 0.8f, kUsualFurLift = 0.35f;
inline constexpr float kUsualFurCover = 2.5f, kUsualFurWidth = 0.42f;  // of paint
// Of paint too: how much one stroke differs from the next in its color, how dark the shadow is that something throws on
// the fur, how soft the border of that shadow is, and which part of its width a stroke may lie over what is in front.
inline constexpr float kUsualFurVariety = 1.0f, kUsualFurShade = 1.0f, kUsualFurSoft = 1.0f, kUsualFurOverlap = 0.3f;
inline const pxr::GfVec3f kUsualFurDirection(0.0f, -1.0f, 0.0f);

// What a prim says about that. What it leaves out is up to the prims above.
struct FurEdits
{
    std::optional<SurfaceFur> fur;
    pxr::SdfPath style;  // of the pen
    std::optional<float> length;  // in the object's own unit. However short it is, a tuft is long enough to be seen
    std::optional<pxr::GfVec3f> direction;  // the way it is combed, in the object's own axes
    std::optional<float> lift;     // how much it stands off the surface where it starts: 0 lies flat, 1 stands straight
    std::optional<float> spacing;  // pixels from one to the next where all are wanted, as lengths of a style are
    std::optional<float> shadow;   // how much of that is wanted where it is dark. 0 leaves the rim
    std::optional<bool> hasSkin;   // whether the surface keeps its own lines
    // Of paint: how many strokes lie over a place of the skin, how wide a stroke is as a part of its length, and how wide
    // it is at most, in the object's own unit. With 0 its length alone says that.
    std::optional<float> cover, width, widest;
    // Of paint: how much the color of one stroke differs from that of the next, where 1 is as it is by itself. How dark
    // the shadow is that something throws on the fur, from 0 to 1, and how soft its border is: a stroke is as dark as so
    // many times its own size of the skin is. Which part of half its width a stroke may lie over something else that
    // is in front of it: with 1 only its middle is asked whether it is hidden.
    std::optional<float> variety, shade, soft, overlap;

    bool grows() const { return fur.value_or(SurfaceFur::kNone) != SurfaceFur::kNone; }
    // Whether the surface below has no lines.
    bool hidesLines() const { return grows() && !hasSkin.value_or(false); }

    FurEdits over(const FurEdits& above) const;
    bool operator<(const FurEdits& other) const;
};

// The styles a prim asks for, by path. An empty path leaves the choice to the prims above, and the
// root path, which no style has, asks for none whatever those say.
struct StyleBinding
{
    pxr::SdfPath all, hidden, under, reflection, through;
    std::array<pxr::SdfPath, kLineTypeCount> types;
    MarkEdits marks;
    FurEdits fur;

    // This one, completed by what `above` says.
    StyleBinding over(const StyleBinding& above) const;
    // Some order, the same only within one process.
    bool operator<(const StyleBinding& other) const;
};

// What the renderer's settings say about styles.
struct StyleSettings
{
    LineStyle line;
    std::array<StyleEdits, kLineTypeCount> types;
    StyleEdits hidden, under;
    StyleEdits reflection;  // of lines in mirrors
    StyleEdits through;     // of lines behind clear surfaces
    // How much of its opacity such a line loses with what the surfaces before it hold back: all of that at 1, and
    // nothing at 0, where all of them look the same.
    float throughFade = 1.0f;
    Paper paper;
    // The height of the picture, in pixels, in which the lengths that are pixels are right: widths, the grain of
    // the paper, and what the settings for motion say in pixels. In a picture of another height each is as much
    // longer or shorter, so the picture looks the same at any size. 0: they are pixels of any picture, and so are
    // the widths of the styles that say otherwise.
    float referenceHeight = 1080.0f;
};

// How many pixels a length of 1 is in a picture that is `height` pixels high. 1 if the reference is 0, or if
// nothing says how high the picture is, which is a height of 0.
double lengthScale(float referenceHeight, double height);

// Styles that are drawn as one, in one color and with one LineStyle::order: nothing goes between them.
struct StyleLayer
{
    pxr::GfVec3f color;
    float opacity;
    bool buildup;  // each line lies over the ones before it, as with a pencil or with paint
    Medium medium;
    Pencil pencil;
    Pencil pastel;
    Smudge smudge;
    Pencil crayon;
    Wax wax;
    Oil oil;
    Watercolor watercolor;
    Spray spray;
    float bleed;
    std::vector<int> styles;  // in the order they are drawn in
};

// The dry stick that a style or a layer is drawn with, or null if it is something else.
template <class Look>
const Pencil* stickOf(const Look& look)
{
    switch (look.medium)
    {
    case Medium::kPencil: return &look.pencil;
    case Medium::kPastel: return &look.pastel;
    case Medium::kCrayon: return &look.crayon;
    default: return nullptr;
    }
}

// Whether a finger can rub it. Wax sticks to the paper.
template <class Look>
bool isDust(const Look& look)
{
    return look.medium == Medium::kPencil || look.medium == Medium::kPastel;
}

// Whether it stands on the picture, and light falls on it.
template <class Look>
bool hasBody(const Look& look)
{
    return look.medium == Medium::kOil || look.medium == Medium::kCrayon;
}

// The finished styles of one frame.
class StyleTable
{
public:
    // For each binding: a style for every type of hidden lines, one for every type of visible ones, one for what is
    // drawn under each of these, one for every type in a mirror, and kThroughLevels for every type behind clear
    // surfaces. A later step wins: the settings, the settings for the type, the prim's style, the prim's style for
    // the type.
    //
    // A hidden line has the color and the opacity of the visible line of its type. Unless something
    // asks for more it is not shown; if it is, it is dashed and half as wide as `settings.line`.
    //
    // Under a visible line there may be another one at the same place, such as a wash under ink. It is as the
    // visible one but for what is said about it, and is not shown unless something asks for it.
    //
    // A line in a mirror is as the visible one of its type too, but paler, and not shown unless something asks for it.
    //
    // So is a line behind clear surfaces. Its opacity is that of its style times what the surfaces let through, to
    // the nearest of the levels.
    //
    // `height` is that of the whole picture, in pixels: see StyleSettings::referenceHeight. The widths of the
    // styles here are pixels of that picture.
    using Find = std::function<const StyleEdits*(const pxr::SdfPath&)>;
    StyleTable(const StyleSettings& settings, Find find, double height = 0.0);

    // The index of the binding's first style. Add an index() to it.
    int add(const StyleBinding& binding);
    static int index(LineType type, bool hidden) { return (hidden ? 0 : kLineTypeCount) + type; }
    // The styles of a binding again, as they are after add(), for the outlines of where something was: only
    // outlines are shown, in the style of its motion lines and `opacity` times as strong. Its motion lines have
    // that style too.
    int addFaded(int base, float opacity);
    // Styles that show nothing.
    int addNone();
    // A style for strokes that together make an area of paint. All areas lie under all lines, those with a lower
    // order first. Its width is pixels of this picture.
    int addArea(const LineStyle& look, int order);
    bool isArea(int style) const { return _areas.count(style - style % kPerBinding) > 0; }
    // A look with what a prim's style says about it. The width that says is the only one that is made to fit this
    // picture. The same look if there is no such style.
    LineStyle edited(const LineStyle& look, const pxr::SdfPath& style) const;
    // Whether that says something about one of its parts.
    template <class T>
    bool says(const pxr::SdfPath& style, std::optional<T> StyleEdits::*part) const
    {
        const StyleEdits* const edits = _find(style);
        return edits && (edits->*part).has_value();
    }
    // Of what goes under a visible line.
    static int underOf(int visibleStyle) { return visibleStyle + kLineTypeCount; }
    // Of what hides a line of any style. Those in mirrors have none.
    static int hiddenOf(int style) { return style - style % kPerBinding + index(typeOf(style), true); }
    static bool isVisible(int style) { return style % kPerBinding / kLineTypeCount == 1; }
    // Of a line in a mirror.
    static int reflectionOf(int visibleStyle) { return visibleStyle + 2 * kLineTypeCount; }
    // Of a line behind clear surfaces that let so much of it through: from 1, the least, to kThroughLevels.
    static int throughOf(int visibleStyle, int level) { return visibleStyle + (2 + level) * kLineTypeCount; }
    // Hidden lines first, then those in mirrors, then those behind clear surfaces, the palest first, then what lies
    // under all visible ones, then these. Of each, the types in their order. layers() has LineStyle::order go before
    // the types.
    static int drawOrder(int style)
    {
        constexpr int kOrder[] = {0, kThroughLevels + 3, kThroughLevels + 2, 1};
        const int i = style % kPerBinding, set = i / kLineTypeCount;
        return (set < 4 ? kOrder[set] : set - 2) * kLineTypeCount + i % kLineTypeCount;
    }
    static bool isHidden(int style) { return style % kPerBinding / kLineTypeCount == 0; }
    static bool isUnder(int style) { return style % kPerBinding / kLineTypeCount == 2; }
    static bool isReflection(int style) { return style % kPerBinding / kLineTypeCount == 3; }
    static bool isThrough(int style) { return style % kPerBinding / kLineTypeCount >= 4; }
    static LineType typeOf(int style) { return LineType(style % kPerBinding % kLineTypeCount); }
    // See throughOf(). 0 for a style of anything else.
    static int levelOf(int style) { return std::max(style % kPerBinding / kLineTypeCount - 3, 0); }

    const std::vector<LineStyle>& styles() const { return _styles; }
    const Paper& paper() const { return _settings.paper; }
    // How many pixels of this picture a pixel of the settings is: see lengthScale().
    double scale() const { return _scale; }
    // What is drawn after this feels the paper, but the sheet is not in the picture.
    void hideSheet() { _settings.paper.show = false; }
    // Lines in mirrors as strong as the visible ones, but for those that something gives an opacity: for a picture
    // of theirs alone, which a host takes from the light in the mirror.
    // Whether that changes any.
    bool showReflectionsWhole();
    // Whether a line of this style leaves a mark.
    bool draws(int style) const
    {
        const LineStyle& s = _styles[size_t(style)];
        return s.show && s.width > 0.0f && s.opacity > 0.0f;
    }
    // Whether any hidden line leaves a mark.
    bool drawsHidden() const;
    // Whether any line in a mirror does.
    bool drawsReflections() const;
    // Whether any line behind clear surfaces does.
    bool drawsThrough() const;
    // Whether a line of this visible style does there, at any level.
    bool drawsThrough(int visibleStyle) const;
    // Whether any style that leaves a mark is one by hand.
    bool hasHand() const;
    // Every style that leaves a mark, from the first layer to the last one drawn.
    std::vector<StyleLayer> layers() const;

private:
    static constexpr int kPerBinding = (4 + kThroughLevels) * kLineTypeCount;

    // What some edits do to a style, with the width they say in pixels of this picture.
    void _apply(const StyleEdits& edits, LineStyle* style) const;

    StyleSettings _settings;
    Find _find;
    double _height, _scale;
    std::map<StyleBinding, int> _known;
    std::map<std::pair<int, float>, int> _faded;
    std::map<int, int> _areas;  // the order of each, by the first style of its block
    int _none = -1;
    std::vector<LineStyle> _styles;
    std::map<int, float> _wholeReflections;  // the opacity of the visible line, by the style of a paler one
};

}  // namespace usdcc_npr
