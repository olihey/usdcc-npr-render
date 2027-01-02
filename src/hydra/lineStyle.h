// Line styles in Hydra: LineStyle prims, and the prims that ask for them.
#pragma once

#include "core/motion.h"
#include "core/strands.h"
#include "core/style.h"
#include "core/volume.h"

#include <pxr/pxr.h>
#include <pxr/base/tf/staticTokens.h>
#include <pxr/base/vt/array.h>
#include <pxr/base/vt/value.h>
#include <pxr/imaging/hd/changeTracker.h>
#include <pxr/imaging/hd/renderIndex.h>
#include <pxr/imaging/hd/sprim.h>

#include <functional>
#include <optional>

PXR_NAMESPACE_OPEN_SCOPE

// lineStyle is the Hydra type of a LineStyle prim, whose attributes are in its container `npr`, and frameStyle that of a
// FrameStyle prim, which is the same (see hydra/frameStyle.h).
// Any prim may have a container `lineBinding` with the paths of the styles it asks for, each by the
// name of the relationship without its "npr:". What a prim says about its motion is there too: `motion`,
// `motion:joints`, and as `motion:figure` the path of the prim that says it. So is how smoke is painted, as `volume:*`.
#define HDUSDCCNPR_LINE_TOKENS              \
    (lineStyle)                             \
    (npr)                                   \
    (lineBinding)                           \
    (style)                                 \
    ((hiddenStyle, "hidden:style"))         \
    ((underStyle, "under:style"))           \
    ((reflectionStyle, "reflection:style")) \
    ((throughStyle, "through:style"))       \
    (frameStyle)                            \
    ((frameStyleBinding, "frame:style"))    \
    (show)                                  \
    (width)                                 \
    (referenceHeight)                       \
    (color)                                 \
    (opacity)                               \
    (dashes)                                \
    (taper)                                 \
    (tip)                                   \
    (gap)                                   \
    (extend)                                \
    (breakAngle)                            \
    (pressure)                              \
    (wobble)                                \
    (wobbleLength)                          \
    (nibAngle)                              \
    (nibContrast)                           \
    (distanceWeight)                        \
    (fullDistance)                          \
    (shapeWeight)                           \
    (copies)                                \
    (seed)                                  \
    (order)                                 \
    (flatEnds)                              \
    (buildup)                               \
    (medium)                                \
    (ink)                                   \
    (pencil)                                \
    (oil)                                   \
    (watercolor)                            \
    (touch)                                 \
    (darkness)                              \
    (load)                                  \
    (runOut)                                \
    (bristles)                              \
    (relief)                                \
    (gloss)                                 \
    (mix)                                   \
    (mixColor)                              \
    (granulation)                           \
    (wetInWet)                              \
    (pastel)                                \
    (smudge)                                \
    (smudgeLength)                          \
    (crayon)                                \
    (airbrush)                              \
    (bleed)                                 \
    (softness)                              \
    (speckle)                               \
    (motion)                                \
    ((motionJoints, "motion:joints"))       \
    ((motionFigure, "motion:figure"))       \
    ((volumeFill, "volume:fill"))           \
    ((volumeFillStyle, "volume:fill:style")) \
    ((volumeColors, "volume:colors"))       \
    ((volumeColorsFrom, "volume:colorsFrom")) \
    ((volumeHotColor, "volume:hotColor"))   \
    ((volumeHeatColors, "volume:heatColors")) \
    ((volumeHeatCuts, "volume:heatCuts"))   \
    ((volumeCuts, "volume:cuts"))           \
    ((volumeStrength, "volume:strength"))   \
    ((volumeHottest, "volume:hottest"))     \
    ((volumeSmooth, "volume:smooth"))       \
    ((volumeFrames, "volume:frames"))       \
    ((volumeResolution, "volume:resolution")) \
    ((volumeStrokes, "volume:strokes"))     \
    ((volumePlaces, "volume:places"))       \
    ((volumeCalm, "volume:calm"))           \
    ((volumeFacetSize, "volume:facetSize")) \
    ((volumeShadow, "volume:shadow"))       \
    ((volumeMarks, "volume:marks"))         \
    ((volumeMarksStyle, "volume:marks:style")) \
    ((volumeMarksPattern, "volume:marks:pattern")) \
    ((volumeMarksTone, "volume:marks:tone")) \
    ((volumeMarksLightColor, "volume:marks:lightColor")) \
    ((volumeMarksSpacing, "volume:marks:spacing")) \
    ((volumeMarksAngle, "volume:marks:angle")) \
    ((volumeMarksBend, "volume:marks:bend")) \
    ((volumeEdge, "volume:edge"))           \
    ((volumeEdgeSize, "volume:edge:size"))  \
    ((volumeEdgeAmount, "volume:edge:amount")) \
    ((volumeLost, "volume:lost"))           \
    ((automatic, "auto"))                   \
    (material)                              \
    (colors)                                \
    (shapes)                                \
    (strokes)                               \
    (layers)                                \
    (facets)                                \
    (mist)                                  \
    (contours)                              \
    (engraving)                             \
    (hatching)                              \
    (dots)                                  \
    (ribbons)                               \
    (plain)                                 \
    (crossed)                               \
    (spiral)                                \
    (loose)                                 \
    (shadow)                                \
    (light)                                 \
    (smooth)                                \
    (broken)                                \
    (scalloped)                             \
    (jagged)                                \
    (tongues)                               \
    (none)                                  \
    (lines)                                 \
    (multiples)                             \
    (smear)

TF_DECLARE_PUBLIC_TOKENS(HdUsdccNprLineTokens, HDUSDCCNPR_LINE_TOKENS);

// What a prim says about marks on its surfaces, in the same container `lineBinding`. A list of its own, as the one above is
// about as long as Microsoft's compiler takes.
#define HDUSDCCNPR_MARKS_TOKENS       \
    (marks)                           \
    ((marksStyle, "marks:style"))     \
    ((marksPattern, "marks:pattern")) \
    ((marksTone, "marks:tone"))       \
    ((marksSpacing, "marks:spacing")) \
    ((marksAxis, "marks:axis"))       \
    ((marksShades, "marks:shades"))   \
    ((marksMaterial, "marks:material")) \
    ((marksFill, "marks:fill"))       \
    ((marksGap, "marks:gap"))         \
    ((marksAlong, "marks:along"))     \
    ((marksDetail, "marks:detail"))   \
    ((marksColors, "marks:colors"))   \
    (planes)                          \
    (curvature)                       \
    (across)                          \
    (paint)                           \
    (paper)                           \
    ((marksSheets, "marks:sheets"))   \
    ((marksShadow, "marks:shadow"))   \
    ((marksCurl, "marks:curl"))     \
    ((marksBrush, "marks:brush"))   \
    ((marksVariety, "marks:variety")) \
    ((marksPigments, "marks:pigments")) \
    (strokes)                         \
    (touches)                         \
    (knife)

TF_DECLARE_PUBLIC_TOKENS(HdUsdccNprMarksTokens, HDUSDCCNPR_MARKS_TOKENS);

// What a prim says about how curves are drawn, in the same container.
#define HDUSDCCNPR_STRANDS_TOKENS         \
    (strands)                             \
    ((strandsSpacing, "strands:spacing")) \
    ((strandsShadow, "strands:shadow"))   \
    ((strandsCoat, "strands:coat"))       \
    ((strandsColor, "strands:color"))     \
    ((strandsShade, "strands:shade"))     \
    (all)                                 \
    (chosen)                              \
    ((strandsLockSize, "strands:lockSize")) \
    (flow)                                \
    (locks)                               \
    (own)

TF_DECLARE_PUBLIC_TOKENS(HdUsdccNprStrandsTokens, HDUSDCCNPR_STRANDS_TOKENS);

// What a prim says about the fur on its surfaces, in the same container. Primvars of a mesh may have the names of its
// length, its direction and its lift too.
#define HDUSDCCNPR_FUR_TOKENS           \
    (fur)                               \
    ((furStyle, "fur:style"))           \
    ((furLength, "fur:length"))         \
    ((furDirection, "fur:direction"))   \
    ((furLift, "fur:lift"))             \
    ((furSpacing, "fur:spacing"))       \
    ((furShadow, "fur:shadow"))         \
    ((furSkin, "fur:skin"))             \
    ((furCover, "fur:cover"))           \
    ((furWidth, "fur:width"))           \
    ((furWidest, "fur:widest"))         \
    ((furVariety, "fur:variety"))       \
    ((furShade, "fur:shade"))           \
    ((furShadeSoft, "fur:shade:soft"))  \
    ((furOverlap, "fur:overlap"))       \
    (tufts)

TF_DECLARE_PUBLIC_TOKENS(HdUsdccNprFurTokens, HDUSDCCNPR_FUR_TOKENS);

// Three numbers, or a text of them: a host's UI may have no other way. `what` is for the warning about another text.
std::optional<GfVec3f> HdUsdccNprReadThree(VtValue const& value, const char* what);
std::optional<GfVec3f> HdUsdccNprReadColor(VtValue const& value);

// The parts of a style that `get` has a value for, asked for by the names above. Dashes are an array
// of numbers or a string of them.
usdcc_npr::StyleEdits HdUsdccNprReadStyle(std::function<VtValue(TfToken const&)> const& get);

// The styles that a prim or one of its parents asks for, and the marks and the fur on its surfaces. A native instance's parents end at the root
// of what is instanced.
usdcc_npr::StyleBinding HdUsdccNprReadBinding(HdRenderIndex const& index, SdfPath const& id);

// What a prim or one of its parents says about its motion.
struct HdUsdccNprMotion
{
    std::optional<usdcc_npr::MotionKind> kind;
    VtTokenArray joints;  // the parts of a skeleton that are drawn again
    SdfPath figure;       // the prim that says so, for all below it
};

// "none", "lines" or "multiples", and "smear", which is none for this renderer. Nothing for anything else, with a
// warning unless it is empty.
std::optional<usdcc_npr::MotionKind> HdUsdccNprReadMotionKind(VtValue const& value);

HdUsdccNprMotion HdUsdccNprReadMotion(HdRenderIndex const& index, SdfPath const& id);

// What a prim or one of its parents says about how a volume is read.
struct HdUsdccNprVolumeReading
{
    int resolution = 256;     // the most voxels along a side
    bool isOverTime = false;  // whether its tones are those of the frames beside it too
    // Whether the smoke and what is hot have the colors of the material, if it has some that can be read. If not, or if
    // these say no, those of the look are what the prims say, or the usual ones.
    bool wantsSmoke = true, wantsHeat = true;
    bool isAsked = false;  // for the material, by name: then it is worth a warning that it has none
    bool hasHeatCuts = false;
};

// The same about how smoke is painted.
usdcc_npr::VolumeLook HdUsdccNprReadVolumeLook(HdRenderIndex const& index, SdfPath const& id,
                                               HdUsdccNprVolumeReading* reading);

// What a prim or one of its parents says about how its curves are drawn.
usdcc_npr::StrandLook HdUsdccNprReadStrandLook(HdRenderIndex const& index, SdfPath const& id);

// Makes every mesh read again where it is and was, before the next frame. For settings that change which
// times that is: nothing else tells a mesh.
void HdUsdccNprDirtyPlacements(HdRenderIndex const& index);

// Has materials read again before the next frame. Not every host lets a delegate ask for that by the change tracker.
void HdUsdccNprDirtyMaterials(HdRenderIndex& index, SdfPathVector const& materials);

class HdUsdccNprLineStyle final : public HdSprim
{
public:
    explicit HdUsdccNprLineStyle(SdfPath const& id) : HdSprim(id) {}

    HdDirtyBits GetInitialDirtyBitsMask() const override { return HdChangeTracker::AllDirty; }
    void Sync(HdSceneDelegate* sceneDelegate, HdRenderParam* renderParam, HdDirtyBits* dirtyBits) override;
    void Finalize(HdRenderParam* renderParam) override;
};

PXR_NAMESPACE_CLOSE_SCOPE
