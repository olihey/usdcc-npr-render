// The codeless schemas in schemas/: whether they say what the renderer does, and whether a picture is the same
// with them as without them. A schema gives a prim every attribute it declares, and none of those may count until
// someone authors it.
#include "viewport.h"

#include "core/style.h"
#include "core/surfaceMarks.h"
#include "hydra/lineStyle.h"
#include "hydra/renderSettings.h"

#include <pxr/usd/sdf/attributeSpec.h>
#include <pxr/usd/sdf/layer.h>
#include <pxr/usd/sdf/primSpec.h>
#include <pxr/usd/sdf/types.h>
#include <pxr/usd/usd/attribute.h>
#include <pxr/usd/usd/primDefinition.h>
#include <pxr/usd/usd/relationship.h>
#include <pxr/usd/usd/schemaRegistry.h>
#include <pxr/usd/usdRender/settings.h>

#include <functional>
#include <map>
#include <set>

namespace {

// The delegate's tokens, which a plugin does not hand out.
TF_DEFINE_PRIVATE_TOKENS(_style, HDUSDCCNPR_LINE_TOKENS);
TF_DEFINE_PRIVATE_TOKENS(_marks, HDUSDCCNPR_MARKS_TOKENS);
TF_DEFINE_PRIVATE_TOKENS(_strands, HDUSDCCNPR_STRANDS_TOKENS);
TF_DEFINE_PRIVATE_TOKENS(_fur, HDUSDCCNPR_FUR_TOKENS);
TF_DEFINE_PRIVATE_TOKENS(_settings, HDUSDCCNPR_SETTINGS_TOKENS);

const SdfPath kCamera("/Camera");
const std::string kInstance = "__INSTANCE_NAME__:";

const UsdPrimDefinition* definition(const char* name)
{
    const UsdSchemaRegistry& registry = UsdSchemaRegistry::GetInstance();
    const TfToken type(name);
    const UsdPrimDefinition* const concrete = registry.FindConcretePrimDefinition(type);
    return concrete ? concrete : registry.FindAppliedAPIPrimDefinition(type);
}

std::set<std::string> names(const char* schema)
{
    std::set<std::string> found;
    if (const UsdPrimDefinition* const d = definition(schema))
        for (const TfToken& name : d->GetPropertyNames())
            found.insert(name.GetString());
    return found;
}

VtValue fallback(const char* schema, const std::string& name)
{
    VtValue value;
    const UsdPrimDefinition* const d = definition(schema);
    if (d)
        d->GetAttributeFallbackValue(TfToken(name), &value);
    return value;
}

// The whole text. GetDocumentation() has its first sentence.
template <class Definition>
std::string documentation(const Definition& of)
{
    std::string all;
    of.GetMetadata(SdfFieldKeys->Documentation, &all);
    return all;
}

std::string text(const VtValue& value) { return value.GetTypeName() + " " + TfStringify(value); }

// The files in the repository are generated. This finds a schema.usda that was edited after that.
void testGenerated()
{
    std::printf("-- the generated files are those of schema.usda\n");
    const SdfLayerRefPtr source = SdfLayer::FindOrOpen(USDCC_NPR_SCHEMAS_DIR "/usdccNpr/schema.usda");
    check(bool(source), "schema.usda opens");
    if (!source)
        return;
    int schemas = 0;
    for (const SdfPrimSpecHandle& prim : source->GetRootPrims())
    {
        const std::string schema = prim->GetName();
        if (schema == "GLOBAL")
            continue;
        ++schemas;
        const UsdPrimDefinition* const d = definition(schema.c_str());
        check(d != nullptr, schema + " is registered");
        if (!d)
            continue;
        std::set<std::string> declared = names(schema.c_str());
        // USD keeps the first sentence only for a schema with instances.
        const bool isMultiple = schema == "LineTypeAPI";
        const std::string said = isMultiple ? d->GetDocumentation() : documentation(*d);
        check(!said.empty() && (isMultiple ? TfStringStartsWith(prim->GetDocumentation(), said)
                                           : prim->GetDocumentation() == said),
              schema + " has its text");
        for (const SdfPropertySpecHandle& property : prim->GetProperties())
        {
            const std::string name = (isMultiple ? "npr:" + kInstance : "") + property->GetName();
            const UsdPrimDefinition::Property own = d->GetPropertyDefinition(TfToken(name));
            bool same = declared.erase(name) == 1 && own && documentation(own) == property->GetDocumentation() &&
                        !documentation(own).empty() && own.GetSpecType() == property->GetSpecType();
            if (const SdfAttributeSpecHandle attribute = TfDynamic_cast<SdfAttributeSpecHandle>(property); same && attribute)
            {
                const UsdPrimDefinition::Attribute ownAttribute(own);
                VtTokenArray choices;
                own.GetMetadata(SdfFieldKeys->AllowedTokens, &choices);
                same = ownAttribute.GetTypeName() == attribute->GetTypeName() &&
                       fallback(schema.c_str(), name) == attribute->GetDefaultValue() &&
                       choices == attribute->GetAllowedTokens();
            }
            if (!same)
                check(false, schema + "." + name + ": run tools/generate_schemas.py");
        }
        // These have those of the schemas that are built in.
        const bool hasBuiltIn = schema == "LineStyle" || schema == "FrameStyle" || schema == "LineFrameStyleAPI";
        check(hasBuiltIn ? !declared.empty() : declared.empty(), schema + " has nothing else");
    }
    check(schemas == 19, "all of them: " + std::to_string(schemas));
}

// Every name the renderer knows is in a schema, and every name in a schema is one it knows.
void testNames()
{
    std::printf("-- the names\n");
    std::set<std::string> known, relationships;
    // What is no attribute of a style: names in Hydra, and the values of tokens.
    const std::set<TfToken> other = {_style->lineStyle,    _style->frameStyle,   _style->frameStyleBinding,
                                     _style->npr,          _style->lineBinding, _style->motion,
                                     _style->motionJoints, _style->motionFigure, _style->ink,         _style->pencil,
                                     _style->oil,          _style->watercolor,   _style->pastel,      _style->crayon,
                                     _style->airbrush,     _style->none,         _style->lines,       _style->multiples,
                                     _style->smear,        _style->shapes,       _style->strokes,     _style->automatic,
                                     _style->material,     _style->colors,
                                     _style->layers,       _style->facets,       _style->mist,        _style->contours,
                                     _style->engraving,    _style->hatching,     _style->dots,        _style->ribbons,
                                     _style->plain,        _style->crossed,      _style->spiral,      _style->loose,
                                     _style->shadow,       _style->light,        _style->smooth,      _style->broken,
                                     _style->scalloped,    _style->jagged,       _style->tongues};
    const auto isOfVolume = [](const TfToken& token) { return TfStringStartsWith(token.GetString(), "volume:"); };
    for (const TfToken& token : _style->allTokens)
        if (other.count(token) == 0 && !isOfVolume(token))
            (TfStringEndsWith(token.GetString(), "style") ? relationships : known).insert("npr:" + token.GetString());
    std::set<std::string> style = names("LineStyle");
    check(style == known, "of a style's attributes: " + std::to_string(style.size()) + " of " +
                              std::to_string(known.size()));

    std::vector<std::string> kinds = {"hidden", "under", "reflection", "through"};
    for (int t = 0; t < usdcc_npr::kLineTypeCount; ++t)
    {
        kinds.push_back(usdcc_npr::lineTypeName(usdcc_npr::LineType(t)));
        relationships.insert("npr:" + kinds.back() + ":style");
    }
    check(names("LineStyleBindingAPI") == relationships, "of the relationships");
    check(names("FrameStyleBindingAPI") == std::set<std::string>{"npr:" + _style->frameStyleBinding.GetString()},
          "of the relationship for a frame style");
    std::set<std::string> ofFrame = names("FrameStyle");
    check(ofFrame == names("FrameLookAPI") && !ofFrame.empty(), "of a frame style's attributes");
    for (const TfToken& token : {_settings->styleBaseSamples, _settings->styleBaseDenoise, _settings->styleLineMix})
        check(ofFrame.insert(token.GetString()).second, token.GetString() + " is for the whole frame only");
    check(ofFrame == names("LineFrameStyleAPI"), "and the settings have all of them");
    check(names("LineMotionAPI") == std::set<std::string>{"npr:motion", "npr:motion:joints", "npr:motion:length",
                                                          "npr:motion:lead", "npr:motion:smearThreshold"},
          "of a prim's motion");
    std::set<std::string> volume, marks;
    for (const TfToken& token : _style->allTokens)
        if (isOfVolume(token))
            volume.insert("npr:" + token.GetString());
    for (const TfToken& token : _marks->allTokens)
        if (TfStringStartsWith(token.GetString(), "marks"))  // and no value of one
            marks.insert("npr:" + token.GetString());
    check(names("LineMarksAPI") == marks, "of marks on surfaces: " + std::to_string(marks.size()));
    check(names("LineVolumeAPI") == volume, "of a volume: " + std::to_string(volume.size()));
    // The words for which strands are drawn are in that list too.
    std::set<std::string> strands;
    for (const TfToken& token : _strands->allTokens)
        if (token == _strands->strands || TfStringStartsWith(token.GetString(), "strands:"))
            strands.insert("npr:" + token.GetString());
    check(names("LineStrandsAPI") == strands, "of strands: " + std::to_string(strands.size()));
    std::set<std::string> fur;
    for (const TfToken& token : _fur->allTokens)
        if (TfStringStartsWith(token.GetString(), "fur"))  // and no value of one
            fur.insert("npr:" + token.GetString());
    check(names("LineFurAPI") == fur, "of fur: " + std::to_string(fur.size()));

    std::set<std::string> settings, declared;
    for (const TfToken& token : _settings->allTokens)
        if (TfStringStartsWith(token.GetString(), "npr:") && token != _settings->svgFile)
            settings.insert(token.GetString());
    std::set<std::string> ofType;
    for (const std::string& name : style)
    {
        // One reference height goes for all the settings: no type has its own.
        if (name == "npr:referenceHeight")
            continue;
        if (name != "npr:show" && name != "npr:width")
            ofType.insert("npr:" + kInstance + name.substr(4));
        else
            for (const std::string& kind : kinds)
                settings.insert("npr:" + kind + name.substr(3));
    }
    for (const char* const schema : {"LineSettingsAPI", "LinePaperAPI", "LineMotionSettingsAPI", "LineFrameStyleAPI"})
        for (const std::string& name : names(schema))
            check(declared.insert(name).second, name + " is in one schema");
    check(declared == settings, "of the settings: " + std::to_string(declared.size()) + " of " +
                                    std::to_string(settings.size()));
    check(names("LineTypeAPI") == ofType, "of a type's attributes");
    for (const std::string& kind : kinds)
        check(UsdSchemaRegistry::IsAllowedAPISchemaInstanceName(TfToken("LineTypeAPI"), TfToken(kind)),
              "a type may be " + kind);
}

void testDefaults()
{
    std::printf("-- the defaults\n");
    const usdcc_npr::LineStyle line;
    const std::map<std::string, VtValue> own = {
        {"show", VtValue(line.show)},
        {"width", VtValue(line.width)},
        {"referenceHeight", VtValue(usdcc_npr::StyleSettings().referenceHeight)},
        {"color", VtValue(line.color)},
        {"opacity", VtValue(line.opacity)},
        {"dashes", VtValue(VtFloatArray())},
        {"medium", VtValue(_style->ink)},
        {"bleed", VtValue(line.bleed)},
        {"taper", VtValue(line.taper)},
        {"tip", VtValue(line.tip)},
        {"gap", VtValue(line.gap)},
        {"extend", VtValue(line.extend)},
        {"breakAngle", VtValue(line.breakAngle)},
        {"pressure", VtValue(line.pressure)},
        {"wobble", VtValue(line.wobble)},
        {"wobbleLength", VtValue(line.wobbleLength)},
        {"nibAngle", VtValue(line.nibAngle)},
        {"nibContrast", VtValue(line.nibContrast)},
        {"distanceWeight", VtValue(line.distanceWeight)},
        {"fullDistance", VtValue(line.fullDistance)},
        {"shapeWeight", VtValue(line.shapeWeight)},
        {"copies", VtValue(line.copies)},
        {"seed", VtValue(line.seed)},
        {"order", VtValue(line.order)},
        {"flatEnds", VtValue(line.flatEnds)},
        {"buildup", VtValue(line.buildup)},
        {"touch", VtValue(line.pencil.touch)},
        {"darkness", VtValue(line.pencil.darkness)},
        {"smudge", VtValue(line.smudge.amount)},
        {"smudgeLength", VtValue(line.smudge.length)},
        {"load", VtValue(line.oil.load)},
        {"runOut", VtValue(line.oil.runOut)},
        {"bristles", VtValue(line.oil.bristles)},
        {"relief", VtValue(line.oil.relief)},
        {"gloss", VtValue(line.oil.gloss)},
        {"mix", VtValue(line.oil.mix)},
        {"mixColor", VtValue(line.oil.mixColor)},
        {"granulation", VtValue(line.watercolor.granulation)},
        {"wetInWet", VtValue(line.watercolor.wetInWet)},
        {"softness", VtValue(line.spray.softness)},
        {"speckle", VtValue(line.spray.speckle)}};
    check(own.size() == names("LineStyle").size(), "of all attributes of a style");
    for (const auto& [name, value] : own)
    {
        const VtValue said = fallback("LineStyle", "npr:" + name);
        check(said == value, "npr:" + name + ": " + text(said) + ", and the renderer's " + text(value));
        if (name != "show" && name != "width" && name != "referenceHeight")
            check(fallback("LineTypeAPI", "npr:" + kInstance + name) == value, "  and of one type");
    }

    const usdcc_npr::VolumeLook look;
    check(fallback("LineVolumeAPI", "npr:volume:colors") ==
                  VtValue(VtVec3fArray(look.colors.begin(), look.colors.end())) &&
              fallback("LineVolumeAPI", "npr:volume:cuts") ==
                  VtValue(VtFloatArray(look.cuts.begin(), look.cuts.end())) &&
              fallback("LineVolumeAPI", "npr:volume:hotColor") == VtValue(look.heatColors.front()) &&
              fallback("LineVolumeAPI", "npr:volume:heatColors") ==
                  VtValue(VtVec3fArray(look.heatColors.begin(), look.heatColors.end())) &&
              fallback("LineVolumeAPI", "npr:volume:heatCuts") ==
                  VtValue(VtFloatArray(look.heatCuts.begin(), look.heatCuts.end())) &&
              fallback("LineVolumeAPI", "npr:volume:strength") == VtValue(float(look.strength)) &&
              fallback("LineVolumeAPI", "npr:volume:hottest") == VtValue(float(look.hottest)) &&
              fallback("LineVolumeAPI", "npr:volume:strokes") == VtValue(look.strokes) &&
              fallback("LineVolumeAPI", "npr:volume:smooth") == VtValue(look.smooth),
          "of a volume");
    const std::map<std::string, VtValue> ofVolume = {
        {"fill", VtValue(_style->none)},           {"calm", VtValue(look.calm)},
        {"facetSize", VtValue(look.facets)},       {"shadow", VtValue(look.shadow)},
        {"marks", VtValue(_style->none)},          {"marks:pattern", VtValue(_style->plain)},
        {"marks:tone", VtValue(_style->shadow)},   {"marks:lightColor", VtValue()},
        {"marks:spacing", VtValue(look.markSpacing)}, {"marks:angle", VtValue(look.markAngle)},
        {"marks:bend", VtValue(look.markBend)},    {"edge", VtValue(_style->smooth)},
        {"edge:size", VtValue(look.edgeSize)},     {"edge:amount", VtValue(look.edgeAmount)},
        {"lost", VtValue(look.lost)}};
    for (const auto& [name, value] : ofVolume)
        check(fallback("LineVolumeAPI", "npr:volume:" + name) == value, "npr:volume:" + name);

    check(fallback("LineMarksAPI", "npr:marks") == VtValue(_style->none) &&
              fallback("LineMarksAPI", "npr:marks:pattern") == VtValue(_style->plain) &&
              fallback("LineMarksAPI", "npr:marks:tone") == VtValue(_style->shadow) &&
              fallback("LineMarksAPI", "npr:marks:spacing") == VtValue(usdcc_npr::kUsualMarkSpacing) &&
              fallback("LineMarksAPI", "npr:marks:axis") == VtValue(usdcc_npr::kUsualMarkAxis) &&
              fallback("LineMarksAPI", "npr:marks:along") == VtValue(TfToken("planes")) &&
              fallback("LineMarksAPI", "npr:marks:brush") == VtValue(_style->strokes) &&
              fallback("LineMarksAPI", "npr:marks:variety") == VtValue(usdcc_npr::kUsualMarkVariety) &&
              fallback("LineMarksAPI", "npr:marks:pigments") == VtValue(VtVec3fArray()) &&
              fallback("LineMarksAPI", "npr:marks:shades") == VtValue(true) &&
              fallback("LineMarksAPI", "npr:marks:material") == VtValue(usdcc_npr::kUsualMarkMaterial) &&
              fallback("LineMarksAPI", "npr:marks:fill") == VtValue(0.0f) &&
                  fallback("LineMarksAPI", "npr:marks:gap") == VtValue(0.0f),
          "of marks on surfaces");
    const usdcc_npr::StrandLook strands;
    check(fallback("LineStrandsAPI", "npr:strands") == VtValue(_style->automatic) &&
              strands.draw == usdcc_npr::StrandLook::Draw::kAuto &&
              fallback("LineStrandsAPI", "npr:strands:spacing") == VtValue(strands.spacing) &&
              fallback("LineStrandsAPI", "npr:strands:shadow") == VtValue(strands.shadow) &&
              fallback("LineStrandsAPI", "npr:strands:coat") == VtValue(strands.coat) &&
              fallback("LineStrandsAPI", "npr:strands:color") == VtValue(_style->style) && !strands.hasStrandColor &&
              fallback("LineStrandsAPI", "npr:strands:lockSize") == VtValue(strands.lockSize) &&
              fallback("LineStrandsAPI", "npr:strands:shade") == VtValue(strands.shade),
          "of strands");
    check(fallback("LineFurAPI", "npr:fur") == VtValue(_style->none) && !usdcc_npr::FurEdits().grows() &&
              fallback("LineFurAPI", "npr:fur:length") == VtValue(0.0f) &&
              fallback("LineFurAPI", "npr:fur:direction") == VtValue(usdcc_npr::kUsualFurDirection) &&
              fallback("LineFurAPI", "npr:fur:lift") == VtValue(usdcc_npr::kUsualFurLift) &&
              fallback("LineFurAPI", "npr:fur:spacing") == VtValue(usdcc_npr::kUsualFurSpacing) &&
              fallback("LineFurAPI", "npr:fur:shadow") == VtValue(usdcc_npr::kUsualFurShadow) &&
              fallback("LineFurAPI", "npr:fur:skin") == VtValue(false) &&
              fallback("LineFurAPI", "npr:fur:cover") == VtValue(usdcc_npr::kUsualFurCover) &&
              fallback("LineFurAPI", "npr:fur:width") == VtValue(usdcc_npr::kUsualFurWidth) &&
              fallback("LineFurAPI", "npr:fur:widest") == VtValue(0.0f) &&
              fallback("LineFurAPI", "npr:fur:variety") == VtValue(usdcc_npr::kUsualFurVariety) &&
              fallback("LineFurAPI", "npr:fur:shade") == VtValue(usdcc_npr::kUsualFurShade) &&
              fallback("LineFurAPI", "npr:fur:shade:soft") == VtValue(usdcc_npr::kUsualFurSoft) &&
              fallback("LineFurAPI", "npr:fur:overlap") == VtValue(usdcc_npr::kUsualFurOverlap),
          "of fur");

    // What the renderer tells a host. Colors are a text there, and tokens too.
    UsdImagingGLEngine engine(engineParameters());
    engine.SetRendererPlugin(TfToken("HdUsdccNprRendererPlugin"));
    std::map<std::string, VtValue> settings;
    for (const UsdImagingGLRendererSetting& setting : engine.GetRendererSettingsList())
        settings[setting.key.GetString()] = setting.defValue;
    int compared = 0;
    for (const char* const schema : {"LineSettingsAPI", "LinePaperAPI", "LineMotionSettingsAPI", "LineFrameStyleAPI"})
        for (const std::string& name : names(schema))
        {
            const auto found = settings.find(name);
            if (found == settings.end())
                continue;
            ++compared;
            VtValue said = fallback(schema, name);
            if (said.IsHolding<GfVec3f>())
            {
                const GfVec3f c = said.UncheckedGet<GfVec3f>();
                said = TfStringPrintf("%g %g %g", c[0], c[1], c[2]);
            }
            if (said.IsHolding<GfVec2f>())
            {
                const GfVec2f place = said.UncheckedGet<GfVec2f>();
                said = TfStringPrintf("%g %g", place[0], place[1]);
            }
            check(TfStringify(said) == TfStringify(found->second),
                  name + ": " + text(said) + ", and the host's " + text(found->second));
        }
    check(compared > 30, "settings that were compared: " + std::to_string(compared));
}

// Two panels, one behind the other, so that there are hidden lines too.
UsdStageRefPtr panels()
{
    const UsdStageRefPtr stage = newStage();
    setPairs(addPanel(stage, "/World/Panel", 3.0f, 0.0f), "npr:forcedEdges", {1, 4});
    addPanel(stage, "/World/Behind", 1.5f, -1.0f);
    return stage;
}

float reddest(const Result& result)
{
    float most = 0.0f;
    for (size_t p = 0; p < result.color.size(); p += 4)
        most = std::max(most, result.color[p]);
    return most;
}

float sum(const Result& result)
{
    float all = 0.0f;
    for (size_t p = 3; p < result.color.size(); p += 4)
        all += result.color[p];
    return all;
}

template <class T>
void author(const UsdPrim& prim, const char* name, const SdfValueTypeName& type, const T& value)
{
    // Straight into the layer, as a file has it: the stage would insist on the schema's type.
    const SdfPrimSpecHandle spec = SdfCreatePrimInLayer(prim.GetStage()->GetEditTarget().GetLayer(), prim.GetPath());
    SdfAttributeSpec::New(spec, name, type)->SetDefaultValue(VtValue(value));
}

// What a schema declares and nobody authored says nothing.
void testUnset()
{
    std::printf("-- what is not authored\n");
    const UsdStageRefPtr stage = panels();
    const UsdPrim world = stage->OverridePrim(SdfPath("/World"));
    const UsdPrim thick = stage->DefinePrim(SdfPath("/Styles/Thick"), TfToken("LineStyle"));
    const UsdPrim red = stage->DefinePrim(SdfPath("/Styles/Red"), TfToken("LineStyle"));
    const UsdPrim settings = UsdRenderSettings::Define(stage, SdfPath("/Render")).GetPrim();
    check(thick.GetAttribute(TfToken("npr:width")).IsDefined(), "a LineStyle has its attributes");
    Viewport viewport(stage, kCamera);
    viewport.activate("/Render");
    const Result first = viewport.render();
    const std::vector<float> plain = first.color;

    const auto apply = [&](const UsdPrim& prim, const char* api) {
        check(prim.ApplyAPI(TfToken(api)), std::string(api) + " can be applied");
    };
    apply(world, "LineStyleBindingAPI");
    apply(world, "LineMotionAPI");
    apply(world, "FrameStyleBindingAPI");
    check(viewport.render().color == plain, "applying the schemas for a prim changes nothing");
    for (const char* const api : {"LineLookAPI", "LineHandAPI", "LineDryMediaAPI", "LinePaintAPI", "LineSettingsAPI",
                                  "LinePaperAPI", "LineMotionSettingsAPI", "LineFrameStyleAPI", "FrameLookAPI"})
        apply(settings, api);
    for (const char* const kind : {"outline", "border", "hidden", "motion", "reflection"})
        check(settings.ApplyAPI(TfToken("LineTypeAPI"), TfToken(kind)), std::string("LineTypeAPI:") + kind);
    check(viewport.render().color == plain, "nor do those for the settings");

    world.GetRelationship(TfToken("npr:style")).SetTargets({SdfPath("/Styles/Thick")});
    check(viewport.render().color == plain, "nor does an empty style");
    thick.GetAttribute(TfToken("npr:width")).Set(6.0f);
    const Result wide = viewport.render();
    check(sum(wide) > 3.0f * sum(first), "a width does");
    // A style for one type that says only a color keeps the width of the style for all.
    red.GetAttribute(TfToken("npr:color")).Set(GfVec3f(1, 0, 0));
    world.GetRelationship(TfToken("npr:border:style")).SetTargets({SdfPath("/Styles/Red")});
    const Result both = viewport.render();
    check(reddest(both) > 0.99f && std::abs(sum(both) - sum(wide)) < 0.01f * sum(wide),
          "a style leaves its width to the one for all lines");
    red.GetAttribute(TfToken("npr:width")).Set(1.0f);
    check(sum(viewport.render()) < 0.8f * sum(wide), "until it has one");
    red.GetAttribute(TfToken("npr:width")).Clear();
    check(viewport.render().color == both.color, "and again when that is cleared");
    red.GetAttribute(TfToken("npr:width")).Block();
    check(viewport.render().color == both.color, "or blocked");

    // The settings, one after the other.
    world.GetRelationship(TfToken("npr:style")).ClearTargets(true);
    world.GetRelationship(TfToken("npr:border:style")).ClearTargets(true);
    check(viewport.render().color == plain, "without the styles it is as before");
    settings.GetAttribute(TfToken("npr:width")).Set(6.0f);
    check(viewport.render().color == wide.color, "a width among the settings does what the style's did");
    settings.GetAttribute(TfToken("npr:border:color")).Set(GfVec3f(1, 0, 0));
    check(viewport.render().color == both.color, "and a color of one type leaves it as it is");
}

// Files from before there were schemas may have a value in another type, which the renderer converts.
void testTypes()
{
    std::printf("-- values of another type than the schema's\n");
    const auto draw = [](const std::function<void(const UsdPrim&, const UsdPrim&)>& edit) {
        const UsdStageRefPtr stage = panels();
        const UsdPrim style = stage->DefinePrim(SdfPath("/Styles/One"), TfToken("LineStyle"));
        stage->GetPrimAtPath(SdfPath("/World/Panel"))
            .CreateRelationship(TfToken("npr:style"), true)
            .SetTargets({style.GetPath()});
        const UsdPrim settings = UsdRenderSettings::Define(stage, SdfPath("/Render")).GetPrim();
        settings.ApplyAPI(TfToken("LineSettingsAPI"));
        settings.ApplyAPI(TfToken("LineTypeAPI"), TfToken("border"));
        edit(style, settings);
        Viewport viewport(stage, kCamera);
        viewport.activate("/Render");
        return viewport.render().color;
    };
    const auto nothing = draw([](const UsdPrim&, const UsdPrim&) {});
    const auto expected = draw([](const UsdPrim& style, const UsdPrim& settings) {
        author(style, "npr:width", SdfValueTypeNames->Float, 4.0f);
        author(style, "npr:copies", SdfValueTypeNames->Int, 1);
        author(settings, "npr:border:dashes", SdfValueTypeNames->FloatArray, VtFloatArray{3, 2});
        author(settings, "npr:creaseAngle", SdfValueTypeNames->Float, 20.0f);
    });
    const auto other = draw([](const UsdPrim& style, const UsdPrim& settings) {
        author(style, "npr:width", SdfValueTypeNames->Double, 4.0);
        author(style, "npr:copies", SdfValueTypeNames->Float, 1.0f);
        author(settings, "npr:border:dashes", SdfValueTypeNames->String, std::string("3 2"));
        author(settings, "npr:creaseAngle", SdfValueTypeNames->Int, 20);
    });
    check(expected != nothing, "the values show");
    check(other == expected, "and count in either type");
}

// Values that change with the frame, through attributes of a schema.
void testFrames()
{
    std::printf("-- values that change with the frame\n");
    const UsdStageRefPtr stage = panels();
    const UsdPrim style = stage->DefinePrim(SdfPath("/Styles/One"), TfToken("LineStyle"));
    const UsdPrim panel = stage->GetPrimAtPath(SdfPath("/World/Panel"));
    panel.ApplyAPI(TfToken("LineStyleBindingAPI"));
    panel.GetRelationship(TfToken("npr:style")).SetTargets({style.GetPath()});
    const UsdAttribute width = style.GetAttribute(TfToken("npr:width"));
    width.Set(2.0f, UsdTimeCode(1));
    width.Set(6.0f, UsdTimeCode(2));
    width.Set(VtValue(SdfValueBlock()), UsdTimeCode(3));
    Viewport viewport(stage, kCamera);
    const auto at = [&](double frame) {
        viewport.setFrame(frame);
        return sum(viewport.render());
    };
    const float narrow = at(1), wide = at(2), none = at(3);
    check(wide > 2.0f * narrow && none < narrow, "are seen: " + std::to_string(narrow) + ", " + std::to_string(wide) +
                                                     ", " + std::to_string(none));
    check(at(2) == wide && at(1) == narrow, "also backwards, after a frame without a value");
}

}  // namespace

int main(int argc, char** argv)
{
    const std::string name = argc > 1 ? argv[1] : "";
    if (argc > 2)
        method = argv[2];
    const std::map<std::string, std::function<void()>> cases = {
        {"generated", testGenerated}, {"names", testNames}, {"defaults", testDefaults},
        {"unset", testUnset},         {"types", testTypes}, {"frames", testFrames},
    };
    const auto found = cases.find(name);
    if (found == cases.end())
    {
        std::printf("no case named '%s'\n", name.c_str());
        return 2;
    }
    found->second();
    std::printf("%d failed\n", failures);
    return failures == 0 ? 0 : 1;
}
