// The renderer's settings: as a host's UI shows them, and as a stage's RenderSettings prim has them.
#pragma once

#include "core/frame.h"

#include <pxr/pxr.h>
#include <pxr/base/tf/staticTokens.h>
#include <pxr/base/vt/dictionary.h>
#include <pxr/imaging/hd/camera.h>
#include <pxr/imaging/hd/renderDelegate.h>
#include <pxr/imaging/hd/renderIndex.h>
#include <pxr/imaging/hd/renderSettingsSchema.h>

PXR_NAMESPACE_OPEN_SCOPE

#define HDUSDCCNPR_SETTINGS_TOKENS           \
    ((creaseAngle, "npr:creaseAngle"))       \
    ((outlineMinLength, "npr:outline:minLength")) \
    ((curveTolerance, "npr:curveTolerance")) \
    ((roundMeshes, "npr:roundMeshes"))       \
    ((hideOccluded, "npr:hideOccluded"))     \
    ((visibility, "npr:visibility"))         \
    ((depthOfField, "npr:depthOfField"))     \
    ((preview, "npr:preview"))               \
    ((previewTolerance, "npr:preview:curveTolerance")) \
    ((roughAfter, "npr:paint:roughAfter")) \
    ((paintUnfinished, "npr:paint:unfinished")) \
    ((paintFocus, "npr:paint:focus"))       \
    ((paintOverImage, "npr:paintOver:image")) \
    ((paintOverKey, "npr:paintOver:key"))  \
    ((paintOverWriteKey, "npr:paintOver:writeKey")) \
    ((pickSurfaces, "npr:pickSurfaces"))     \
    ((mirrors, "npr:reflection:mirrors"))    \
    ((throughFade, "npr:through:fade"))      \
    ((marksLight, "npr:marks:light"))        \
    ((svgFile, "npr:svgFile"))               \
    ((svgCuts, "npr:svg:cuts"))              \
    ((grainSize, "npr:grain:size"))          \
    ((grainAnchor, "npr:grain:anchor"))      \
    ((grainSeed, "npr:grain:seed"))          \
    ((paperKind, "npr:paper:kind"))          \
    ((paperShow, "npr:paper:show"))          \
    ((paperColor, "npr:paper:color"))        \
    ((motion, "npr:motion"))                 \
    ((motionLength, "npr:motion:length"))    \
    ((motionSubframes, "npr:motion:subframes")) \
    ((motionCount, "npr:motion:count"))      \
    ((motionThreshold, "npr:motion:threshold")) \
    ((motionSpacing, "npr:motion:spacing"))  \
    ((motionSpacingDisarray, "npr:motion:spacingDisarray")) \
    ((motionGroup, "npr:motion:group"))      \
    ((motionGroupSpacing, "npr:motion:groupSpacing")) \
    ((motionLengthDisarray, "npr:motion:lengthDisarray")) \
    ((motionOffset, "npr:motion:offset"))    \
    ((motionWidthDisarray, "npr:motion:widthDisarray")) \
    ((motionReplace, "npr:motion:replace"))  \
    ((motionWhole, "npr:motion:whole"))      \
    ((styleMode, "npr:style:mode"))          \
    ((styleBaseSamples, "npr:style:baseSamples")) \
    ((styleBaseDenoise, "npr:style:baseDenoise")) \
    ((styleLineMix, "npr:style:lineMix"))    \
    ((styleSeed, "npr:style:seed"))          \
    ((styleBrushSize, "npr:style:brushSize")) \
    ((styleGranulation, "npr:style:granulation")) \
    ((styleEdgeDarkening, "npr:style:edgeDarkening")) \
    ((styleWetness, "npr:style:wetness"))    \
    ((stylePaperScale, "npr:style:paperScale")) \
    ((styleLightSteps, "npr:style:lightSteps")) \
    ((styleShadowCoolness, "npr:style:shadowCoolness")) \
    ((styleOverhang, "npr:style:overhang"))  \
    ((styleExemplarPreset, "npr:style:exemplarPreset")) \
    ((styleExemplar, "npr:style:exemplar"))  \
    ((styleExemplarGuide, "npr:style:exemplarGuide")) \
    ((styleUniformity, "npr:style:uniformity")) \
    ((styleStyleWeight, "npr:style:styleWeight")) \
    ((styleColorPreserve, "npr:style:colorPreserve")) \
    ((stylePatchScale, "npr:style:patchScale")) \
    ((stylePixelSize, "npr:style:pixel:size")) \
    ((stylePixelPalette, "npr:style:pixel:palette")) \
    ((stylePixelColors, "npr:style:pixel:colors")) \
    ((stylePixelPaletteColors, "npr:style:pixel:paletteColors")) \
    ((stylePixelDither, "npr:style:pixel:dither")) \
    ((stylePixelOutline, "npr:style:pixel:outline")) \
    ((styleHatchingAngle, "npr:style:hatching:angle")) \
    ((styleHatchingFlow, "npr:style:hatching:flow")) \
    ((styleHatchingSpacing, "npr:style:hatching:spacing")) \
    ((styleHatchingWidth, "npr:style:hatching:width")) \
    ((styleHatchingLayers, "npr:style:hatching:layers")) \
    ((styleHatchingTint, "npr:style:hatching:tint")) \
    ((styleHatchingOutline, "npr:style:hatching:outline")) \
    ((styleHatchingInkColor, "npr:style:hatching:inkColor")) \
    ((styleHatchingPaperColor, "npr:style:hatching:paperColor")) \
    (plain)                                   \
    (coldPressed)                             \
    (rough)                                   \
    (laid)                                    \
    (canvas)                                  \
    (rounding)                                \
    (clip)                                    \
    (svg)                                     \
    (always)                                  \
    (never)                                   \
    (paper)                                   \
    (line)                                    \
    (off)                                     \
    (watercolor)                              \
    (painterly)                               \
    (comic)                                   \
    (cel)                                     \
    (ligneClaire)                             \
    (gouache)                                 \
    (oil)                                     \
    (sumie)                                   \
    (hatching)                                \
    (woodblock)                               \
    (pastel)                                  \
    (pixel)                                   \
    (stylit)                                  \
    (oil_impasto)                             \
    (watercolor_wash)                         \
    (colored_pencil)                          \
    (arcane_gouache)                          \
    (charcoal_sketch)                         \
    (gold_lacquer)                            \
    (custom)                                  \
    (even)                                    \
    (picture)                                 \
    (grays)                                   \
    (gameBoy)                                 \
    (pico8)                                   \
    (commodore64)

TF_DECLARE_PUBLIC_TOKENS(HdUsdccNprSettingsTokens, HDUSDCCNPR_SETTINGS_TOKENS);

// Colors beside Hydra's own: the lines in mirrors alone, and all the others.
#define HDUSDCCNPR_AOV_TOKENS ((reflection, "npr:reflection"))((direct, "npr:direct"))
TF_DECLARE_PUBLIC_TOKENS(HdUsdccNprAovTokens, HDUSDCCNPR_AOV_TOKENS);

HdRenderSettingDescriptorList HdUsdccNprSettingDescriptors();

// The active RenderSettings prim, straight from the scene. Not defined when there is none.
//
// Not from a Bprim: that one would not hear of an edit of a product, or of a name that changes with the
// frame. The prim only declares that it depends on its products, and nothing here acts on that.
HdRenderSettingsSchema HdUsdccNprFindRenderSettings(HdRenderIndex const& index);

// The `npr:*` attributes of the active RenderSettings prim that have a value.
VtDictionary HdUsdccNprReadStageSettings(HdRenderIndex const& index);

// The lens of a camera, or none where there is no camera, it is no perspective one, it has no f-stop or focus distance,
// or the active RenderSettings prim disables depth of field.
usdcc_npr::Lens HdUsdccNprReadLens(HdCamera const* camera, HdRenderIndex const& index);

// A setting that the host has changed from its default wins, then the prim's, then the default.
usdcc_npr::Settings HdUsdccNprReadSettings(HdRenderDelegate const& delegate, VtDictionary const& stageSettings);

// The full-frame style of a FrameStyle prim that says `own`. What it leaves out is as the settings say.
usdcc_npr::FrameStyleSettings HdUsdccNprReadFrameStyle(HdRenderDelegate const& delegate,
                                                       VtDictionary const& stageSettings, VtDictionary const& own);

// Of the settings for motion, those that say at which times a mesh is asked where it was: which motion, how
// long and how many times a frame. The rest is as it is without any setting. For a mesh, which needs no more.
usdcc_npr::MotionSettings HdUsdccNprReadMotionSampling(HdRenderDelegate const& delegate, HdRenderIndex const& index);

PXR_NAMESPACE_CLOSE_SCOPE
