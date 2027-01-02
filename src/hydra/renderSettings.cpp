#include "hydra/renderSettings.h"

#include "core/pixelPalette.h"
#include "hydra/lineStyle.h"

#include <pxr/base/gf/vec2f.h>
#include <pxr/base/tf/diagnostic.h>
#include <pxr/base/tf/stringUtils.h>
#include <pxr/imaging/hd/sceneIndex.h>
#include <pxr/imaging/hd/tokens.h>
#include <pxr/imaging/hd/utils.h>
#include <pxr/usd/sdf/assetPath.h>

#include <algorithm>
#include <cmath>
#include <sstream>
#include <string>

PXR_NAMESPACE_OPEN_SCOPE

TF_DEFINE_PUBLIC_TOKENS(HdUsdccNprSettingsTokens, HDUSDCCNPR_SETTINGS_TOKENS);
TF_DEFINE_PUBLIC_TOKENS(HdUsdccNprAovTokens, HDUSDCCNPR_AOV_TOKENS);

namespace {

// "npr:width", or for one kind of line "npr:outline:width".
TfToken StyleSetting(std::string const& kind, TfToken const& name)
{
    return TfToken("npr:" + (kind.empty() ? "" : kind + ":") + name.GetString());
}

// The active RenderSettings prim's data, or nothing.
HdContainerDataSourceHandle FindActivePrim(HdRenderIndex const& index)
{
    HdSceneIndexBaseRefPtr const scene = index.GetTerminalSceneIndex();
    SdfPath active;
    return HdUtils::HasActiveRenderSettingsPrim(scene, &active) ? scene->GetPrim(active).dataSource : nullptr;
}

// Finds the value that counts for a setting.
class SettingFinder
{
public:
    // `own` is what a prim says for itself, which wins over all settings.
    SettingFinder(HdRenderDelegate const& delegate, VtDictionary const& stageSettings,
                  VtDictionary const* own = nullptr)
        : _delegate(delegate), _stageSettings(stageSettings), _own(own)
    {
    }

    // Empty when nobody has set it, and it has no default.
    VtValue find(TfToken const& key) const
    {
        if (_own)
            if (const auto said = _own->find(key.GetString()); said != _own->end())
                return said->second;
        const VtValue host = _delegate.GetRenderSetting(key);
        if (_isChanged(key, host))
            return host;
        const auto own = _stageSettings.find(key.GetString());
        if (own != _stageSettings.end())
            return own->second;
        // An empty text stands for a setting that is left out: a host's UI has no other way.
        return _isEmptyText(host) ? VtValue() : host;
    }

    // Whether the host or the stage says something else than the default.
    bool isGiven(TfToken const& key) const
    {
        return _isChanged(key, _delegate.GetRenderSetting(key)) || _stageSettings.count(key.GetString()) > 0;
    }

    template <class T>
    T find(TfToken const& key, T const& fallback) const
    {
        const VtValue value = find(key);
        const VtValue cast = VtValue::Cast<T>(value);
        if (!value.IsEmpty() && cast.IsEmpty())
            TF_WARN("usdcc NPR: '%s' can't be a %s; it is ignored", key.GetText(), value.GetTypeName().c_str());
        return cast.GetWithDefault<T>(fallback);
    }

private:
    static bool _isEmptyText(VtValue const& value)
    {
        return value.IsHolding<std::string>() && value.UncheckedGet<std::string>().empty();
    }

    // Hydra gives the delegate all defaults as if the host had set them. So one that a host really
    // sets to the default can't be told from one it leaves alone.
    static bool _isChanged(TfToken const& key, VtValue const& host)
    {
        if (host.IsEmpty() || _isEmptyText(host))
            return false;
        static const HdRenderSettingDescriptorList descriptors = HdUsdccNprSettingDescriptors();
        for (HdRenderSettingDescriptor const& descriptor : descriptors)
            if (descriptor.key == key)
                return VtValue::CastToTypeOf(host, descriptor.defaultValue) != descriptor.defaultValue;
        return true;
    }

    HdRenderDelegate const& _delegate;
    VtDictionary const& _stageSettings;
    VtDictionary const* _own;
};

usdcc_npr::StyleEdits ReadStyle(SettingFinder const& settings, std::string const& kind)
{
    usdcc_npr::StyleEdits style =
        HdUsdccNprReadStyle([&](TfToken const& name) { return settings.find(StyleSetting(kind, name)); });
    // But for the line itself, a width of 0 stands for one that is left out.
    if (!kind.empty() && style.width && !(*style.width > 0.0f))
        style.width.reset();
    // One reference height goes for all the settings.
    if (!kind.empty())
        style.referenceHeight.reset();
    return style;
}

// A color as the settings of a host have it.
std::string ColorText(GfVec3f const& color)
{
    return TfStringPrintf("%g %g %g", color[0], color[1], color[2]);
}

// Leaves `number` alone if the setting is none.
void ReadNumber(SettingFinder const& finder, TfToken const& key, float low, float high, float* number)
{
    if (const float value = finder.find(key, *number); std::isfinite(value))
        *number = std::clamp(value, low, high);
}

// A place in the picture, or a text with its two numbers as a host has it.
std::optional<GfVec2f> ReadTwo(VtValue const& value)
{
    GfVec2f two(0.0f);
    if (value.IsHolding<std::string>())
    {
        std::string text = value.UncheckedGet<std::string>();
        if (text.empty())
            return std::nullopt;
        std::replace(text.begin(), text.end(), ',', ' ');
        std::istringstream numbers(text);
        std::string rest;
        if (!(numbers >> two[0] >> two[1]) || numbers >> rest)
        {
            TF_WARN("usdcc NPR: '%s' is not a place in the picture: how far across and up it is, from 0 to 1", text.c_str());
            return std::nullopt;
        }
    }
    else if (const VtValue cast = VtValue::Cast<GfVec2f>(value); !cast.IsEmpty())
        two = cast.UncheckedGet<GfVec2f>();
    else
        return std::nullopt;
    return std::isfinite(two[0]) && std::isfinite(two[1]) ? std::optional<GfVec2f>(two) : std::nullopt;
}

// The path of a file: a stage has an asset, and a host a text.
std::string ReadFile(VtValue const& value)
{
    if (value.IsHolding<SdfAssetPath>())
    {
        SdfAssetPath const& path = value.UncheckedGet<SdfAssetPath>();
        return path.GetResolvedPath().empty() ? path.GetAssetPath() : path.GetResolvedPath();
    }
    return value.GetWithDefault<std::string>();
}

void ReadColor(SettingFinder const& finder, TfToken const& key, GfVec3f* color)
{
    const std::optional<GfVec3f> value = HdUsdccNprReadColor(finder.find(key));
    if (value && std::isfinite((*value)[0]) && std::isfinite((*value)[1]) && std::isfinite((*value)[2]))
        for (int c = 0; c < 3; ++c)
            (*color)[c] = std::clamp((*value)[c], 0.0f, 1.0f);
}

void ReadPixelStyle(SettingFinder const& finder, usdcc_npr::PixelStyle* pixel)
{
    pixel->size = std::clamp(finder.find(HdUsdccNprSettingsTokens->stylePixelSize, pixel->size), 1, 64);
    pixel->colors = std::clamp(finder.find(HdUsdccNprSettingsTokens->stylePixelColors, pixel->colors), 2,
                               usdcc_npr::kMostPixelColors);
    ReadNumber(finder, HdUsdccNprSettingsTokens->stylePixelDither, 0.0f, 1.0f, &pixel->dither);
    ReadNumber(finder, HdUsdccNprSettingsTokens->stylePixelOutline, 0.0f, 1.0f, &pixel->outline);

    const std::pair<TfToken, usdcc_npr::PixelPalette> palettes[] = {
        {HdUsdccNprSettingsTokens->even, usdcc_npr::PixelPalette::kEven},
        {HdUsdccNprSettingsTokens->picture, usdcc_npr::PixelPalette::kPicture},
        {HdUsdccNprSettingsTokens->grays, usdcc_npr::PixelPalette::kGrays},
        {HdUsdccNprSettingsTokens->gameBoy, usdcc_npr::PixelPalette::kGameBoy},
        {HdUsdccNprSettingsTokens->pico8, usdcc_npr::PixelPalette::kPico8},
        {HdUsdccNprSettingsTokens->commodore64, usdcc_npr::PixelPalette::kCommodore64},
        {HdUsdccNprSettingsTokens->custom, usdcc_npr::PixelPalette::kCustom}};
    const TfToken name = finder.find(HdUsdccNprSettingsTokens->stylePixelPalette, HdUsdccNprSettingsTokens->even);
    const auto found =
        std::find_if(std::begin(palettes), std::end(palettes), [&](auto const& p) { return p.first == name; });
    if (found == std::end(palettes))
    {
        TF_WARN("usdcc NPR: no palette '%s'; using 'even'", name.GetText());
        return;
    }
    pixel->palette = found->second;
    if (pixel->palette != usdcc_npr::PixelPalette::kCustom)
        return;
    const std::string text = finder.find(HdUsdccNprSettingsTokens->stylePixelPaletteColors, std::string());
    if (const auto colors = usdcc_npr::parseHexColors(text); colors && !colors->empty())
        pixel->customColors = *colors;
    else
    {
        TF_WARN("usdcc NPR: '%s' is not a palette: colors such as #0f380f, with spaces between; using 'even'",
                text.c_str());
        pixel->palette = usdcc_npr::PixelPalette::kEven;
    }
}

void ReadHatchingStyle(SettingFinder const& finder, usdcc_npr::HatchingStyle* hatching)
{
    ReadNumber(finder, HdUsdccNprSettingsTokens->styleHatchingAngle, -360.0f, 360.0f, &hatching->angle);
    ReadNumber(finder, HdUsdccNprSettingsTokens->styleHatchingFlow, 0.0f, 1.0f, &hatching->flow);
    ReadNumber(finder, HdUsdccNprSettingsTokens->styleHatchingSpacing, 2.0f, 128.0f, &hatching->spacing);
    ReadNumber(finder, HdUsdccNprSettingsTokens->styleHatchingWidth, 0.1f, 128.0f, &hatching->width);
    ReadNumber(finder, HdUsdccNprSettingsTokens->styleHatchingTint, 0.0f, 1.0f, &hatching->tint);
    ReadNumber(finder, HdUsdccNprSettingsTokens->styleHatchingOutline, 0.0f, 1.0f, &hatching->outline);
    hatching->layers = std::clamp(finder.find(HdUsdccNprSettingsTokens->styleHatchingLayers, hatching->layers), 1, 4);
    ReadColor(finder, HdUsdccNprSettingsTokens->styleHatchingInkColor, &hatching->inkColor);
    ReadColor(finder, HdUsdccNprSettingsTokens->styleHatchingPaperColor, &hatching->paperColor);
}

void ReadFrameStyle(SettingFinder const& finder, usdcc_npr::FrameStyleSettings* style)
{
    usdcc_npr::FrameStyleSettings& fs = *style;
    const auto findToken = [&](TfToken const& key, TfToken const& fallback) {
        const VtValue v = finder.find(key);
        if (v.IsHolding<TfToken>())
            return v.UncheckedGet<TfToken>();
        if (v.IsHolding<std::string>())
            return TfToken(v.UncheckedGet<std::string>());
        return fallback;
    };
    const TfToken modeToken = findToken(HdUsdccNprSettingsTokens->styleMode, HdUsdccNprSettingsTokens->off);
    const std::pair<TfToken, usdcc_npr::FrameStyleMode> modes[] = {
        {HdUsdccNprSettingsTokens->off, usdcc_npr::FrameStyleMode::kOff},
        {HdUsdccNprSettingsTokens->watercolor, usdcc_npr::FrameStyleMode::kWatercolor},
        {HdUsdccNprSettingsTokens->painterly, usdcc_npr::FrameStyleMode::kPainterly},
        {HdUsdccNprSettingsTokens->comic, usdcc_npr::FrameStyleMode::kComic},
        {HdUsdccNprSettingsTokens->cel, usdcc_npr::FrameStyleMode::kCel},
        {HdUsdccNprSettingsTokens->ligneClaire, usdcc_npr::FrameStyleMode::kLigneClaire},
        {HdUsdccNprSettingsTokens->gouache, usdcc_npr::FrameStyleMode::kGouache},
        {HdUsdccNprSettingsTokens->oil, usdcc_npr::FrameStyleMode::kOil},
        {HdUsdccNprSettingsTokens->sumie, usdcc_npr::FrameStyleMode::kSumie},
        {HdUsdccNprSettingsTokens->hatching, usdcc_npr::FrameStyleMode::kHatching},
        {HdUsdccNprSettingsTokens->woodblock, usdcc_npr::FrameStyleMode::kWoodblock},
        {HdUsdccNprSettingsTokens->pastel, usdcc_npr::FrameStyleMode::kPastel},
        {HdUsdccNprSettingsTokens->pixel, usdcc_npr::FrameStyleMode::kPixel},
        {HdUsdccNprSettingsTokens->stylit, usdcc_npr::FrameStyleMode::kStylit},
    };
    const auto modeFound =
        std::find_if(std::begin(modes), std::end(modes), [&](auto const& m) { return m.first == modeToken; });
    if (modeFound != std::end(modes))
        fs.mode = modeFound->second;
    else
        TF_WARN("usdcc NPR: unknown npr:style:mode '%s'; using 'off'", modeToken.GetText());

    fs.baseSamples = std::clamp(finder.find(HdUsdccNprSettingsTokens->styleBaseSamples, fs.baseSamples), 1, 4096);
    fs.baseDenoise = finder.find(HdUsdccNprSettingsTokens->styleBaseDenoise, fs.baseDenoise);
    fs.lineMix = std::clamp(finder.find(HdUsdccNprSettingsTokens->styleLineMix, fs.lineMix), 0.0f, 1.0f);
    fs.seed = finder.find(HdUsdccNprSettingsTokens->styleSeed, fs.seed);
    fs.brushSize = std::clamp(finder.find(HdUsdccNprSettingsTokens->styleBrushSize, fs.brushSize), 1.0f, 32.0f);
    fs.granulation = std::clamp(finder.find(HdUsdccNprSettingsTokens->styleGranulation, fs.granulation), 0.0f, 1.0f);
    fs.edgeDarkening = std::clamp(finder.find(HdUsdccNprSettingsTokens->styleEdgeDarkening, fs.edgeDarkening), 0.0f, 1.0f);
    fs.wetness = std::clamp(finder.find(HdUsdccNprSettingsTokens->styleWetness, fs.wetness), 0.0f, 1.0f);
    fs.paperScale = std::clamp(finder.find(HdUsdccNprSettingsTokens->stylePaperScale, fs.paperScale), 0.5f, 64.0f);
    fs.lightSteps = std::clamp(finder.find(HdUsdccNprSettingsTokens->styleLightSteps, fs.lightSteps), 0, 16);
    fs.shadowCoolness =
        std::clamp(finder.find(HdUsdccNprSettingsTokens->styleShadowCoolness, fs.shadowCoolness), 0.0f, 1.0f);
    ReadNumber(finder, HdUsdccNprSettingsTokens->styleOverhang, 0.0f, 64.0f, &fs.overhang);

    const TfToken presetToken =
        findToken(HdUsdccNprSettingsTokens->styleExemplarPreset, HdUsdccNprSettingsTokens->oil_impasto);
    fs.stylitPreset = presetToken.GetString();
    fs.stylitExemplar = finder.find(HdUsdccNprSettingsTokens->styleExemplar, fs.stylitExemplar);
    fs.stylitGuide = finder.find(HdUsdccNprSettingsTokens->styleExemplarGuide, fs.stylitGuide);
    fs.stylitUniformity =
        std::clamp(finder.find(HdUsdccNprSettingsTokens->styleUniformity, fs.stylitUniformity), 0.0f, 2.0f);
    fs.stylitStyleWeight =
        std::clamp(finder.find(HdUsdccNprSettingsTokens->styleStyleWeight, fs.stylitStyleWeight), 0.0f, 2.0f);
    fs.stylitColorPreserve =
        std::clamp(finder.find(HdUsdccNprSettingsTokens->styleColorPreserve, fs.stylitColorPreserve), 0.0f, 1.0f);
    fs.stylitPatchScale =
        std::clamp(finder.find(HdUsdccNprSettingsTokens->stylePatchScale, fs.stylitPatchScale), 0.25f, 4.0f);
    ReadPixelStyle(finder, &fs.pixel);
    ReadHatchingStyle(finder, &fs.hatching);
}

// What the settings say about motion: all of it, or only what says when a mesh is asked where it was.
usdcc_npr::MotionSettings ReadMotion(SettingFinder const& finder, bool all)
{
    usdcc_npr::MotionSettings motion;
    if (const std::optional<usdcc_npr::MotionKind> kind =
            HdUsdccNprReadMotionKind(finder.find(HdUsdccNprSettingsTokens->motion)))
        motion.kind = *kind;
    const auto number = [&](TfToken const& key, float fallback, float low, float high) {
        const float value = finder.find(key, fallback);
        return std::isfinite(value) ? std::clamp(value, low, high) : fallback;
    };
    motion.length = number(HdUsdccNprSettingsTokens->motionLength, motion.length, 0.0f, 100.0f);
    motion.subframes = std::clamp(finder.find(HdUsdccNprSettingsTokens->motionSubframes, motion.subframes), 1, 16);
    if (!all)
        return motion;
    motion.count = std::clamp(finder.find(HdUsdccNprSettingsTokens->motionCount, motion.count), 1, 16);
    motion.threshold = number(HdUsdccNprSettingsTokens->motionThreshold, motion.threshold, 0.0f, 1e6f);
    motion.spacing = number(HdUsdccNprSettingsTokens->motionSpacing, motion.spacing, 0.5f, 1e5f);
    motion.spacingDisarray =
        number(HdUsdccNprSettingsTokens->motionSpacingDisarray, motion.spacingDisarray, 0.0f, 1.0f);
    motion.group = std::clamp(finder.find(HdUsdccNprSettingsTokens->motionGroup, motion.group), 1, 100);
    motion.groupSpacing = number(HdUsdccNprSettingsTokens->motionGroupSpacing, motion.groupSpacing, 0.0f, 1e3f);
    motion.lengthDisarray = number(HdUsdccNprSettingsTokens->motionLengthDisarray, motion.lengthDisarray, 0.0f, 1.0f);
    motion.offset = number(HdUsdccNprSettingsTokens->motionOffset, motion.offset, 0.0f, 1e5f);
    motion.widthDisarray = number(HdUsdccNprSettingsTokens->motionWidthDisarray, motion.widthDisarray, 0.0f, 1.0f);
    motion.replace = finder.find(HdUsdccNprSettingsTokens->motionReplace, motion.replace);
    motion.whole = finder.find(HdUsdccNprSettingsTokens->motionWhole, motion.whole);
    return motion;
}

// The kind of line that is in a mirror.
const std::string kReflection = "reflection";
// The kind of line that is behind something clear.
const std::string kThrough = "through";
// More mirrors than this take too long.
constexpr int kMostMirrors = 64;
// The color of usdcc_npr::Paper, as a text.
const std::string kPaperColor = "0.93 0.92 0.87";
// The same of Settings::paintFocus.
const std::string kPaintFocus = "0.5 0.5";

}  // namespace

HdRenderSettingDescriptorList HdUsdccNprSettingDescriptors()
{
    const usdcc_npr::Settings defaults;
    const usdcc_npr::LineStyle& line = defaults.styles.line;
    const std::string solid;
    // A text: OpenUSD's engine shows a host no settings of any other type but numbers and flags.
    const std::string black = "0 0 0";
    HdRenderSettingDescriptorList list = {
        {"Line Width", StyleSetting("", HdUsdccNprLineTokens->width), VtValue(line.width)},
        {"Reference Height (of the picture in which widths are pixels; 0: of any)",
         StyleSetting("", HdUsdccNprLineTokens->referenceHeight), VtValue(defaults.styles.referenceHeight)},
        {"Line Color (linear red, green, blue)", StyleSetting("", HdUsdccNprLineTokens->color), VtValue(black)},
        {"Line Opacity", StyleSetting("", HdUsdccNprLineTokens->opacity), VtValue(line.opacity)},
        {"Line Dashes", StyleSetting("", HdUsdccNprLineTokens->dashes), VtValue(solid)},
    };
    const std::pair<const char*, usdcc_npr::LineType> types[] = {
        {"Motion", usdcc_npr::kLineMotion},     {"Outline", usdcc_npr::kLineOutline},
        {"Crease", usdcc_npr::kLineCrease},     {"Border", usdcc_npr::kLineBorder},
        {"Authored", usdcc_npr::kLineAuthored}, {"Intersection", usdcc_npr::kLineIntersection}};
    for (const auto& [label, type] : types)
    {
        const std::string kind = usdcc_npr::lineTypeName(type);
        list.push_back(
            {std::string("Show ") + label + " Lines", StyleSetting(kind, HdUsdccNprLineTokens->show), VtValue(true)});
        list.push_back({std::string(label) + " Width (0: Line Width)", StyleSetting(kind, HdUsdccNprLineTokens->width),
                        VtValue(0.0f)});
    }
    list.push_back({"Show Hidden Lines", StyleSetting("hidden", HdUsdccNprLineTokens->show), VtValue(false)});
    list.push_back(
        {"Hidden Width (0: half the Line Width)", StyleSetting("hidden", HdUsdccNprLineTokens->width), VtValue(0.0f)});
    list.push_back({"Show Lines in Mirrors", StyleSetting(kReflection, HdUsdccNprLineTokens->show), VtValue(false)});
    list.push_back(
        {"Width in Mirrors (0: as outside)", StyleSetting(kReflection, HdUsdccNprLineTokens->width), VtValue(0.0f)});
    list.push_back({"Opacity in Mirrors", StyleSetting(kReflection, HdUsdccNprLineTokens->opacity), VtValue(0.5f)});
    list.push_back({"Most Mirrors", HdUsdccNprSettingsTokens->mirrors, VtValue(defaults.mirrors)});
    list.push_back(
        {"Show Lines behind Clear Surfaces", StyleSetting(kThrough, HdUsdccNprLineTokens->show), VtValue(false)});
    list.push_back({"Width behind Clear Surfaces (0: as outside)", StyleSetting(kThrough, HdUsdccNprLineTokens->width),
                    VtValue(0.0f)});
    list.push_back({"Fade behind Clear Surfaces (0: not at all, 1: by what they hold back)",
                    HdUsdccNprSettingsTokens->throughFade, VtValue(defaults.styles.throughFade)});
    list.push_back({"Light on Marks (direction towards it; empty: from the upper left)",
                    HdUsdccNprSettingsTokens->marksLight, VtValue(solid)});
    list.push_back({"Paper Grain (pixels at the reference height)", HdUsdccNprSettingsTokens->grainSize,
                    VtValue(defaults.styles.paper.grain)});
    list.push_back({"Grain Stays On (paper, line)", HdUsdccNprSettingsTokens->grainAnchor,
                    VtValue(HdUsdccNprSettingsTokens->paper)});
    list.push_back({"Paper (plain, coldPressed, rough, laid, canvas)", HdUsdccNprSettingsTokens->paperKind,
                    VtValue(HdUsdccNprSettingsTokens->plain)});
    list.push_back({"Show Paper", HdUsdccNprSettingsTokens->paperShow, VtValue(defaults.styles.paper.show)});
    list.push_back(
        {"Paper Color (linear red, green, blue)", HdUsdccNprSettingsTokens->paperColor, VtValue(kPaperColor)});
    list.push_back({"Crease Angle", HdUsdccNprSettingsTokens->creaseAngle, VtValue(defaults.creaseAngle)});
    list.push_back({"Shortest Outline (pixels at the reference height; 0: all are drawn)",
                    HdUsdccNprSettingsTokens->outlineMinLength, VtValue(defaults.outlineMinLength)});
    list.push_back({"Curve Tolerance (pixels of the picture)", HdUsdccNprSettingsTokens->curveTolerance,
                    VtValue(defaults.curveTolerance)});
    list.push_back({"Round Coarse Meshes (svg, always, never)", HdUsdccNprSettingsTokens->roundMeshes,
                    VtValue(HdUsdccNprSettingsTokens->svg)});
    list.push_back({"Hide Occluded Lines", HdUsdccNprSettingsTokens->hideOccluded, VtValue(defaults.hideOccluded)});
    list.push_back({"Visibility (rounding, clip)", HdUsdccNprSettingsTokens->visibility,
                    VtValue(HdUsdccNprSettingsTokens->rounding)});
    list.push_back({"Depth of Field (as the camera's f-stop and focus distance)",
                    HdUsdccNprSettingsTokens->depthOfField, VtValue(defaults.depthOfField)});
    list.push_back({"Preview (faster: coarser curves, no depth of field)", HdUsdccNprSettingsTokens->preview,
                    VtValue(defaults.preview)});
    list.push_back({"Preview Curve Tolerance (pixels of the picture)", HdUsdccNprSettingsTokens->previewTolerance,
                    VtValue(defaults.previewTolerance)});
    list.push_back({"Rough Paint First (if a picture takes more milliseconds)", HdUsdccNprSettingsTokens->roughAfter,
                    VtValue(defaults.roughAfter)});
    list.push_back({"Left Unfinished (part of the picture without paint)", HdUsdccNprSettingsTokens->paintUnfinished,
                    VtValue(defaults.unfinished)});
    list.push_back({"Finished Around (across and up, from 0 to 1)", HdUsdccNprSettingsTokens->paintFocus, VtValue(kPaintFocus)});
    list.push_back({"Painted Frame (image file)", HdUsdccNprSettingsTokens->paintOverImage, VtValue(std::string())});
    list.push_back({"Key of the Painted Frame (file)", HdUsdccNprSettingsTokens->paintOverKey, VtValue(std::string())});
    list.push_back({"File for the Key of a Frame to Paint Over", HdUsdccNprSettingsTokens->paintOverWriteKey,
                    VtValue(std::string())});
    // On, unlike in the core: a host's viewport is where someone clicks.
    list.push_back({"Pick Surfaces (in a viewport: ids and depth between the lines too)",
                    HdUsdccNprSettingsTokens->pickSurfaces, VtValue(true)});
    const usdcc_npr::MotionSettings& motion = defaults.motion;
    list.push_back(
        {"Motion (none, lines, multiples)", HdUsdccNprSettingsTokens->motion, VtValue(HdUsdccNprLineTokens->none)});
    list.push_back({"Motion Length (frames)", HdUsdccNprSettingsTokens->motionLength, VtValue(motion.length)});
    list.push_back({"Motion Subframes", HdUsdccNprSettingsTokens->motionSubframes, VtValue(motion.subframes)});
    list.push_back({"Motion Threshold (pixels a frame, at the reference height)",
                    HdUsdccNprSettingsTokens->motionThreshold, VtValue(motion.threshold)});
    list.push_back({"Motion Line Spacing (pixels at the reference height)", HdUsdccNprSettingsTokens->motionSpacing,
                    VtValue(motion.spacing)});
    list.push_back(
        {"Motion Lines Replace the Rear Outline", HdUsdccNprSettingsTokens->motionReplace, VtValue(motion.replace)});
    list.push_back({"Motion of Whole Figures", HdUsdccNprSettingsTokens->motionWhole, VtValue(motion.whole)});
    list.push_back({"Multiples", HdUsdccNprSettingsTokens->motionCount, VtValue(motion.count)});
    list.push_back({"SVG Files Have Cuts Alone", HdUsdccNprSettingsTokens->svgCuts, VtValue(defaults.svgCuts)});
    list.push_back({"File for Write SVG", HdUsdccNprSettingsTokens->svgFile, VtValue(std::string())});

    // Full-frame stylization (opt-in; powered by usdcc Render / hdUcr at runtime).
    const usdcc_npr::FrameStyleSettings& fs = defaults.frameStyle;
    list.push_back(
        {"Frame Style Mode (off, watercolor, painterly, comic, cel, ligneClaire, gouache, oil, sumie, hatching, "
         "woodblock, pastel, pixel, stylit)",
         HdUsdccNprSettingsTokens->styleMode, VtValue(HdUsdccNprSettingsTokens->off)});
    list.push_back({"Style Base Samples (hdUcr)", HdUsdccNprSettingsTokens->styleBaseSamples, VtValue(fs.baseSamples)});
    list.push_back({"Style Base Denoise (hdUcr OIDN)", HdUsdccNprSettingsTokens->styleBaseDenoise,
                    VtValue(fs.baseDenoise)});
    list.push_back({"Style Line Overlay Mix", HdUsdccNprSettingsTokens->styleLineMix, VtValue(fs.lineMix)});
    list.push_back({"Style Seed", HdUsdccNprSettingsTokens->styleSeed, VtValue(fs.seed)});
    list.push_back({"Style Brush Size (pixels)", HdUsdccNprSettingsTokens->styleBrushSize, VtValue(fs.brushSize)});
    list.push_back({"Style Paper Granulation", HdUsdccNprSettingsTokens->styleGranulation, VtValue(fs.granulation)});
    list.push_back({"Style Edge Darkening", HdUsdccNprSettingsTokens->styleEdgeDarkening, VtValue(fs.edgeDarkening)});
    list.push_back({"Style Wetness (bleed)", HdUsdccNprSettingsTokens->styleWetness, VtValue(fs.wetness)});
    list.push_back({"Style Paper Scale (pixels)", HdUsdccNprSettingsTokens->stylePaperScale, VtValue(fs.paperScale)});
    list.push_back({"Style Light Steps (0=smooth)", HdUsdccNprSettingsTokens->styleLightSteps,
                    VtValue(fs.lightSteps)});
    list.push_back({"Style Shadow Coolness", HdUsdccNprSettingsTokens->styleShadowCoolness,
                    VtValue(fs.shadowCoolness)});
    list.push_back({"Style Overhang of Objects", HdUsdccNprSettingsTokens->styleOverhang, VtValue(fs.overhang)});
    list.push_back({"StyLit Exemplar Preset (oil_impasto, watercolor_wash, colored_pencil, arcane_gouache, "
                    "charcoal_sketch, gold_lacquer, custom)",
                    HdUsdccNprSettingsTokens->styleExemplarPreset, VtValue(HdUsdccNprSettingsTokens->oil_impasto)});
    list.push_back({"StyLit Custom Exemplar Image (PNG/JPG)", HdUsdccNprSettingsTokens->styleExemplar,
                    VtValue(fs.stylitExemplar)});
    list.push_back({"StyLit Custom Guide Image (optional PNG/JPG)", HdUsdccNprSettingsTokens->styleExemplarGuide,
                    VtValue(fs.stylitGuide)});
    list.push_back({"StyLit Uniformity (anti-repetition)", HdUsdccNprSettingsTokens->styleUniformity,
                    VtValue(fs.stylitUniformity)});
    list.push_back({"StyLit Style Coherence Weight", HdUsdccNprSettingsTokens->styleStyleWeight,
                    VtValue(fs.stylitStyleWeight)});
    list.push_back({"StyLit Scene Color Preservation", HdUsdccNprSettingsTokens->styleColorPreserve,
                    VtValue(fs.stylitColorPreserve)});
    list.push_back({"StyLit Brush / Patch Scale", HdUsdccNprSettingsTokens->stylePatchScale,
                    VtValue(fs.stylitPatchScale)});
    const usdcc_npr::PixelStyle& pixel = fs.pixel;
    list.push_back({"Pixel Size (pixels)", HdUsdccNprSettingsTokens->stylePixelSize, VtValue(pixel.size)});
    list.push_back({"Pixel Palette (even, picture, grays, gameBoy, pico8, commodore64, custom)",
                    HdUsdccNprSettingsTokens->stylePixelPalette, VtValue(HdUsdccNprSettingsTokens->even)});
    list.push_back({"Pixel Colors", HdUsdccNprSettingsTokens->stylePixelColors, VtValue(pixel.colors)});
    list.push_back({"Pixel Custom Palette (such as #0f380f #9bbc0f)", HdUsdccNprSettingsTokens->stylePixelPaletteColors,
                    VtValue(std::string())});
    list.push_back({"Pixel Dithering", HdUsdccNprSettingsTokens->stylePixelDither, VtValue(pixel.dither)});
    list.push_back({"Pixel Outline", HdUsdccNprSettingsTokens->stylePixelOutline, VtValue(pixel.outline)});
    const usdcc_npr::HatchingStyle& hatching = fs.hatching;
    list.push_back({"Hatching Angle (degrees)", HdUsdccNprSettingsTokens->styleHatchingAngle, VtValue(hatching.angle)});
    list.push_back({"Hatching Follows Surfaces", HdUsdccNprSettingsTokens->styleHatchingFlow, VtValue(hatching.flow)});
    list.push_back(
        {"Hatching Spacing (pixels)", HdUsdccNprSettingsTokens->styleHatchingSpacing, VtValue(hatching.spacing)});
    list.push_back({"Hatching Width (pixels)", HdUsdccNprSettingsTokens->styleHatchingWidth, VtValue(hatching.width)});
    list.push_back({"Hatching Layers", HdUsdccNprSettingsTokens->styleHatchingLayers, VtValue(hatching.layers)});
    list.push_back({"Hatching Tint", HdUsdccNprSettingsTokens->styleHatchingTint, VtValue(hatching.tint)});
    list.push_back({"Hatching Outline", HdUsdccNprSettingsTokens->styleHatchingOutline, VtValue(hatching.outline)});
    list.push_back({"Hatching Ink Color (linear red, green, blue)", HdUsdccNprSettingsTokens->styleHatchingInkColor,
                    VtValue(ColorText(hatching.inkColor))});
    list.push_back({"Hatching Paper Color (linear red, green, blue)",
                    HdUsdccNprSettingsTokens->styleHatchingPaperColor, VtValue(ColorText(hatching.paperColor))});
    return list;
}

HdRenderSettingsSchema HdUsdccNprFindRenderSettings(HdRenderIndex const& index)
{
    HdContainerDataSourceHandle const prim = FindActivePrim(index);
    return prim ? HdRenderSettingsSchema::GetFromParent(prim) : HdRenderSettingsSchema(nullptr);
}

VtDictionary HdUsdccNprReadStageSettings(HdRenderIndex const& index)
{
    VtDictionary settings;
    HdContainerDataSourceHandle const prim = FindActivePrim(index);
    // The delegate's own adapter puts them there. Hydra has them too, but says 0 for one without a value.
    auto const all = prim ? HdContainerDataSource::Cast(prim->Get(HdUsdccNprLineTokens->npr)) : nullptr;
    if (!all)
        return settings;
    for (TfToken const& name : all->GetNames())
        if (auto const source = HdSampledDataSource::Cast(all->Get(name)))
            settings["npr:" + name.GetString()] = source->GetValue(0.0f);
    return settings;
}

usdcc_npr::Lens HdUsdccNprReadLens(HdCamera const* camera, HdRenderIndex const& index)
{
    // UsdGeomCamera: an f-stop of 0 is no defocusing. Of the lengths, Hydra has all in the scene's unit.
    const auto isSet = [](float value) { return std::isfinite(value) && value > 0.0f; };
    if (!camera || camera->GetProjection() != HdCamera::Perspective || !isSet(camera->GetFStop()) ||
        !isSet(camera->GetFocusDistance()) || !isSet(camera->GetFocalLength()))
        return {};
    if (HdRenderSettingsSchema const settings = HdUsdccNprFindRenderSettings(index))
        if (auto const disabled = settings.GetDisableDepthOfField(); disabled && disabled->GetTypedValue(0.0f))
            return {};
    return {0.5 * double(camera->GetFocalLength()) / double(camera->GetFStop()), double(camera->GetFocusDistance())};
}

usdcc_npr::Settings HdUsdccNprReadSettings(HdRenderDelegate const& delegate, VtDictionary const& stageSettings)
{
    const SettingFinder finder(delegate, stageSettings);
    usdcc_npr::Settings settings;
    const usdcc_npr::StyleEdits line = ReadStyle(finder, "");
    line.apply(&settings.styles.line);
    if (line.referenceHeight)
        settings.styles.referenceHeight = *line.referenceHeight;
    for (int t = 0; t < usdcc_npr::kLineTypeCount; ++t)
        settings.styles.types[size_t(t)] = ReadStyle(finder, usdcc_npr::lineTypeName(usdcc_npr::LineType(t)));
    settings.styles.hidden = ReadStyle(finder, "hidden");
    settings.styles.under = ReadStyle(finder, "under");
    settings.styles.reflection = ReadStyle(finder, kReflection);
    // The default is for a line over a picture only.
    if (!finder.isGiven(StyleSetting(kReflection, HdUsdccNprLineTokens->opacity)))
        settings.styles.reflection.opacity.reset();
    settings.mirrors = std::clamp(finder.find(HdUsdccNprSettingsTokens->mirrors, settings.mirrors), 0, kMostMirrors);
    settings.styles.through = ReadStyle(finder, kThrough);
    if (const float fade = finder.find(HdUsdccNprSettingsTokens->throughFade, settings.styles.throughFade);
        std::isfinite(fade))
        settings.styles.throughFade = std::clamp(fade, 0.0f, 1.0f);
    if (const std::optional<GfVec3f> light =
            HdUsdccNprReadThree(finder.find(HdUsdccNprSettingsTokens->marksLight), "a direction: x, y and z");
        light && std::isfinite(light->GetLength()) && light->GetLength() > 0.0f)
        settings.markLight = GfVec3d(*light);
    usdcc_npr::Paper& paper = settings.styles.paper;
    const float grain = finder.find(HdUsdccNprSettingsTokens->grainSize, paper.grain);
    if (std::isfinite(grain))
        paper.grain = std::clamp(grain, 0.1f, 100.0f);
    paper.seed = finder.find(HdUsdccNprSettingsTokens->grainSeed, paper.seed);
    const TfToken anchor = finder.find(HdUsdccNprSettingsTokens->grainAnchor, HdUsdccNprSettingsTokens->paper);
    paper.isOnLines = anchor == HdUsdccNprSettingsTokens->line;
    if (!paper.isOnLines && anchor != HdUsdccNprSettingsTokens->paper)
        TF_WARN("usdcc NPR: grain can't stay on '%s'; using 'paper'", anchor.GetText());
    const TfToken kind = finder.find(HdUsdccNprSettingsTokens->paperKind, HdUsdccNprSettingsTokens->plain);
    const std::pair<TfToken, usdcc_npr::PaperKind> kinds[] = {
        {HdUsdccNprSettingsTokens->plain, usdcc_npr::PaperKind::kPlain},
        {HdUsdccNprSettingsTokens->coldPressed, usdcc_npr::PaperKind::kColdPressed},
        {HdUsdccNprSettingsTokens->rough, usdcc_npr::PaperKind::kRough},
        {HdUsdccNprSettingsTokens->laid, usdcc_npr::PaperKind::kLaid},
        {HdUsdccNprSettingsTokens->canvas, usdcc_npr::PaperKind::kCanvas}};
    const auto found =
        std::find_if(std::begin(kinds), std::end(kinds), [&](auto const& k) { return k.first == kind; });
    if (found != std::end(kinds))
        paper.kind = found->second;
    else
        TF_WARN("usdcc NPR: no paper '%s'; using 'plain'", kind.GetText());
    paper.show = finder.find(HdUsdccNprSettingsTokens->paperShow, paper.show);
    if (const std::optional<GfVec3f> color = HdUsdccNprReadColor(finder.find(HdUsdccNprSettingsTokens->paperColor)))
        if (std::isfinite((*color)[0]) && std::isfinite((*color)[1]) && std::isfinite((*color)[2]))
            paper.color = GfVec3f(std::clamp((*color)[0], 0.0f, 1.0f), std::clamp((*color)[1], 0.0f, 1.0f),
                                  std::clamp((*color)[2], 0.0f, 1.0f));
    settings.creaseAngle =
        std::clamp(finder.find(HdUsdccNprSettingsTokens->creaseAngle, settings.creaseAngle), 0.0f, 180.0f);
    ReadNumber(finder, HdUsdccNprSettingsTokens->outlineMinLength, 0.0f, 1e5f, &settings.outlineMinLength);
    // Finer than this is not to be seen, and takes a long time.
    settings.curveTolerance =
        std::max(finder.find(HdUsdccNprSettingsTokens->curveTolerance, settings.curveTolerance), 0.001f);
    const TfToken round = finder.find(HdUsdccNprSettingsTokens->roundMeshes, HdUsdccNprSettingsTokens->svg);
    if (round == HdUsdccNprSettingsTokens->always)
        settings.roundMeshes = usdcc_npr::RoundMeshes::kAlways;
    else if (round == HdUsdccNprSettingsTokens->never)
        settings.roundMeshes = usdcc_npr::RoundMeshes::kNever;
    else if (round != HdUsdccNprSettingsTokens->svg)
        TF_WARN("usdcc NPR: no way '%s' to round meshes; using 'svg'", round.GetText());
    settings.hideOccluded = finder.find(HdUsdccNprSettingsTokens->hideOccluded, settings.hideOccluded);
    settings.depthOfField = finder.find(HdUsdccNprSettingsTokens->depthOfField, settings.depthOfField);
    settings.preview = finder.find(HdUsdccNprSettingsTokens->preview, settings.preview);
    settings.previewTolerance =
        std::max(finder.find(HdUsdccNprSettingsTokens->previewTolerance, settings.previewTolerance), 0.001f);
    settings.svgCuts = finder.find(HdUsdccNprSettingsTokens->svgCuts, settings.svgCuts);
    settings.roughAfter = finder.find(HdUsdccNprSettingsTokens->roughAfter, settings.roughAfter);
    ReadNumber(finder, HdUsdccNprSettingsTokens->paintUnfinished, 0.0f, 1.0f, &settings.unfinished);
    if (const std::optional<GfVec2f> focus = ReadTwo(finder.find(HdUsdccNprSettingsTokens->paintFocus)))
        settings.paintFocus = *focus;
    settings.paintedImage = ReadFile(finder.find(HdUsdccNprSettingsTokens->paintOverImage));
    settings.paintedKey = ReadFile(finder.find(HdUsdccNprSettingsTokens->paintOverKey));
    settings.writePaintKey = ReadFile(finder.find(HdUsdccNprSettingsTokens->paintOverWriteKey));
    settings.pickSurfaces = finder.find(HdUsdccNprSettingsTokens->pickSurfaces, true);
    const TfToken method = finder.find(HdUsdccNprSettingsTokens->visibility, HdUsdccNprSettingsTokens->rounding);
    if (method == HdUsdccNprSettingsTokens->clip)
        settings.visibility = usdcc_npr::Visibility::kClip;
    else if (method != HdUsdccNprSettingsTokens->rounding)
        TF_WARN("usdcc NPR: no visibility method '%s'; using 'rounding'", method.GetText());
    settings.motion = ReadMotion(finder, true);

    ReadFrameStyle(finder, &settings.frameStyle);
    // A host's display option, which it sets on every renderer: the base render has to be told it as well.
    settings.frameStyle.baseShowsDome =
        delegate.GetRenderSetting(HdRenderSettingsTokens->domeLightCameraVisibility).GetWithDefault<bool>(true);
    return settings;
}

usdcc_npr::FrameStyleSettings HdUsdccNprReadFrameStyle(HdRenderDelegate const& delegate,
                                                       VtDictionary const& stageSettings, VtDictionary const& own)
{
    usdcc_npr::FrameStyleSettings style;
    ReadFrameStyle(SettingFinder(delegate, stageSettings, &own), &style);
    return style;
}

usdcc_npr::MotionSettings HdUsdccNprReadMotionSampling(HdRenderDelegate const& delegate, HdRenderIndex const& index)
{
    VtDictionary stage;
    HdContainerDataSourceHandle const prim = FindActivePrim(index);
    if (auto const all = prim ? HdContainerDataSource::Cast(prim->Get(HdUsdccNprLineTokens->npr)) : nullptr)
        for (TfToken const& key : {HdUsdccNprSettingsTokens->motion, HdUsdccNprSettingsTokens->motionLength,
                                   HdUsdccNprSettingsTokens->motionSubframes})
            if (auto const source = HdSampledDataSource::Cast(all->Get(TfToken(key.GetString().substr(4)))))
                stage[key.GetString()] = source->GetValue(0.0f);
    return ReadMotion(SettingFinder(delegate, stage), false);
}

PXR_NAMESPACE_CLOSE_SCOPE
