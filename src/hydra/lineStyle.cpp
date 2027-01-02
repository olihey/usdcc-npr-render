#include "hydra/lineStyle.h"

#include "hydra/renderParam.h"

#include <pxr/base/tf/diagnostic.h>
#include <pxr/base/vt/array.h>
#include <pxr/imaging/hd/dataSource.h>
#include <pxr/imaging/hd/sceneDelegate.h>
#include <pxr/imaging/hd/sceneIndex.h>

#include <algorithm>
#include <cmath>
#include <locale>
#include <sstream>
#include <string>

PXR_NAMESPACE_OPEN_SCOPE

TF_DEFINE_PUBLIC_TOKENS(HdUsdccNprLineTokens, HDUSDCCNPR_LINE_TOKENS);
TF_DEFINE_PUBLIC_TOKENS(HdUsdccNprMarksTokens, HDUSDCCNPR_MARKS_TOKENS);
TF_DEFINE_PUBLIC_TOKENS(HdUsdccNprStrandsTokens, HDUSDCCNPR_STRANDS_TOKENS);
TF_DEFINE_PUBLIC_TOKENS(HdUsdccNprFurTokens, HDUSDCCNPR_FUR_TOKENS);

namespace {

// Pixels. More covers any picture, and still counts in whole numbers.
constexpr float kWidest = 1e5f;
// Pixels, of a picture's height.
constexpr float kHighest = 1e6f;
// Widths of a line.
constexpr float kLongest = 1e4f;
constexpr int kMostCopies = 16;
// The most voxels along a side of a volume that one may ask for: that is half a gigabyte.
constexpr int kMostResolution = 512;
constexpr size_t kMostTones = 32;
// The same for what is hot.
constexpr size_t kMostHeats = 16;
// Pixels by which the tones of smoke are blurred.
constexpr float kMostSmooth = 100.0f;
// Pixels at the reference height, of whatever repeats itself: marks, facets and lobes. More would need a picture around
// the picture that is as much larger.
constexpr float kLeastPattern = 2.0f, kMostPattern = 400.0f;
// Pixels by which lines move up for one of height.
constexpr float kMostBend = 4.0f;
// Of strokes over each other.
constexpr float kMostStrokes = 100.0f;
// Units of the scene.
constexpr float kFurthest = 1e30f;
// Of painted fur: how many strokes lie over a place at most, and how wide one is as a part of its length.
constexpr float kMostFurCover = 8.0f, kLeastFurWidth = 0.05f, kMostFurWidth = 2.0f;
// And how much its strokes differ at most, and how many times its size the skin is that a stroke has its shadow from.
constexpr float kMostFurVariety = 2.0f, kMostFurSoft = 8.0f;

HdContainerDataSourceHandle ReadContainer(HdRenderIndex const& index, SdfPath const& id, TfToken const& name)
{
    const HdSceneIndexBaseRefPtr scene = index.GetTerminalSceneIndex();
    if (!scene)
        return nullptr;
    HdContainerDataSourceHandle const prim = scene->GetPrim(id).dataSource;
    return prim ? HdContainerDataSource::Cast(prim->Get(name)) : nullptr;
}

template <class T>
std::optional<T> Read(VtValue const& value)
{
    const VtValue cast = VtValue::Cast<T>(value);
    return cast.IsHolding<T>() ? std::optional<T>(cast.UncheckedGet<T>()) : std::nullopt;
}

// Numbers with spaces, commas or brackets between them.
std::optional<std::vector<float>> ReadNumbers(std::string text)
{
    std::replace_if(text.begin(), text.end(), [](char c) { return c == ',' || c == '(' || c == ')'; }, ' ');
    std::istringstream stream(text);
    stream.imbue(std::locale::classic());
    std::vector<float> numbers;
    for (float number; stream >> number;)
        numbers.push_back(number);
    return stream.eof() ? std::make_optional(numbers) : std::nullopt;
}

std::optional<std::vector<float>> ReadDashes(VtValue const& value)
{
    if (value.IsHolding<VtFloatArray>())
    {
        const VtFloatArray& dashes = value.UncheckedGet<VtFloatArray>();
        return std::vector<float>(dashes.cbegin(), dashes.cend());
    }
    if (value.IsHolding<VtDoubleArray>())
    {
        const VtDoubleArray& dashes = value.UncheckedGet<VtDoubleArray>();
        return std::vector<float>(dashes.cbegin(), dashes.cend());
    }
    const std::optional<std::string> written = Read<std::string>(value);
    if (!written)
        return std::nullopt;
    std::optional<std::vector<float>> const dashes = ReadNumbers(*written);
    if (!dashes)
        TF_WARN("usdcc NPR: '%s' is not a list of dashes and gaps", written->c_str());
    return dashes;
}

std::optional<usdcc_npr::Medium> ReadMedium(VtValue const& value)
{
    const std::optional<TfToken> name = Read<TfToken>(value);
    if (!name || name->IsEmpty())
        return std::nullopt;
    if (*name == HdUsdccNprLineTokens->ink)
        return usdcc_npr::Medium::kInk;
    if (*name == HdUsdccNprLineTokens->pencil)
        return usdcc_npr::Medium::kPencil;
    if (*name == HdUsdccNprLineTokens->oil)
        return usdcc_npr::Medium::kOil;
    if (*name == HdUsdccNprLineTokens->watercolor)
        return usdcc_npr::Medium::kWatercolor;
    if (*name == HdUsdccNprLineTokens->pastel)
        return usdcc_npr::Medium::kPastel;
    if (*name == HdUsdccNprLineTokens->crayon)
        return usdcc_npr::Medium::kCrayon;
    if (*name == HdUsdccNprLineTokens->airbrush)
        return usdcc_npr::Medium::kAirbrush;
    TF_WARN("usdcc NPR: no medium '%s'; there are 'ink', 'pencil', 'pastel', 'crayon', 'oil', 'watercolor' and "
            "'airbrush'",
            name->GetText());
    return std::nullopt;
}

// One of some words, for what a prim says. Anything else is as if nobody had said anything, with a warning.
template <class T>
std::optional<T> ReadWord(SdfPath const& id, TfToken const& name, VtValue const& value,
                          std::vector<std::pair<TfToken, T>> const& words)
{
    const std::optional<TfToken> said = Read<TfToken>(value);
    if (!said || said->IsEmpty())
        return std::nullopt;
    std::string known;
    for (auto const& [word, meaning] : words)
    {
        if (*said == word)
            return meaning;
        known += (known.empty() ? "'" : ", '") + word.GetString() + "'";
    }
    TF_WARN("usdcc NPR: <%s> can't have '%s' as its npr:%s; there are %s", id.GetText(), said->GetText(),
            name.GetText(), known.c_str());
    return std::nullopt;
}

// A few colors. More than there may be are left out, and with one that is none nobody has said anything.
std::optional<std::vector<GfVec3f>> ReadColors(SdfPath const& id, TfToken const& name, VtValue const& value)
{
    const std::optional<VtVec3fArray> colors = Read<VtVec3fArray>(value);
    if (!colors)
        return std::nullopt;
    if (colors->size() > usdcc_npr::kMostMarkColors)
        TF_WARN("usdcc NPR: <%s> has %zu npr:%s, and the first %zu are used", id.GetText(), colors->size(), name.GetText(),
                usdcc_npr::kMostMarkColors);
    const auto last = colors->cbegin() + std::min(colors->size(), usdcc_npr::kMostMarkColors);
    if (std::all_of(colors->cbegin(), last, [](GfVec3f const& c) { return std::isfinite(c.GetLengthSq()); }))
        return std::vector<GfVec3f>(colors->cbegin(), last);
    TF_WARN("usdcc NPR: npr:%s of <%s> has something that is no color", name.GetText(), id.GetText());
    return std::nullopt;
}

usdcc_npr::MarkEdits ReadMarks(SdfPath const& id, std::function<VtValue(TfToken const&)> const& get)
{
    usdcc_npr::MarkEdits marks;
    const auto& tokens = *HdUsdccNprLineTokens;
    marks.marks = ReadWord<usdcc_npr::SurfaceMarks>(id, HdUsdccNprMarksTokens->marks, get(HdUsdccNprMarksTokens->marks),
                                                    {{tokens.none, usdcc_npr::SurfaceMarks::kNone},
                                                     {tokens.engraving, usdcc_npr::SurfaceMarks::kEngraving},
                                                     {tokens.hatching, usdcc_npr::SurfaceMarks::kHatching},
                                                     {tokens.dots, usdcc_npr::SurfaceMarks::kDots},
                                                     {HdUsdccNprMarksTokens->paint, usdcc_npr::SurfaceMarks::kPaint},
                                                     {HdUsdccNprMarksTokens->paper, usdcc_npr::SurfaceMarks::kPaper}});
    marks.isCrossed = ReadWord<bool>(id, HdUsdccNprMarksTokens->marksPattern, get(HdUsdccNprMarksTokens->marksPattern),
                                     {{tokens.plain, false}, {tokens.crossed, true}});
    marks.isOfLight =
        ReadWord<bool>(id, HdUsdccNprMarksTokens->marksTone, get(HdUsdccNprMarksTokens->marksTone), {{tokens.shadow, false}, {tokens.light, true}});
    if (const std::optional<float> spacing = Read<float>(get(HdUsdccNprMarksTokens->marksSpacing));
        spacing && std::isfinite(*spacing))
        marks.spacing = std::clamp(*spacing, kLeastPattern, kMostPattern);
    if (const std::optional<GfVec3f> axis = Read<GfVec3f>(get(HdUsdccNprMarksTokens->marksAxis)))
    {
        if (std::isfinite(axis->GetLength()) && axis->GetLength() > 0.0f)
            marks.axis = axis;
        else
            TF_WARN("usdcc NPR: npr:marks:axis of <%s> is no direction", id.GetText());
    }
    marks.along = ReadWord<usdcc_npr::MarksAlong>(
        id, HdUsdccNprMarksTokens->marksAlong, get(HdUsdccNprMarksTokens->marksAlong),
        {{HdUsdccNprMarksTokens->planes, usdcc_npr::MarksAlong::kPlanes},
         {HdUsdccNprMarksTokens->curvature, usdcc_npr::MarksAlong::kCurvature},
         {HdUsdccNprMarksTokens->across, usdcc_npr::MarksAlong::kAcross}});
    marks.shades = Read<bool>(get(HdUsdccNprMarksTokens->marksShades));
    if (const std::optional<float> material = Read<float>(get(HdUsdccNprMarksTokens->marksMaterial));
        material && std::isfinite(*material))
        marks.material = std::clamp(*material, 0.0f, 1.0f);
    if (const std::optional<float> fill = Read<float>(get(HdUsdccNprMarksTokens->marksFill)); fill && std::isfinite(*fill))
        marks.fill = std::clamp(*fill, 0.0f, 1.0f);
    if (const std::optional<float> detail = Read<float>(get(HdUsdccNprMarksTokens->marksDetail));
        detail && std::isfinite(*detail))
        marks.detail = std::clamp(*detail, 0.0f, 1.0f);
    if (const std::optional<float> gap = Read<float>(get(HdUsdccNprMarksTokens->marksGap)); gap && std::isfinite(*gap))
        marks.gap = std::clamp(*gap, 0.0f, usdcc_npr::kMostMarkGap);
    if (const std::optional<int> sheets = Read<int>(get(HdUsdccNprMarksTokens->marksSheets)))
        marks.sheets = std::clamp(*sheets, 1, int(usdcc_npr::kMostMarkColors));
    if (const std::optional<float> shadow = Read<float>(get(HdUsdccNprMarksTokens->marksShadow));
        shadow && std::isfinite(*shadow))
        marks.shadow = std::clamp(*shadow, 0.0f, usdcc_npr::kMostPaperShadow);
    if (const std::optional<float> curl = Read<float>(get(HdUsdccNprMarksTokens->marksCurl)); curl && std::isfinite(*curl))
        marks.curl = std::clamp(*curl, 0.0f, 1.0f);
    marks.colors = ReadColors(id, HdUsdccNprMarksTokens->marksColors, get(HdUsdccNprMarksTokens->marksColors));
    marks.pigments = ReadColors(id, HdUsdccNprMarksTokens->marksPigments, get(HdUsdccNprMarksTokens->marksPigments));
    marks.brush = ReadWord<usdcc_npr::PaintBrush>(id, HdUsdccNprMarksTokens->marksBrush, get(HdUsdccNprMarksTokens->marksBrush),
                                                  {{HdUsdccNprMarksTokens->strokes, usdcc_npr::PaintBrush::kStrokes},
                                                   {HdUsdccNprMarksTokens->touches, usdcc_npr::PaintBrush::kTouches},
                                                   {HdUsdccNprMarksTokens->knife, usdcc_npr::PaintBrush::kKnife}});
    if (const std::optional<float> variety = Read<float>(get(HdUsdccNprMarksTokens->marksVariety));
        variety && std::isfinite(*variety))
        marks.variety = std::clamp(*variety, 0.0f, usdcc_npr::kMostMarkVariety);
    return marks;
}

usdcc_npr::FurEdits ReadFur(SdfPath const& id, std::function<VtValue(TfToken const&)> const& get)
{
    usdcc_npr::FurEdits fur;
    const auto& tokens = *HdUsdccNprFurTokens;
    fur.fur = ReadWord<usdcc_npr::SurfaceFur>(id, tokens.fur, get(tokens.fur),
                                              {{HdUsdccNprLineTokens->none, usdcc_npr::SurfaceFur::kNone},
                                               {tokens.tufts, usdcc_npr::SurfaceFur::kTufts},
                                               {HdUsdccNprMarksTokens->paint, usdcc_npr::SurfaceFur::kPaint}});
    const auto number = [&](TfToken const& name, float least, float most) -> std::optional<float> {
        const std::optional<float> said = Read<float>(get(name));
        return said && std::isfinite(*said) ? std::optional<float>(std::clamp(*said, least, most)) : std::nullopt;
    };
    fur.length = number(tokens.furLength, 0.0f, kFurthest);
    fur.lift = number(tokens.furLift, 0.0f, 1.0f);
    fur.spacing = number(tokens.furSpacing, kLeastPattern, kMostPattern);
    fur.shadow = number(tokens.furShadow, 0.0f, 4.0f);
    fur.hasSkin = Read<bool>(get(tokens.furSkin));
    fur.cover = number(tokens.furCover, 0.0f, kMostFurCover);
    fur.width = number(tokens.furWidth, kLeastFurWidth, kMostFurWidth);
    fur.widest = number(tokens.furWidest, 0.0f, kFurthest);
    fur.variety = number(tokens.furVariety, 0.0f, kMostFurVariety);
    fur.shade = number(tokens.furShade, 0.0f, 1.0f);
    fur.soft = number(tokens.furShadeSoft, 0.0f, kMostFurSoft);
    fur.overlap = number(tokens.furOverlap, 0.0f, 1.0f);
    if (const std::optional<GfVec3f> direction = Read<GfVec3f>(get(tokens.furDirection)))
    {
        if (std::isfinite(direction->GetLength()) && direction->GetLength() > 0.0f)
            fur.direction = direction;
        else
            TF_WARN("usdcc NPR: npr:fur:direction of <%s> is no direction", id.GetText());
    }
    return fur;
}

}  // namespace

std::optional<GfVec3f> HdUsdccNprReadColor(VtValue const& value)
{
    return HdUsdccNprReadThree(value, "a color: red, green and blue from 0 to 1");
}

std::optional<GfVec3f> HdUsdccNprReadThree(VtValue const& value, const char* what)
{
    if (!value.IsHolding<std::string>())
        return Read<GfVec3f>(value);
    std::string const& text = value.UncheckedGet<std::string>();
    std::optional<std::vector<float>> const numbers = ReadNumbers(text);
    if (numbers && numbers->size() == 3)
        return GfVec3f(numbers->data());
    if (!numbers || !numbers->empty())
        TF_WARN("usdcc NPR: '%s' is not %s", text.c_str(), what);
    return std::nullopt;
}

usdcc_npr::StyleEdits HdUsdccNprReadStyle(std::function<VtValue(TfToken const&)> const& get)
{
    usdcc_npr::StyleEdits style;
    style.show = Read<bool>(get(HdUsdccNprLineTokens->show));
    style.width = Read<float>(get(HdUsdccNprLineTokens->width));
    if (style.width)
        style.width = std::min(*style.width, kWidest);
    style.color = HdUsdccNprReadColor(get(HdUsdccNprLineTokens->color));
    style.opacity = Read<float>(get(HdUsdccNprLineTokens->opacity));
    if (style.opacity)
        style.opacity = std::clamp(*style.opacity, 0.0f, 1.0f);
    style.dashes = ReadDashes(get(HdUsdccNprLineTokens->dashes));

    // Nothing useful is outside the limits, and some of it would take very long.
    const auto number = [&](TfToken const& name, float low, float high) {
        std::optional<float> const value = Read<float>(get(name));
        return value && std::isfinite(*value) ? std::make_optional(std::clamp(*value, low, high)) : std::nullopt;
    };
    style.referenceHeight = number(HdUsdccNprLineTokens->referenceHeight, 0.0f, kHighest);
    style.taper = number(HdUsdccNprLineTokens->taper, 0.0f, kLongest);
    style.tip = number(HdUsdccNprLineTokens->tip, 0.0f, 1.0f);
    style.gap = number(HdUsdccNprLineTokens->gap, 0.0f, kLongest);
    style.extend = number(HdUsdccNprLineTokens->extend, -kLongest, kLongest);
    style.breakAngle = number(HdUsdccNprLineTokens->breakAngle, 1.0f, 180.0f);
    style.pressure = number(HdUsdccNprLineTokens->pressure, 0.0f, 1.0f);
    style.wobble = number(HdUsdccNprLineTokens->wobble, 0.0f, kLongest);
    style.wobbleLength = number(HdUsdccNprLineTokens->wobbleLength, 1.0f, kLongest);
    style.nibAngle = number(HdUsdccNprLineTokens->nibAngle, -360.0f, 360.0f);
    style.nibContrast = number(HdUsdccNprLineTokens->nibContrast, 0.0f, 1.0f);
    style.distanceWeight = number(HdUsdccNprLineTokens->distanceWeight, 0.0f, 1.0f);
    style.fullDistance = number(HdUsdccNprLineTokens->fullDistance, 0.0f, kFurthest);
    style.shapeWeight = number(HdUsdccNprLineTokens->shapeWeight, -1.0f, 1.0f);
    style.copies = Read<int>(get(HdUsdccNprLineTokens->copies));
    if (style.copies)
        style.copies = std::clamp(*style.copies, 1, kMostCopies);
    style.seed = Read<int>(get(HdUsdccNprLineTokens->seed));
    style.order = Read<int>(get(HdUsdccNprLineTokens->order));
    style.flatEnds = Read<bool>(get(HdUsdccNprLineTokens->flatEnds));
    style.buildup = Read<bool>(get(HdUsdccNprLineTokens->buildup));
    style.medium = ReadMedium(get(HdUsdccNprLineTokens->medium));
    style.touch = number(HdUsdccNprLineTokens->touch, 0.0f, 1.0f);
    style.darkness = number(HdUsdccNprLineTokens->darkness, 0.0f, 1.0f);
    style.smudge = number(HdUsdccNprLineTokens->smudge, 0.0f, 1.0f);
    style.smudgeLength = number(HdUsdccNprLineTokens->smudgeLength, 0.0f, 20.0f);
    style.load = number(HdUsdccNprLineTokens->load, 0.0f, 4.0f);
    style.runOut = number(HdUsdccNprLineTokens->runOut, 0.0f, 1.0f);
    style.bristles = number(HdUsdccNprLineTokens->bristles, 0.0f, 1.0f);
    style.relief = number(HdUsdccNprLineTokens->relief, 0.0f, 4.0f);
    style.gloss = number(HdUsdccNprLineTokens->gloss, 0.0f, 1.0f);
    style.mix = number(HdUsdccNprLineTokens->mix, 0.0f, 1.0f);
    style.granulation = number(HdUsdccNprLineTokens->granulation, 0.0f, 1.0f);
    style.softness = number(HdUsdccNprLineTokens->softness, 0.0f, 1.0f);
    style.speckle = number(HdUsdccNprLineTokens->speckle, 0.0f, 1.0f);
    style.bleed = number(HdUsdccNprLineTokens->bleed, 0.0f, 4.0f);
    style.wetInWet = Read<bool>(get(HdUsdccNprLineTokens->wetInWet));
    style.mixColor = HdUsdccNprReadColor(get(HdUsdccNprLineTokens->mixColor));
    // Paint is mixed from it, and what is no color would spread.
    if (style.mixColor)
    {
        GfVec3f& c = *style.mixColor;
        if (std::isfinite(c[0]) && std::isfinite(c[1]) && std::isfinite(c[2]))
            c = GfVec3f(std::clamp(c[0], 0.0f, 1.0f), std::clamp(c[1], 0.0f, 1.0f), std::clamp(c[2], 0.0f, 1.0f));
        else
            style.mixColor.reset();
    }
    return style;
}

usdcc_npr::StyleBinding HdUsdccNprReadBinding(HdRenderIndex const& index, SdfPath const& id)
{
    usdcc_npr::StyleBinding binding;
    HdContainerDataSourceHandle const container = ReadContainer(index, id, HdUsdccNprLineTokens->lineBinding);
    if (!container)
        return binding;
    const auto read = [&](TfToken const& name) {
        auto const source = HdTypedSampledDataSource<VtArray<SdfPath>>::Cast(container->Get(name));
        const VtArray<SdfPath> targets = source ? source->GetTypedValue(0.0f) : VtArray<SdfPath>();
        // A relationship without a target asks for no style.
        return !source ? SdfPath() : targets.empty() ? SdfPath::AbsoluteRootPath() : targets.cfront();
    };
    binding.all = read(HdUsdccNprLineTokens->style);
    binding.hidden = read(HdUsdccNprLineTokens->hiddenStyle);
    binding.under = read(HdUsdccNprLineTokens->underStyle);
    binding.reflection = read(HdUsdccNprLineTokens->reflectionStyle);
    binding.through = read(HdUsdccNprLineTokens->throughStyle);
    for (int t = 0; t < usdcc_npr::kLineTypeCount; ++t)
        binding.types[size_t(t)] =
            read(TfToken(std::string(usdcc_npr::lineTypeName(usdcc_npr::LineType(t))) + ":style"));
    const auto readValue = [&](TfToken const& name) {
        auto const source = HdSampledDataSource::Cast(container->Get(name));
        return source ? source->GetValue(0.0f) : VtValue();
    };
    binding.marks = ReadMarks(id, readValue);
    binding.marks.style = read(HdUsdccNprMarksTokens->marksStyle);
    binding.fur = ReadFur(id, readValue);
    binding.fur.style = read(HdUsdccNprFurTokens->furStyle);
    return binding;
}

std::optional<usdcc_npr::MotionKind> HdUsdccNprReadMotionKind(VtValue const& value)
{
    const std::optional<TfToken> name = Read<TfToken>(value);
    if (!name || name->IsEmpty())
        return std::nullopt;
    // A smear is not drawn with lines: a filter before every renderer makes the mesh long (see src/smear). The
    // places of such a mesh at earlier frames would be those of the long one too.
    if (*name == HdUsdccNprLineTokens->none || *name == HdUsdccNprLineTokens->smear)
        return usdcc_npr::MotionKind::kNone;
    if (*name == HdUsdccNprLineTokens->lines)
        return usdcc_npr::MotionKind::kLines;
    if (*name == HdUsdccNprLineTokens->multiples)
        return usdcc_npr::MotionKind::kMultiples;
    TF_WARN("usdcc NPR: no motion '%s'; there are 'none', 'lines', 'multiples' and 'smear'", name->GetText());
    return std::nullopt;
}

HdUsdccNprMotion HdUsdccNprReadMotion(HdRenderIndex const& index, SdfPath const& id)
{
    HdUsdccNprMotion motion;
    HdContainerDataSourceHandle const container = ReadContainer(index, id, HdUsdccNprLineTokens->lineBinding);
    if (!container)
        return motion;
    const auto read = [&](TfToken const& name) {
        auto const source = HdSampledDataSource::Cast(container->Get(name));
        return source ? source->GetValue(0.0f) : VtValue();
    };
    motion.kind = HdUsdccNprReadMotionKind(read(HdUsdccNprLineTokens->motion));
    motion.joints = read(HdUsdccNprLineTokens->motionJoints).GetWithDefault<VtTokenArray>();
    motion.figure = read(HdUsdccNprLineTokens->motionFigure).GetWithDefault<SdfPath>();
    return motion;
}

usdcc_npr::StrandLook HdUsdccNprReadStrandLook(HdRenderIndex const& index, SdfPath const& id)
{
    usdcc_npr::StrandLook look;
    HdContainerDataSourceHandle const container = ReadContainer(index, id, HdUsdccNprLineTokens->lineBinding);
    if (!container)
        return look;
    const auto read = [&](TfToken const& name) {
        auto const source = HdSampledDataSource::Cast(container->Get(name));
        return source ? source->GetValue(0.0f) : VtValue();
    };
    const auto& tokens = *HdUsdccNprStrandsTokens;
    using Draw = usdcc_npr::StrandLook::Draw;
    look.draw = ReadWord<Draw>(id, tokens.strands, read(tokens.strands),
                               {{HdUsdccNprLineTokens->automatic, Draw::kAuto},
                                {tokens.all, Draw::kAll},
                                {tokens.chosen, Draw::kChosen},
                                {tokens.flow, Draw::kFlow},
                                {tokens.locks, Draw::kLocks},
                                {HdUsdccNprLineTokens->none, Draw::kNone}})
                    .value_or(look.draw);
    // Numbers that are none would go on into every strand.
    const auto readNumber = [&](TfToken const& name, float least, float most, float* value) {
        if (const std::optional<float> said = Read<float>(read(name)); said && std::isfinite(*said))
            *value = std::clamp(*said, least, most);
    };
    readNumber(tokens.strandsSpacing, 0.5f, kMostPattern, &look.spacing);
    readNumber(tokens.strandsShadow, 0.0f, 4.0f, &look.shadow);
    readNumber(tokens.strandsCoat, 0.0f, 100.0f, &look.coat);
    readNumber(tokens.strandsLockSize, 0.001f, 1.0f, &look.lockSize);
    look.hasStrandColor = ReadWord<bool>(id, tokens.strandsColor, read(tokens.strandsColor),
                                         {{HdUsdccNprLineTokens->style, false}, {tokens.own, true}})
                              .value_or(look.hasStrandColor);
    readNumber(tokens.strandsShade, 0.0f, 1.0f, &look.shade);
    return look;
}

usdcc_npr::VolumeLook HdUsdccNprReadVolumeLook(HdRenderIndex const& index, SdfPath const& id,
                                               HdUsdccNprVolumeReading* reading)
{
    usdcc_npr::VolumeLook look;
    *reading = {};
    HdContainerDataSourceHandle const container = ReadContainer(index, id, HdUsdccNprLineTokens->lineBinding);
    if (!container)
        return look;
    const auto read = [&](TfToken const& name) {
        auto const source = HdSampledDataSource::Cast(container->Get(name));
        return source ? source->GetValue(0.0f) : VtValue();
    };
    using Look = usdcc_npr::VolumeLook;
    const auto readWord = [&](TfToken const& name, auto const& words, auto* value) {
        *value = ReadWord(id, name, read(name), words).value_or(*value);
    };
    const auto& tokens = *HdUsdccNprLineTokens;
    using Fills = std::vector<std::pair<TfToken, Look::Fill>>;
    readWord(tokens.volumeFill,
             Fills{{tokens.none, Look::Fill::kNone},
                   {tokens.shapes, Look::Fill::kShapes},
                   {tokens.strokes, Look::Fill::kStrokes},
                   {tokens.layers, Look::Fill::kLayers},
                   {tokens.facets, Look::Fill::kFacets},
                   {tokens.mist, Look::Fill::kMist}},
             &look.fill);
    using Marks = std::vector<std::pair<TfToken, Look::Marks>>;
    readWord(tokens.volumeMarks,
             Marks{{tokens.none, Look::Marks::kNone},
                   {tokens.contours, Look::Marks::kContours},
                   {tokens.engraving, Look::Marks::kEngraving},
                   {tokens.hatching, Look::Marks::kHatching},
                   {tokens.dots, Look::Marks::kDots},
                   {tokens.ribbons, Look::Marks::kRibbons}},
             &look.marks);
    using Patterns = std::vector<std::pair<TfToken, Look::Pattern>>;
    readWord(tokens.volumeMarksPattern,
             Patterns{{tokens.plain, Look::Pattern::kPlain},
                      {tokens.crossed, Look::Pattern::kCrossed},
                      {tokens.spiral, Look::Pattern::kSpiral},
                      {tokens.loose, Look::Pattern::kLoose}},
             &look.pattern);
    using Tones = std::vector<std::pair<TfToken, bool>>;
    readWord(tokens.volumeMarksTone, Tones{{tokens.shadow, false}, {tokens.light, true}}, &look.marksLight);
    using Edges = std::vector<std::pair<TfToken, Look::Edge>>;
    readWord(tokens.volumeEdge,
             Edges{{tokens.smooth, Look::Edge::kSmooth},
                   {tokens.broken, Look::Edge::kBroken},
                   {tokens.scalloped, Look::Edge::kScalloped},
                   {tokens.jagged, Look::Edge::kJagged},
                   {tokens.tongues, Look::Edge::kTongues}},
             &look.edge);
    const VtArray<SdfPath> styles = read(HdUsdccNprLineTokens->volumeFillStyle).GetWithDefault<VtArray<SdfPath>>();
    if (!styles.empty())
        look.style = styles.cfront();
    const VtArray<SdfPath> pens = read(tokens.volumeMarksStyle).GetWithDefault<VtArray<SdfPath>>();
    if (!pens.empty())
        look.markStyle = pens.cfront();
    // Numbers that are none would go on into every pixel.
    const auto readNumber = [&](TfToken const& name, float least, float most) {
        const std::optional<float> value = Read<float>(read(name));
        return value && std::isfinite(*value) ? std::optional<float>(std::clamp(*value, least, most)) : std::nullopt;
    };
    const auto isColor = [](GfVec3f const& c) {
        return std::isfinite(c[0]) && std::isfinite(c[1]) && std::isfinite(c[2]);
    };
    const auto readColors = [&](TfToken const& name, size_t most, std::vector<GfVec3f>* colors) {
        const std::optional<VtVec3fArray> said = Read<VtVec3fArray>(read(name));
        if (!said || said->empty() || !std::all_of(said->cbegin(), said->cend(), isColor))
            return false;
        colors->assign(said->cbegin(), said->cbegin() + std::min(said->size(), most));
        return true;
    };
    bool saysSmoke = readColors(HdUsdccNprLineTokens->volumeColors, kMostTones, &look.colors);
    bool saysHeat = readColors(HdUsdccNprLineTokens->volumeHeatColors, kMostHeats, &look.heatColors);
    if (const std::optional<GfVec3f> hot = HdUsdccNprReadColor(read(HdUsdccNprLineTokens->volumeHotColor));
        hot && isColor(*hot) && !saysHeat)
    {
        look.heatColors = {*hot};
        saysHeat = true;
    }
    const TfToken from = Read<TfToken>(read(HdUsdccNprLineTokens->volumeColorsFrom)).value_or(TfToken());
    if (from == HdUsdccNprLineTokens->material || from == HdUsdccNprLineTokens->colors)
        saysSmoke = saysHeat = from == HdUsdccNprLineTokens->colors;
    else if (!from.IsEmpty() && from != HdUsdccNprLineTokens->automatic)
        TF_WARN("usdcc NPR: a volume can't have its colors from '%s'; there are 'auto', 'material' and 'colors'",
                from.GetText());
    reading->wantsSmoke = !saysSmoke;
    reading->wantsHeat = !saysHeat;
    reading->isAsked = from == HdUsdccNprLineTokens->material;
    // The cuts that a prim says, if there are `count` of them. False if it says none.
    const auto readCuts = [&](TfToken const& name, size_t count, std::vector<float>* cuts) {
        const std::optional<VtFloatArray> asked = Read<VtFloatArray>(read(name));
        if (!asked || asked->empty())
            return false;
        if (asked->size() != count ||
            !std::all_of(asked->cbegin(), asked->cend(), [](float cut) { return std::isfinite(cut); }))
        {
            TF_WARN("usdcc NPR: <%s> needs %zu numbers in npr:%s for its colors, not %zu", id.GetText(), count,
                    name.GetText(), asked->size());
            return false;
        }
        cuts->assign(asked->cbegin(), asked->cend());
        std::sort(cuts->begin(), cuts->end());
        return true;
    };
    // As far from each other as the default ones, which are around the same middle, or closer if there are many.
    const auto spread = [](size_t count, float middle, float step, std::vector<float>* cuts) {
        cuts->resize(count);
        for (size_t i = 0; i < count; ++i)
            (*cuts)[i] = middle + step * (float(i) - 0.5f * float(count - 1));
    };
    const size_t cuts = look.colors.size() - 1;
    if (!readCuts(HdUsdccNprLineTokens->volumeCuts, cuts, &look.cuts))
    {
        // Layers go from the middle of the smoke to where it is nearest, and light is seldom full.
        if (look.fill == Look::Fill::kLayers)
            spread(cuts, 0.5f, 1.0f / float(cuts + 1), &look.cuts);
        else
            spread(cuts, 0.4f, std::min(0.2f, 0.8f / float(cuts + 1)), &look.cuts);
    }
    const size_t heats = look.heatColors.size();
    if (reading->wantsHeat)
    {
        // A material has as many colors as there are cuts.
        const std::optional<VtFloatArray> asked = Read<VtFloatArray>(read(HdUsdccNprLineTokens->volumeHeatCuts));
        const size_t count = asked ? std::min(asked->size(), kMostHeats) : 0;
        reading->hasHeatCuts = count > 0 && readCuts(HdUsdccNprLineTokens->volumeHeatCuts, count, &look.heatCuts);
        if (reading->hasHeatCuts && count != heats)
            look.heatColors.resize(count, look.heatColors.back());
    }
    else if (!readCuts(HdUsdccNprLineTokens->volumeHeatCuts, heats, &look.heatCuts))
        spread(heats, 0.42f, std::min(0.17f, 0.72f / float(heats)), &look.heatCuts);
    look.strength = double(readNumber(HdUsdccNprLineTokens->volumeStrength, 0.0f, kFurthest).value_or(0.0f));
    look.hottest = double(readNumber(HdUsdccNprLineTokens->volumeHottest, 0.0f, kFurthest).value_or(0.0f));
    look.smooth = readNumber(HdUsdccNprLineTokens->volumeSmooth, 0.0f, kMostSmooth).value_or(look.smooth);
    look.strokes = readNumber(HdUsdccNprLineTokens->volumeStrokes, 0.1f, kMostStrokes).value_or(look.strokes);
    look.calm = readNumber(tokens.volumeCalm, 0.0f, kMostSmooth).value_or(look.calm);
    look.facets = readNumber(tokens.volumeFacetSize, kLeastPattern, kMostPattern).value_or(look.facets);
    look.shadow = readNumber(tokens.volumeShadow, 0.0f, kMostSmooth).value_or(look.shadow);
    look.markSpacing = readNumber(tokens.volumeMarksSpacing, kLeastPattern, kMostPattern).value_or(look.markSpacing);
    look.markAngle = readNumber(tokens.volumeMarksAngle, -360.0f, 360.0f).value_or(look.markAngle);
    look.markBend = readNumber(tokens.volumeMarksBend, -kMostBend, kMostBend).value_or(look.markBend);
    if (const std::optional<GfVec3f> color = HdUsdccNprReadColor(read(tokens.volumeMarksLightColor)); color && isColor(*color))
        look.lightColor = *color;
    look.edgeSize = readNumber(tokens.volumeEdgeSize, kLeastPattern, kMostPattern).value_or(look.edgeSize);
    look.edgeAmount = readNumber(tokens.volumeEdgeAmount, 0.0f, 1.0f).value_or(look.edgeAmount);
    look.lost = readNumber(tokens.volumeLost, 0.0f, 1.0f).value_or(look.lost);
    // The path is whole, whether or not the file is there yet (see lineStyleAdapter.cpp).
    if (const std::optional<SdfAssetPath> places = Read<SdfAssetPath>(read(HdUsdccNprLineTokens->volumePlaces)))
        look.places = places->GetAssetPath();
    if (const std::optional<int> most = Read<int>(read(HdUsdccNprLineTokens->volumeResolution)))
        reading->resolution = std::clamp(*most, 2, kMostResolution);
    reading->isOverTime = Read<int>(read(HdUsdccNprLineTokens->volumeFrames)).value_or(1) > 1;
    return look;
}

void HdUsdccNprLineStyle::Sync(HdSceneDelegate* sceneDelegate, HdRenderParam* renderParam, HdDirtyBits* dirtyBits)
{
    HdContainerDataSourceHandle const container =
        ReadContainer(sceneDelegate->GetRenderIndex(), GetId(), HdUsdccNprLineTokens->npr);
    const usdcc_npr::StyleEdits style = HdUsdccNprReadStyle([&](TfToken const& name) {
        auto const source = container ? HdSampledDataSource::Cast(container->Get(name)) : nullptr;
        return source ? source->GetValue(0.0f) : VtValue();
    });
    static_cast<HdUsdccNprRenderParam*>(renderParam)->EditScene()->setStyle(GetId(), style);
    *dirtyBits = HdChangeTracker::Clean;
}

void HdUsdccNprLineStyle::Finalize(HdRenderParam* renderParam)
{
    static_cast<HdUsdccNprRenderParam*>(renderParam)->EditScene()->removeStyle(GetId());
}

PXR_NAMESPACE_CLOSE_SCOPE
