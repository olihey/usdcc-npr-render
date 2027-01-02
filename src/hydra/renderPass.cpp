#include "hydra/renderPass.h"

#include "hydra/lineStyle.h"

#include "hydra/material.h"
#include "hydra/renderBuffer.h"
#include "hydra/renderSettings.h"

#include <pxr/base/tf/diagnostic.h>
#include <pxr/imaging/cameraUtil/framing.h>
#include <pxr/imaging/hd/renderDelegate.h>
#include <pxr/imaging/hd/renderIndex.h>
#include <pxr/imaging/hd/renderPassState.h>
#include <pxr/imaging/hd/sceneGlobalsSchema.h>
#include <pxr/imaging/hd/tokens.h>

#include <cmath>
#include <map>

PXR_NAMESPACE_OPEN_SCOPE

HdUsdccNprRenderPass::HdUsdccNprRenderPass(HdRenderIndex* index, HdRprimCollection const& collection,
                                           HdUsdccNprRenderParam* renderParam, HdRenderThread* renderThread,
                                           HdUsdccNprRenderJob* job, HdUsdccNprBaseRenderer* baseRenderer)
    : HdRenderPass(index, collection),
      _renderParam(renderParam),
      _renderThread(renderThread),
      _job(job),
      _baseRenderer(baseRenderer)
{
}

HdUsdccNprRenderPass::~HdUsdccNprRenderPass()
{
    _renderThread->StopRender();
}

bool HdUsdccNprRenderPass::IsConverged() const
{
    for (HdRenderPassAovBinding const& binding : _aovBindings)
        if (binding.renderBuffer && !binding.renderBuffer->IsConverged())
            return false;
    return true;
}

void HdUsdccNprRenderPass::_ReadObjectStyles(VtDictionary const& stageSettings, usdcc_npr::Settings* settings) const
{
    const std::map<SdfPath, VtDictionary> styles = _renderParam->GetFrameStyles();
    if (styles.empty())
        return;
    SdfPathSet const& bound = _baseRenderer->GetBoundStyles();
    const HdRenderDelegate& delegate = *GetRenderIndex()->GetRenderDelegate();
    bool isSeen = settings->frameStyle.mode != usdcc_npr::FrameStyleMode::kOff;
    const bool isWhole = isSeen;
    for (auto const& [id, own] : styles)
        if (bound.count(id))
        {
            settings->objectStyles.emplace_back(id, HdUsdccNprReadFrameStyle(delegate, stageSettings, own));
            isSeen = isSeen || settings->objectStyles.back().second.mode != usdcc_npr::FrameStyleMode::kOff;
        }
    if (!isSeen)
        settings->objectStyles.clear();
    // Without a style for the frame there are lines alone around the objects, as strong as they are without any.
    else if (!isWhole)
        settings->frameStyle.lineMix = 1.0f;
}

void HdUsdccNprRenderPass::_Execute(HdRenderPassStateSharedPtr const& renderPassState, TfTokenVector const& renderTags)
{
    HdRenderPassAovBindingVector aovBindings = renderPassState->GetAovBindings();
    // A binding may name its buffer by path only.
    int width = 0, height = 0;
    for (HdRenderPassAovBinding& binding : aovBindings)
    {
        if (!binding.renderBuffer)
            binding.renderBuffer = static_cast<HdRenderBuffer*>(
                GetRenderIndex()->GetBprim(HdPrimTypeTokens->renderBuffer, binding.renderBufferId));
        if (binding.renderBuffer && width == 0)
        {
            width = int(binding.renderBuffer->GetWidth());
            height = int(binding.renderBuffer->GetHeight());
        }
    }
    // Without a buffer there is nowhere to draw: hosts that want this in a framebuffer of theirs
    // go through AOVs too.
    if (width == 0 || height == 0)
        return;

    // The framing's rows count from the top, a buffer's from the bottom.
    GfRect2i window(GfVec2i(0), width, height);
    // The whole picture is what the camera sees: a host may draw a part of it, as a tile is, or more around it, and
    // lengths in pixels go by its height (see usdcc_npr::StyleSettings::referenceHeight).
    double fullHeight = double(height);
    const CameraUtilFraming& framing = renderPassState->GetFraming();
    if (framing.IsValid())
    {
        const GfRect2i& data = framing.dataWindow;
        window = GfRect2i(GfVec2i(data.GetMinX(), height - 1 - data.GetMaxY()), data.GetWidth(), data.GetHeight());
        fullHeight = double(framing.displayWindow.GetSize()[1]);
    }

    const int sceneVersion = _renderParam->GetSceneVersion();
    const HdRenderDelegate* delegate = GetRenderIndex()->GetRenderDelegate();
    const int settingsVersion = int(delegate->GetRenderSettingsVersion());
    const VtDictionary stageSettings = HdUsdccNprReadStageSettings(*GetRenderIndex());
    const GfMatrix4d view = renderPassState->GetWorldToViewMatrix();
    const GfMatrix4d projection = renderPassState->GetProjectionMatrix();

    usdcc_npr::Frame frame;
    frame.view = view;
    frame.projection = projection;
    frame.width = width;
    frame.height = height;
    frame.window = window;
    frame.fullHeight = fullHeight;
    frame.renderTags = renderTags;
    frame.lens = HdUsdccNprReadLens(renderPassState->GetCamera(), *GetRenderIndex());
    for (HdRenderPassAovBinding const& binding : aovBindings)
        frame.inParts = frame.inParts || binding.aovName == HdUsdccNprAovTokens->reflection ||
                        binding.aovName == HdUsdccNprAovTokens->direct;

    if (HdSceneGlobalsSchema const globals =
            HdSceneGlobalsSchema::GetFromSceneIndex(GetRenderIndex()->GetTerminalSceneIndex()))
    {
        // Not a number is a stage without a time.
        if (HdDoubleDataSourceHandle const now = globals.GetCurrentFrame())
            if (const double time = now->GetTypedValue(0.0f); std::isfinite(time))
                frame.time = time;
        if (HdDoubleDataSourceHandle const rate = globals.GetTimeCodesPerSecond())
            if (const double perSecond = rate->GetTypedValue(0.0f); std::isfinite(perSecond) && perSecond > 0.0)
                frame.framesPerSecond = perSecond;
    }

    const std::optional<double> time = _renderParam->HasCarried() ? frame.time : std::nullopt;

    // A viewport must not write files while someone moves around in it. A host that renders for good
    // says so.
    std::vector<HdUsdccNprSvgFile> files;
    std::string problems;
    const bool isViewport = delegate->GetRenderSetting(HdRenderSettingsTokens->enableInteractive, true);
    frame.writesPlaces = !isViewport;
    frame.settings = HdUsdccNprReadSettings(*delegate, stageSettings);
    // A picture that is rendered for good has the depth and the ids of its lines alone, as a file of it says.
    frame.settings.pickSurfaces = frame.settings.pickSurfaces && isViewport;
    std::pair<int, int> objectStylesVersion{-1, -1};
    if (_baseRenderer)
    {
        // Before they are read: what changes after that is seen the next time.
        const std::pair<int, int> now{_renderParam->GetFrameStyleVersion(), _baseRenderer->GetBindingVersion()};
        _ReadObjectStyles(stageSettings, &frame.settings);
        if (!frame.settings.objectStyles.empty())
            objectStylesVersion = now;
    }
    const bool styleActive = frame.settings.isStylized();
    if (styleActive && _baseRenderer)
        _baseRenderer->SetTerminalSceneIndex(GetRenderIndex()->GetTerminalSceneIndex());
    const int baseSceneVersion = (styleActive && _baseRenderer) ? _baseRenderer->GetSceneVersion() : 0;

    if (!isViewport)
        files = HdUsdccNprFindSvgProducts(GetRenderIndex(), *renderPassState, frame, &problems);
    // Once, although a host comes here again and again until the image is whole.
    if (problems != _problems && !problems.empty())
        TF_WARN("usdcc NPR: %s", problems.c_str());
    _problems = problems;

    if (settingsVersion == _settingsVersion && stageSettings == _stageSettings &&
        objectStylesVersion == _objectStylesVersion && window == _window && fullHeight == _fullHeight &&
        width == _width && height == _height && renderTags == _renderTags && aovBindings == _aovBindings &&
        files == _files)
    {
        const bool isSame = sceneVersion == _sceneVersion && baseSceneVersion == _baseSceneVersion && view == _view &&
                            projection == _projection && frame.lens == _lens && time == _time;
        if (isSame)
        {
            const bool isKept = !_isBehind || _job->KeepFrame();
            _isBehind = false;
            if (isKept)
                return;
        }
        // A file shows the view it was asked for, so nothing else may be drawn first. Nor may a picture that is
        // rendered for good be one with a full-frame style that ends early (see HdUsdccNprBaseRenderer::Render()).
        if (!isSame && (!styleActive || isViewport) && files.empty() && _renderThread->IsRendering() &&
            _job->FinishBefore(frame))
        {
            _isBehind = true;
            return;
        }
    }

    _renderThread->StopRender();
    _sceneVersion = sceneVersion;
    _baseSceneVersion = baseSceneVersion;
    _settingsVersion = settingsVersion;
    _stageSettings = stageSettings;
    _objectStylesVersion = objectStylesVersion;
    _view = view;
    _projection = projection;
    _window = window;
    _fullHeight = fullHeight;
    _width = width;
    _height = height;
    _renderTags = renderTags;
    _lens = frame.lens;
    _time = time;
    _aovBindings = aovBindings;
    _files = files;
    _isBehind = false;
    // A mesh has read where it was before these settings were known to have changed: without a new frame nothing
    // tells it. It reads again before the next pass, and that one draws: a picture of now would be a wrong one,
    // and could be taken for the finished one.
    const uint64_t asked = _renderParam->GetSampling();
    const bool isStale = asked != 0 && asked != HdUsdccNprRenderParam::SamplingOf(frame.settings.motion);
    if (isStale && !_wasStale)
    {
        _wasStale = true;
        _renderParam->SetSampling(0);
        HdUsdccNprDirtyPlacements(*GetRenderIndex());
        _sceneVersion = -1;  // no scene has this one, so the next pass starts over
        for (HdRenderPassAovBinding const& binding : aovBindings)
            if (binding.renderBuffer)
                static_cast<HdUsdccNprRenderBuffer*>(binding.renderBuffer)->SetConverged(false);
        return;
    }
    _wasStale = false;
    // The same for materials, which are not read while no frame draws lines in mirrors or behind clear surfaces:
    // this one does, and some have been left out. They are read before the next pass.
    const usdcc_npr::StyleSettings& styles = frame.settings.styles;
    _renderParam->SetMaterialsShown(styles.reflection.show.value_or(false) || styles.through.show.value_or(false));
    const bool isUnread = _renderParam->WantsMaterials() && _renderParam->HasUnreadMaterials();
    if (isUnread && !_wasUnread)
    {
        _wasUnread = true;
        HdUsdccNprDirtyUnreadMaterials(*GetRenderIndex());
        _sceneVersion = -1;
        for (HdRenderPassAovBinding const& binding : aovBindings)
            if (binding.renderBuffer)
                static_cast<HdUsdccNprRenderBuffer*>(binding.renderBuffer)->SetConverged(false);
        return;
    }
    _wasUnread = false;
    // And for meshes that have not been asked where their points are at rest.
    const bool isOver = frame.settings.isPaintedOver() || (!isViewport && !frame.settings.writePaintKey.empty());
    if (isOver != _renderParam->IsRestShown())
    {
        _renderParam->SetRestShown(isOver);
        HdUsdccNprDirtyPlacements(*GetRenderIndex());
        _sceneVersion = -1;
        for (HdRenderPassAovBinding const& binding : aovBindings)
            if (binding.renderBuffer)
                static_cast<HdUsdccNprRenderBuffer*>(binding.renderBuffer)->SetConverged(false);
        return;
    }
    // And for meshes that have been read before a material said which texture coordinates it needs.
    if (_renderParam->TakeMissingCoordinates())
    {
        HdUsdccNprDirtyPlacements(*GetRenderIndex());
        _sceneVersion = -1;
        for (HdRenderPassAovBinding const& binding : aovBindings)
            if (binding.renderBuffer)
                static_cast<HdUsdccNprRenderBuffer*>(binding.renderBuffer)->SetConverged(false);
        return;
    }
    for (HdUsdccNprSvgFile& file : files)
        file.frame.settings = frame.settings;

    // Track whether any non-`npr:style:*` setting changed so RenderJob can reuse cached lines on style-slider tweaks.
    VtDictionary nonStyle;
    for (HdRenderSettingDescriptor const& desc : HdUsdccNprSettingDescriptors())
    {
        const std::string k = desc.key.GetString();
        if (k.rfind("npr:style:", 0) == 0)
            continue;
        nonStyle[k] = delegate->GetRenderSetting(desc.key);
    }
    for (auto const& [k, v] : stageSettings)
    {
        if (k.rfind("npr:style:", 0) == 0)
            continue;
        nonStyle["stage:" + k] = v;
    }
    if (nonStyle != _nonStyleSettings)
    {
        _nonStyleSettings = std::move(nonStyle);
        ++_lineSettingsVersion;
    }

    if (styleActive && _baseRenderer)
        _baseRenderer->Prepare(*renderPassState, frame.renderTags, frame.width, frame.height, frame.settings);
    _job->Set(frame, aovBindings, files, isViewport, sceneVersion, baseSceneVersion, _lineSettingsVersion);
    for (HdRenderPassAovBinding const& binding : aovBindings)
        if (binding.renderBuffer)
            static_cast<HdUsdccNprRenderBuffer*>(binding.renderBuffer)->SetConverged(false);
    _renderThread->StartRender();
}

PXR_NAMESPACE_CLOSE_SCOPE
