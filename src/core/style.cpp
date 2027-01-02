#include "core/style.h"

#include <algorithm>
#include <array>
#include <optional>
#include <tuple>
#include <utility>

using namespace pxr;

namespace usdcc_npr {

namespace {

// What a hidden line looks like unless something asks for another look.
constexpr float kHiddenWidth = 0.5f;  // of the settings' line
const std::vector<float> kHiddenDashes = {6.0f, 4.0f};
// And one in a mirror.
constexpr float kReflectionOpacity = 0.5f;

}  // namespace

namespace {

// What a line is drawn with, and the values of that. Nothing for ink, which has none.
std::array<float, 11> mediumOf(const LineStyle& s)
{
    const Oil& o = s.oil;
    const Watercolor& w = s.watercolor;
    switch (s.medium)
    {
    case Medium::kInk:
        if (s.bleed > 0.0f)
            return {7.0f, s.bleed};
        break;
    case Medium::kPencil:
    case Medium::kPastel:
    {
        const Pencil& p = *stickOf(s);
        const bool isSmudged = s.smudge.amount > 0.0f;
        return {s.medium == Medium::kPencil ? 1.0f : 4.0f, p.touch, p.darkness, p.load, p.soft, p.round,
                s.smudge.amount, isSmudged ? s.smudge.length : 0.0f};
    }
    case Medium::kCrayon:
    {
        const Pencil& p = s.crayon;
        return {5.0f, p.touch, p.darkness, p.load, p.soft, p.round, s.wax.relief, s.wax.gloss};
    }
    case Medium::kAirbrush: return {6.0f, s.spray.load, s.spray.softness, s.spray.speckle};
    case Medium::kOil:
        return {2.0f,  o.load, o.runOut,      o.bristles,    o.relief,
                o.gloss, o.mix,  o.mixColor[0], o.mixColor[1], o.mixColor[2], o.isKnife ? 1.0f : 0.0f};
    case Medium::kWatercolor: return {3.0f, w.load, w.runOut, w.granulation, w.wetInWet ? 1.0f : 0.0f, w.bristles};
    }
    return {};
}

// Whether each line lies over the ones before it, not all of them as one. Watercolor that is wet runs together, but
// a brush whose hairs part must not leave its bare streaks in another line.
bool buildsUp(const LineStyle& s)
{
    return s.buildup || stickOf(s) || s.medium == Medium::kOil || s.medium == Medium::kAirbrush ||
           (s.medium == Medium::kWatercolor && s.watercolor.bristles > 0.0f);
}

}  // namespace

const char* lineTypeName(LineType type)
{
    switch (type)
    {
    case kLineMotion: return "motion";
    case kLineIntersection: return "intersection";
    case kLineCrease: return "crease";
    case kLineBorder: return "border";
    case kLineAuthored: return "authored";
    case kLineOutline: return "outline";
    case kLineTypeCount: break;
    }
    return "";
}

bool LineStyle::isByHand() const { return !hasHandOf(LineStyle()); }

bool LineStyle::hasHandOf(const LineStyle& other) const
{
    const auto hand = [](const LineStyle& s) {
        return std::make_tuple(s.taper, s.tip, s.gap, s.extend, s.breakAngle, s.pressure, s.wobble, s.nibContrast,
                               s.distanceWeight, s.shapeWeight, s.copies, s.flatEnds, s.buildup, mediumOf(s));
    };
    // These do nothing by themselves.
    const auto rest = [](const LineStyle& s) {
        return std::make_tuple(s.wobbleLength, s.nibAngle, s.fullDistance, s.seed);
    };
    return hand(*this) == hand(other) && (hand(*this) == hand(LineStyle()) || rest(*this) == rest(other));
}

void StyleEdits::apply(LineStyle* style) const
{
    if (show)
        style->show = *show;
    if (width)
        style->width = *width;
    if (color)
        style->color = *color;
    if (opacity)
        style->opacity = *opacity;
    if (dashes)
        style->dashes = *dashes;
    if (taper)
        style->taper = *taper;
    if (tip)
        style->tip = *tip;
    if (gap)
        style->gap = *gap;
    if (extend)
        style->extend = *extend;
    if (breakAngle)
        style->breakAngle = *breakAngle;
    if (pressure)
        style->pressure = *pressure;
    if (wobble)
        style->wobble = *wobble;
    if (wobbleLength)
        style->wobbleLength = *wobbleLength;
    if (nibAngle)
        style->nibAngle = *nibAngle;
    if (nibContrast)
        style->nibContrast = *nibContrast;
    if (distanceWeight)
        style->distanceWeight = *distanceWeight;
    if (fullDistance)
        style->fullDistance = *fullDistance;
    if (shapeWeight)
        style->shapeWeight = *shapeWeight;
    if (copies)
        style->copies = *copies;
    if (seed)
        style->seed = *seed;
    if (order)
        style->order = *order;
    if (flatEnds)
        style->flatEnds = *flatEnds;
    if (buildup)
        style->buildup = *buildup;
    if (medium)
        style->medium = *medium;
    // Of whatever stick it is.
    if (touch)
        style->pencil.touch = style->pastel.touch = style->crayon.touch = *touch;
    if (darkness)
        style->pencil.darkness = style->pastel.darkness = style->crayon.darkness = *darkness;
    if (smudge)
        style->smudge.amount = *smudge;
    if (smudgeLength)
        style->smudge.length = *smudgeLength;
    // Of whatever brush it is.
    if (load)
        style->oil.load = style->watercolor.load = style->spray.load = *load;
    if (runOut)
        style->oil.runOut = style->watercolor.runOut = *runOut;
    if (granulation)
        style->watercolor.granulation = *granulation;
    if (wetInWet)
        style->watercolor.wetInWet = *wetInWet;
    if (softness)
        style->spray.softness = *softness;
    if (speckle)
        style->spray.speckle = *speckle;
    if (bleed)
        style->bleed = *bleed;
    if (bristles)
        style->oil.bristles = style->watercolor.bristles = *bristles;
    if (relief)
        style->oil.relief = style->wax.relief = *relief;
    if (gloss)
        style->oil.gloss = style->wax.gloss = *gloss;
    if (mix)
        style->oil.mix = *mix;
    if (mixColor)
        style->oil.mixColor = *mixColor;
}

MarkEdits MarkEdits::over(const MarkEdits& above) const
{
    MarkEdits result = *this;
    const auto complete = [](auto* own, const auto& other) {
        if (!*own)
            *own = other;
    };
    complete(&result.marks, above.marks);
    complete(&result.isCrossed, above.isCrossed);
    complete(&result.isOfLight, above.isOfLight);
    complete(&result.spacing, above.spacing);
    complete(&result.axis, above.axis);
    complete(&result.along, above.along);
    complete(&result.shades, above.shades);
    complete(&result.material, above.material);
    complete(&result.fill, above.fill);
    complete(&result.detail, above.detail);
    complete(&result.gap, above.gap);
    complete(&result.colors, above.colors);
    complete(&result.brush, above.brush);
    complete(&result.variety, above.variety);
    complete(&result.pigments, above.pigments);
    complete(&result.sheets, above.sheets);
    complete(&result.shadow, above.shadow);
    complete(&result.curl, above.curl);
    if (style.IsEmpty())
        result.style = above.style;
    return result;
}

bool MarkEdits::operator<(const MarkEdits& other) const
{
    const auto keyOf = [](const MarkEdits& m) {
        std::optional<std::array<float, 3>> axis;
        if (m.axis)
            axis = {(*m.axis)[0], (*m.axis)[1], (*m.axis)[2]};
        const auto numbersOf = [](const std::optional<std::vector<GfVec3f>>& colors) {
            std::optional<std::vector<float>> numbers;
            if (!colors)
                return numbers;
            numbers.emplace();
            for (const GfVec3f& one : *colors)
                numbers->insert(numbers->end(), one.data(), one.data() + 3);
            return numbers;
        };
        return std::make_tuple(m.marks, m.isCrossed, m.isOfLight, m.spacing, axis, m.along, m.shades, m.material, m.fill,
                               m.detail, m.gap, m.sheets, m.shadow, m.curl, numbersOf(m.colors), m.brush, m.variety,
                               numbersOf(m.pigments));
    };
    if (style != other.style)
        return SdfPath::FastLessThan()(style, other.style);
    return keyOf(*this) < keyOf(other);
}

FurEdits FurEdits::over(const FurEdits& above) const
{
    FurEdits result = *this;
    const auto complete = [](auto* own, const auto& other) {
        if (!*own)
            *own = other;
    };
    complete(&result.fur, above.fur);
    complete(&result.length, above.length);
    complete(&result.direction, above.direction);
    complete(&result.lift, above.lift);
    complete(&result.spacing, above.spacing);
    complete(&result.shadow, above.shadow);
    complete(&result.hasSkin, above.hasSkin);
    complete(&result.cover, above.cover);
    complete(&result.width, above.width);
    complete(&result.widest, above.widest);
    complete(&result.variety, above.variety);
    complete(&result.shade, above.shade);
    complete(&result.soft, above.soft);
    complete(&result.overlap, above.overlap);
    if (style.IsEmpty())
        result.style = above.style;
    return result;
}

bool FurEdits::operator<(const FurEdits& other) const
{
    const auto keyOf = [](const FurEdits& f) {
        std::optional<std::array<float, 3>> direction;
        if (f.direction)
            direction = {(*f.direction)[0], (*f.direction)[1], (*f.direction)[2]};
        return std::make_tuple(f.fur, f.length, direction, f.lift, f.spacing, f.shadow, f.hasSkin, f.cover, f.width, f.widest,
                               f.variety, f.shade, f.soft, f.overlap);
    };
    if (style != other.style)
        return SdfPath::FastLessThan()(style, other.style);
    return keyOf(*this) < keyOf(other);
}

StyleBinding StyleBinding::over(const StyleBinding& above) const
{
    const auto choose = [](const SdfPath& own, const SdfPath& other) { return own.IsEmpty() ? other : own; };
    StyleBinding result;
    result.all = choose(all, above.all);
    result.hidden = choose(hidden, above.hidden);
    result.under = choose(under, above.under);
    result.reflection = choose(reflection, above.reflection);
    result.through = choose(through, above.through);
    for (size_t t = 0; t < types.size(); ++t)
        result.types[t] = choose(types[t], above.types[t]);
    result.marks = marks.over(above.marks);
    result.fur = fur.over(above.fur);
    return result;
}

bool StyleBinding::operator<(const StyleBinding& other) const
{
    const SdfPath::FastLessThan less;
    if (all != other.all)
        return less(all, other.all);
    if (hidden != other.hidden)
        return less(hidden, other.hidden);
    if (under != other.under)
        return less(under, other.under);
    if (reflection != other.reflection)
        return less(reflection, other.reflection);
    if (through != other.through)
        return less(through, other.through);
    if (types != other.types)
        return std::lexicographical_compare(types.begin(), types.end(), other.types.begin(), other.types.end(), less);
    if (marks < other.marks || other.marks < marks)
        return marks < other.marks;
    return fur < other.fur;
}

double lengthScale(float referenceHeight, double height)
{
    return referenceHeight > 0.0f && height > 0.0 ? height / double(referenceHeight) : 1.0;
}

StyleTable::StyleTable(const StyleSettings& settings, Find find, double height)
    : _settings(settings), _find(std::move(find)), _height(height),
      _scale(lengthScale(settings.referenceHeight, height))
{
    _settings.paper.scale = float(_scale);
}

void StyleTable::_apply(const StyleEdits& edits, LineStyle* style) const
{
    edits.apply(style);
    if (!edits.width)
        return;
    // With no reference in the settings every width is in pixels, whatever a style says about its own.
    const bool hasOwn = edits.referenceHeight && _settings.referenceHeight > 0.0f && _height > 0.0;
    style->width = float(double(*edits.width) * (hasOwn ? lengthScale(*edits.referenceHeight, _height) : _scale));
}

int StyleTable::add(const StyleBinding& binding)
{
    const auto [known, isNew] = _known.emplace(binding, int(_styles.size()));
    if (!isNew)
        return known->second;

    const auto edits = [&](const SdfPath& path) { return path.IsEmpty() ? nullptr : _find(path); };
    const StyleEdits* const all = edits(binding.all);
    const StyleEdits* const hiddenEdits = edits(binding.hidden);
    const StyleEdits* const underEdits = edits(binding.under);
    const StyleEdits* const reflectionEdits = edits(binding.reflection);
    const StyleEdits* const throughEdits = edits(binding.through);
    const float fade = std::clamp(_settings.throughFade, 0.0f, 1.0f);
    _styles.resize(_styles.size() + size_t(kPerBinding));
    for (int t = 0; t < kLineTypeCount; ++t)
    {
        LineStyle visible = _settings.line;
        visible.width = float(double(visible.width) * _scale);
        _apply(_settings.types[size_t(t)], &visible);
        if (all)
            _apply(*all, &visible);
        if (const StyleEdits* const own = edits(binding.types[size_t(t)]))
            _apply(*own, &visible);

        LineStyle hidden = visible;
        hidden.width = float(kHiddenWidth * double(_settings.line.width) * _scale);
        hidden.dashes = kHiddenDashes;
        _apply(_settings.hidden, &hidden);
        // A prim that names a style for its hidden lines wants to see them.
        hidden.show = hiddenEdits ? true : _settings.hidden.show.value_or(false);
        if (hiddenEdits)
            _apply(*hiddenEdits, &hidden);
        // Nothing shows the hidden lines of a type whose visible ones are not wanted.
        hidden.show = hidden.show && visible.show;

        LineStyle under = visible;
        _apply(_settings.under, &under);
        // The same goes for what lies under a line.
        under.show = underEdits ? true : _settings.under.show.value_or(false);
        if (underEdits)
            _apply(*underEdits, &under);
        under.show = under.show && visible.show;

        // And for a line in a mirror.
        LineStyle reflection = visible;
        reflection.opacity = kReflectionOpacity;
        _apply(_settings.reflection, &reflection);
        reflection.show = reflectionEdits ? true : _settings.reflection.show.value_or(false);
        if (reflectionEdits)
            _apply(*reflectionEdits, &reflection);
        reflection.show = reflection.show && visible.show;
        if (!_settings.reflection.opacity && !(reflectionEdits && reflectionEdits->opacity))
            _wholeReflections[known->second + reflectionOf(index(LineType(t), false))] = visible.opacity;

        // And for one behind clear surfaces, which lose the more of it the lower the level.
        LineStyle through = visible;
        _apply(_settings.through, &through);
        through.show = throughEdits ? true : _settings.through.show.value_or(false);
        if (throughEdits)
            _apply(*throughEdits, &through);
        through.show = through.show && visible.show;
        for (int level = 1; level <= kThroughLevels; ++level)
        {
            LineStyle& style = _styles[size_t(known->second + throughOf(index(LineType(t), false), level))];
            style = through;
            style.opacity *= 1.0f - fade * (1.0f - float(level) / float(kThroughLevels));
        }

        _styles[size_t(known->second + reflectionOf(index(LineType(t), false)))] = std::move(reflection);
        _styles[size_t(known->second + underOf(index(LineType(t), false)))] = std::move(under);
        _styles[size_t(known->second + index(LineType(t), false))] = std::move(visible);
        _styles[size_t(known->second + index(LineType(t), true))] = std::move(hidden);
    }
    return known->second;
}

int StyleTable::addFaded(int base, float opacity)
{
    const auto [known, isNew] = _faded.emplace(std::make_pair(base, opacity), int(_styles.size()));
    if (!isNew)
        return known->second;
    LineStyle style = _styles[size_t(base + index(kLineMotion, false))];
    style.opacity *= opacity;
    LineStyle none = style;
    none.show = false;
    _styles.resize(_styles.size() + size_t(kPerBinding), none);
    for (const LineType type : {kLineMotion, kLineOutline})
        _styles[size_t(known->second + index(type, false))] = style;
    return known->second;
}

int StyleTable::addNone()
{
    if (_none < 0)
    {
        _none = int(_styles.size());
        LineStyle none = _settings.line;
        none.width = float(double(none.width) * _scale);
        none.show = false;
        _styles.resize(_styles.size() + size_t(kPerBinding), none);
    }
    return _none;
}

LineStyle steady(LineStyle look)
{
    const LineStyle plain;
    look.dashes.clear();
    look.taper = plain.taper;
    look.tip = plain.tip;
    look.gap = plain.gap;
    look.extend = plain.extend;
    look.breakAngle = plain.breakAngle;
    look.pressure = plain.pressure;
    look.wobble = plain.wobble;
    look.nibContrast = plain.nibContrast;
    look.distanceWeight = plain.distanceWeight;
    look.shapeWeight = plain.shapeWeight;
    look.copies = plain.copies;
    look.flatEnds = plain.flatEnds;
    return look;
}

int StyleTable::addArea(const LineStyle& look, int order)
{
    const int base = int(_styles.size());
    LineStyle none = look;
    none.show = false;
    _styles.resize(_styles.size() + size_t(kPerBinding), none);
    const int style = base + index(kLineOutline, false);
    _styles[size_t(style)] = look;
    _areas[base] = order;
    return style;
}

LineStyle StyleTable::edited(const LineStyle& look, const SdfPath& style) const
{
    LineStyle out = look;
    if (const StyleEdits* const edits = style.IsEmpty() ? nullptr : _find(style))
        _apply(*edits, &out);
    return out;
}

bool StyleTable::showReflectionsWhole()
{
    bool isChanged = false;
    for (const auto& [style, opacity] : _wholeReflections)
        isChanged = std::exchange(_styles[size_t(style)].opacity, opacity) != opacity || isChanged;
    return isChanged;
}

bool StyleTable::drawsHidden() const
{
    for (size_t i = 0; i < _styles.size(); ++i)
        if (isHidden(int(i)) && draws(int(i)))
            return true;
    return false;
}

bool StyleTable::drawsReflections() const
{
    for (size_t i = 0; i < _styles.size(); ++i)
        if (isReflection(int(i)) && draws(int(i)))
            return true;
    return false;
}

bool StyleTable::drawsThrough() const
{
    for (size_t i = 0; i < _styles.size(); ++i)
        if (isThrough(int(i)) && draws(int(i)))
            return true;
    return false;
}

bool StyleTable::drawsThrough(int visibleStyle) const
{
    for (int level = 1; level <= kThroughLevels; ++level)
        if (draws(throughOf(visibleStyle, level)))
            return true;
    return false;
}

bool StyleTable::hasHand() const
{
    for (size_t i = 0; i < _styles.size(); ++i)
        if (draws(int(i)) && _styles[i].isByHand())
            return true;
    return false;
}

std::vector<StyleLayer> StyleTable::layers() const
{
    std::vector<int> order;
    for (size_t i = 0; i < _styles.size(); ++i)
        if (draws(int(i)))
            order.push_back(int(i));
    const auto look = [&](int i) {
        const LineStyle& s = _styles[size_t(i)];
        return std::make_tuple(s.order, s.color[0], s.color[1], s.color[2], s.opacity, buildsUp(s), mediumOf(s));
    };
    // Areas or lines, then hidden before visible and what is between, then what the style says, then the type.
    const auto place = [&](int i) {
        const auto area = _areas.find(i - i % kPerBinding);
        if (area != _areas.end())
            return std::make_tuple(0, area->second, 0, 0);
        const int usual = drawOrder(i);
        return std::make_tuple(1, usual / kLineTypeCount, _styles[size_t(i)].order, usual % kLineTypeCount);
    };
    std::stable_sort(order.begin(), order.end(), [&](int x, int y) {
        const auto orderX = place(x), orderY = place(y);
        return orderX != orderY ? orderX < orderY : look(x) < look(y);
    });
    std::vector<StyleLayer> layers;
    for (size_t i = 0; i < order.size(); ++i)
    {
        const LineStyle& style = _styles[size_t(order[i])];
        if (i == 0 || look(order[i]) != look(order[i - 1]))
            layers.push_back({style.color, std::min(style.opacity, 1.0f), buildsUp(style), style.medium,
                              style.pencil, style.pastel, style.smudge, style.crayon, style.wax, style.oil, style.watercolor, style.spray,
                              style.bleed, {}});
        layers.back().styles.push_back(order[i]);
    }
    return layers;
}

}  // namespace usdcc_npr
