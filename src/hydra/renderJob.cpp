#include "hydra/renderJob.h"

#include "core/styleMix.h"
#include "hydra/renderBuffer.h"
#include "hydra/renderSettings.h"

#include <pxr/base/gf/vec3f.h>
#include <pxr/base/gf/vec4f.h>
#include <pxr/base/plug/plugin.h>
#include <pxr/base/plug/registry.h>
#include <pxr/base/tf/atomicOfstreamWrapper.h>
#include <pxr/base/tf/diagnostic.h>
#include <pxr/base/tf/fileUtils.h>
#include <pxr/base/tf/pathUtils.h>
#include <pxr/base/work/loops.h>
#include <pxr/imaging/hd/tokens.h>

#include <algorithm>
#include <atomic>
#include <future>
#include <vector>

PXR_NAMESPACE_OPEN_SCOPE

namespace {

std::string ResourceDirectory()
{
    PlugPluginPtr plugin = PlugRegistry::GetInstance().GetPluginWithName("hdUsdccNpr");
    return plugin ? plugin->GetResourcePath() : std::string();
}

// The lines of one of the AOVs that are colors, or null for any other AOV.
std::vector<float> const* FindColor(TfToken const& name, usdcc_npr::Image const& image)
{
    if (name == HdAovTokens->color)
        return &image.color;
    if (name == HdUsdccNprAovTokens->reflection)
        return &image.reflected;
    return name == HdUsdccNprAovTokens->direct ? &image.direct : nullptr;
}

GfVec4f ClearColor(VtValue const& value)
{
    if (value.IsHolding<GfVec4f>())
        return value.UncheckedGet<GfVec4f>();
    if (value.IsHolding<GfVec3f>())
    {
        const GfVec3f v = value.UncheckedGet<GfVec3f>();
        return GfVec4f(v[0], v[1], v[2], 1.0f);
    }
    return GfVec4f(0.0f);
}

// A style for a smaller picture of the same: what it says in pixels is `scale` times as long.
usdcc_npr::FrameStyleSettings ScaleStyle(usdcc_npr::FrameStyleSettings const& style, float scale)
{
    usdcc_npr::FrameStyleSettings scaled = style;
    scaled.brushSize = std::max(1.0f, style.brushSize * scale);
    scaled.overhang = style.overhang * scale;
    scaled.paperScale = std::max(0.5f, style.paperScale * scale);
    scaled.pixel.size = std::max(1, int(std::lround(float(style.pixel.size) * scale)));
    scaled.hatching.spacing = style.hatching.spacing * scale;
    scaled.hatching.width = style.hatching.width * scale;
    scaled.stylitPatchScale = std::clamp(style.stylitPatchScale / scale, 0.25f, 4.0f);
    scaled.stylitPreview = true;
    return scaled;
}

// The file is whole or, when something goes wrong, as it was.
bool WriteFile(std::string const& path, std::string const& text)
{
    const std::string folder = TfGetPathName(path);
    if (!folder.empty())
        TfMakeDirs(folder, -1, true);
    TfAtomicOfstreamWrapper file(path);
    std::string reason;
    if (file.Open(&reason))
    {
        file.GetStream() << text << std::flush;
        if (!file.GetStream())
            reason = "the disk may be full";
        else if (file.Commit(&reason))
            return true;
    }
    TF_WARN("usdcc NPR: can't write '%s': %s", path.c_str(), reason.c_str());
    return false;
}

}  // namespace

void HdUsdccNprRenderJob::Run(HdRenderThread* renderThread)
{
    {
        std::lock_guard<std::mutex> lock(_stateMutex);
        _isDrawing = true;  // also if it was stopped and starts again
        _isCoarse = false;
    }
    const auto cancelled = [renderThread] { return renderThread->IsStopRequested(); };
    // From here on KeepFrame() knows about it.
    const auto isOutdated = [this] {
        std::lock_guard<std::mutex> lock(_stateMutex);
        _isCoarse = _isCoarse || _next.has_value();
        return _isCoarse;
    };
    const auto draw = [&] {
        const usdcc_npr::FrameStyleSettings& fs = _frame.settings.frameStyle;
        const bool styleActive = _frame.settings.isStylized() && _baseRenderer != nullptr;
        // That of the frame, and then those of objects.
        std::vector<usdcc_npr::FrameStyleSettings> frameStyles = {fs};
        for (auto const& style : _frame.settings.objectStyles)
            frameStyles.push_back(style.second);
        // Around objects with a style of their own the sheet of paper may show. It is below them, and not between them
        // and their lines.
        const bool hasPaperBelow =
            styleActive && !_frame.settings.objectStyles.empty() && _frame.settings.styles.paper.show;
        usdcc_npr::Frame linesFrame = _frame;
        linesFrame.settings.styles.paper.show = _frame.settings.styles.paper.show && !hasPaperBelow;
        const bool needLines = !styleActive || fs.lineMix > 0.0f || !_files.empty() || _frame.inParts;

        LinesCacheKey linesKey;
        linesKey.sceneVersion = _sceneVersion;
        linesKey.lineSettingsVersion = _lineSettingsVersion;
        linesKey.width = _frame.width;
        linesKey.height = _frame.height;
        linesKey.window = _frame.window;
        linesKey.fullHeight = _frame.fullHeight;
        linesKey.view = _frame.view;
        linesKey.projection = _frame.projection;
        linesKey.renderTags = _frame.renderTags;
        linesKey.lens = _frame.lens;
        linesKey.time = _frame.time;
        linesKey.inParts = _frame.inParts;
        linesKey.pickSurfaces = _frame.settings.pickSurfaces;
        linesKey.hasPaper = linesFrame.settings.styles.paper.show;

        const bool linesCacheHit = styleActive && needLines && _hasLinesCache && (linesKey == _cachedLinesKey);

        usdcc_npr::RenderStats stats;
        if (!styleActive)
        {
            // Paint can take longer than a step of a moving camera. Then each step shows a rough picture, and the whole one is
            // drawn once the camera rests.
            const float after = _frame.settings.roughAfter;
            const bool isRoughFirst = _isViewport && _files.empty() && !_frame.inParts && after >= 0.0f && _paintTook &&
                                      *_paintTook * 1000.0 > double(after);
            if (isRoughFirst)
            {
                usdcc_npr::RenderStats roughStats;
                if (!usdcc_npr::renderRough(*_scene, _frame, cancelled, &_image, &roughStats))
                    return false;
                _WriteAovs();
                ++_roughFrames;
            }
            const auto given = [&] { return cancelled() || (isRoughFirst && isOutdated()); };
            usdcc_npr::Image whole;
            if (!usdcc_npr::render(*_scene, _frame, given, &whole, &stats, isOutdated))
                return isRoughFirst && !cancelled();
            _image = std::move(whole);
            _paintTook = stats.isPainted ? std::optional<double>(stats.seconds) : std::nullopt;
        }
        else
        {
            BaseCacheKey baseKey;
            baseKey.baseSceneVersion = _baseSceneVersion;
            baseKey.width = _frame.width;
            baseKey.height = _frame.height;
            baseKey.window = _frame.window;
            baseKey.view = _frame.view;
            baseKey.projection = _frame.projection;
            baseKey.renderTags = _frame.renderTags;
            baseKey.baseSamples = fs.baseSamples;
            baseKey.baseDenoise = fs.baseDenoise;
            baseKey.baseShowsDome = fs.baseShowsDome;
            baseKey.seed = fs.seed;
            baseKey.needLpes = _frame.settings.needsLpes();

            // Another prim may have asked for a style since that was drawn.
            const bool baseCacheHit =
                _hasBaseCache && (baseKey == _cachedBaseKey) && _styleBuffers.width == _frame.width &&
                _styleBuffers.height == _frame.height &&
                _styleBuffers.color.size() == size_t(_frame.width) * size_t(_frame.height) * 4 &&
                _baseRenderer->UpdateObjectStyles(&_styleBuffers);

            // Overlap CPU line rendering with GPU hdUcr path tracing whenever both are needed.
            std::atomic<bool> linesReady{false};
            // A frame that ends early, as another one is wanted already, does not wait for its lines.
            std::atomic<bool> leavesLines{false};
            const auto linesCancelled = [&] { return leavesLines.load(std::memory_order_acquire) || cancelled(); };
            usdcc_npr::Image asyncLinesImage;
            usdcc_npr::RenderStats asyncLinesStats;
            std::future<bool> linesFuture;
            const std::vector<float>* linesColorForPreview = nullptr;

            if (!needLines)
            {
                _image.reset(_frame.width, _frame.height);
                linesReady.store(true);
            }
            else if (linesCacheHit)
            {
                _image = _cachedLinesImage;
                stats = _cachedLinesStats;
                linesColorForPreview = &_cachedLinesImage.color;
                linesReady.store(true);
            }
            else if (!baseCacheHit)
            {
                // Run lines concurrently on a worker thread while hdUcr traces on GPU!
                linesFuture = std::async(std::launch::async, [&] {
                    const bool ok =
                        usdcc_npr::render(*_scene, linesFrame, linesCancelled, &asyncLinesImage, &asyncLinesStats);
                    if (ok)
                        linesReady.store(true, std::memory_order_release);
                    return ok;
                });
            }
            else
            {
                // Base is cached, only lines need rendering.
                if (!usdcc_npr::render(*_scene, linesFrame, cancelled, &_cachedLinesImage, &_cachedLinesStats))
                    return false;
                _cachedLinesKey = linesKey;
                _hasLinesCache = true;
                _image = _cachedLinesImage;
                stats = _cachedLinesStats;
                linesColorForPreview = &_cachedLinesImage.color;
                linesReady.store(true);
            }

            const std::string resDir = ResourceDirectory();

            using Base = HdUsdccNprBaseRenderer::Result;
            Base base = baseCacheHit ? Base::kWhole : Base::kFailed;
            if (!baseCacheHit)
            {
                // The buffers get what there is of this frame, also if it is stopped.
                _hasBaseCache = false;
                HdUsdccNprBaseRenderer::ProgressCallback onProgress;
                if (_isViewport)
                {
                    onProgress = [&](const usdcc_npr::StyleBuffers& progBuf, int, bool) {
                        if (cancelled())
                            return;
                        std::vector<usdcc_npr::FrameStyleSettings> progStyles = frameStyles;
                        const float scale = float(progBuf.width) / float(std::max(_frame.width, 1));
                        if (scale < 0.99f)
                            for (usdcc_npr::FrameStyleSettings& style : progStyles)
                                style = ScaleStyle(style, scale);
                        const usdcc_npr::MixedResult res =
                            usdcc_npr::stylizeFrame(progBuf, progStyles, resDir, false, cancelled);
                        if (!res.ok || cancelled())
                            return;
                        std::vector<float> displayColor;
                        if (progBuf.width != _frame.width || progBuf.height != _frame.height)
                            usdcc_npr::upsampleRgbaBilinear(res.color, progBuf.width, progBuf.height, _frame.width,
                                                            _frame.height, &displayColor);
                        else
                            displayColor = res.color;
                        // Composite lines onto preview immediately if ready; never stall preview waiting for slow lines.
                        if (needLines && linesReady.load(std::memory_order_acquire))
                        {
                            const std::vector<float>& lc =
                                linesColorForPreview ? *linesColorForPreview : asyncLinesImage.color;
                            usdcc_npr::compositeLinesOver(lc, fs.lineMix, &displayColor);
                        }
                        _image.width = _frame.width;
                        _image.height = _frame.height;
                        _image.color = std::move(displayColor);
                        if (hasPaperBelow)
                            usdcc_npr::layPaper(*_scene, _frame, &_image);
                        if (_image.depth.size() != size_t(_frame.width) * size_t(_frame.height))
                        {
                            const size_t n = size_t(_frame.width) * size_t(_frame.height);
                            _image.depth.assign(n, 1.0f);
                            _image.primId.assign(n, -1);
                            _image.instanceId.assign(n, -1);
                            _image.elementId.assign(n, -1);
                        }
                        _WriteAovs();
                    };
                }

                base = _baseRenderer->Render(_frame.renderTags, _frame.settings, _isViewport, cancelled, &_styleBuffers,
                                             onProgress, _isViewport ? isOutdated : std::function<bool()>());
                if (base == Base::kWhole)
                {
                    _cachedBaseKey = baseKey;
                    _hasBaseCache = true;
                }
            }
            // The frame ends here with what there is, and the next one begins.
            const bool isCut = base == Base::kPartial || base == Base::kPreview;
            // A preview is in the image already, with the lines that were there.
            const bool keepsImage = base == Base::kPreview;

            bool hasLines = needLines;
            if (linesFuture.valid())
            {
                if (isCut && !linesReady.load(std::memory_order_acquire))
                    leavesLines.store(true, std::memory_order_release);
                if (linesFuture.get())
                {
                    _cachedLinesImage = std::move(asyncLinesImage);
                    _cachedLinesStats = std::move(asyncLinesStats);
                    _cachedLinesKey = linesKey;
                    _hasLinesCache = true;
                    stats = _cachedLinesStats;
                    if (!keepsImage)
                        _image = _cachedLinesImage;
                }
                else if (!isCut || cancelled())
                    return false;
                else
                    hasLines = false;
            }
            else if (linesCacheHit && !baseCacheHit && !keepsImage)
            {
                // The previews on the way here were drawn into the image, over the lines.
                _image = _cachedLinesImage;
            }
            if (cancelled())
                return false;

            if (base == Base::kWhole || base == Base::kPartial)
            {
                if (!hasLines)
                    _image.reset(_frame.width, _frame.height);
                _styleBuffers.linesColor = hasLines ? _image.color : std::vector<float>();
                _styleBuffers.linesDepth = hasLines ? _image.depth : std::vector<float>();

                usdcc_npr::MixedResult res =
                    usdcc_npr::stylizeFrame(_styleBuffers, frameStyles, resDir, hasLines, cancelled);
                if (cancelled())
                    return false;
                if (!res.ok)
                    TF_WARN("usdcc NPR: stylizer failed: %s", res.error.c_str());

                // Where a style is drawn and no line is, there is the surface.
                const size_t pixels = _image.depth.size();
                const bool isAllDrawn = res.pixelStyles.empty();
                const bool hasDepth = _styleBuffers.depth.size() == pixels;
                const bool hasIds = _styleBuffers.primId.size() == pixels;
                WorkParallelForN(pixels, [&](size_t begin, size_t end) {
                    for (size_t p = begin; p < end; ++p)
                    {
                        if (_image.primId[p] >= 0 ||
                            (!isAllDrawn && frameStyles[res.pixelStyles[p]].mode == usdcc_npr::FrameStyleMode::kOff))
                            continue;
                        if (hasDepth)
                            _image.depth[p] = _styleBuffers.depth[p];
                        if (hasIds)
                            _image.primId[p] = _styleBuffers.primId[p];
                    }
                });

                _image.color = std::move(res.color);
                if (hasPaperBelow)
                    usdcc_npr::layPaper(*_scene, _frame, &_image);
            }
        }

        for (HdUsdccNprSvgFile const& file : _files)
        {
            std::string svg;
            if (!usdcc_npr::renderSvg(*_scene, file.frame, cancelled, &svg))
                return false;
            WriteFile(file.path, svg);
        }
        _WriteAovs();
        // Once, and not for every frame.
        if (!stats.leftOutMirrors.empty() && stats.leftOutMirrors != _leftOutMirrors)
            TF_WARN("usdcc NPR: %s; '%s' sets how many do", stats.leftOutMirrors.c_str(),
                    HdUsdccNprSettingsTokens->mirrors.GetText());
        _leftOutMirrors = stats.leftOutMirrors;
        if (!stats.volumes.problem.empty() && stats.volumes.problem != _volumeProblem)
            TF_WARN("usdcc NPR: %s", stats.volumes.problem.c_str());
        _volumeProblem = stats.volumes.problem;
        if (!stats.paintProblem.empty() && stats.paintProblem != _paintProblem)
            TF_WARN("usdcc NPR: %s", stats.paintProblem.c_str());
        _paintProblem = stats.paintProblem;
        std::lock_guard<std::mutex> lock(_statsMutex);
        _stats = stats;
        return true;
    };
    const bool isWhole = draw();
    std::lock_guard<std::mutex> lock(_stateMutex);
    _isDrawing = false;
    if (isWhole)
        _isWhole = true;
    if (_isWhole && !_next)
        _SetConverged();
}

bool HdUsdccNprRenderJob::FinishBefore(usdcc_npr::Frame const& next)
{
    std::lock_guard<std::mutex> lock(_stateMutex);
    // A whole frame that starts again shows nothing new, and its buffers say that they are done.
    if (!_isDrawing || _isWhole)
        return false;
    _next = next;
    _next->settings = _frame.settings;
    return true;
}

bool HdUsdccNprRenderJob::KeepFrame()
{
    std::lock_guard<std::mutex> lock(_stateMutex);
    if (_isCoarse)
        return false;
    if (!_next)
        return true;
    _next.reset();
    // Not if it was stopped and has not started again yet: the buffers show an older frame then.
    if (_isWhole)
        _SetConverged();
    return true;
}

bool HdUsdccNprRenderJob::WriteSvg(std::string const& path)
{
    if (_frame.width == 0)
    {
        TF_WARN("usdcc NPR: nothing has been rendered yet, so '%s' is not written", path.c_str());
        return false;
    }
    _scene->applyEdits();
    std::string svg;
    return usdcc_npr::renderSvg(*_scene, _next ? *_next : _frame, [] { return false; }, &svg) && WriteFile(path, svg);
}

void HdUsdccNprRenderJob::_WriteAovs()
{
    const size_t pixels = _image.depth.size();
    for (HdRenderPassAovBinding const& binding : _aovBindings)
    {
        auto* buffer = static_cast<HdUsdccNprRenderBuffer*>(binding.renderBuffer);
        if (!buffer)
            continue;
        if (size_t(buffer->GetWidth()) * buffer->GetHeight() == pixels)
        {
            if (std::vector<float> const* lines = FindColor(binding.aovName, _image))
            {
                // Premultiplied, over the clear color: transparent where a host asks for nothing,
                // so that another image can lie underneath.
                const GfVec4f clear = ClearColor(binding.clearValue);
                if (clear == GfVec4f(0.0f))
                {
                    buffer->WriteFloats(lines->data(), 4);
                }
                else
                {
                    std::vector<float> color(pixels * 4);
                    WorkParallelForN(pixels, [&](size_t begin, size_t end) {
                        for (size_t p = begin; p < end; ++p)
                        {
                            const float* line = &(*lines)[p * 4];
                            const float invA = 1.0f - line[3];
                            for (int i = 0; i < 4; ++i)
                                color[p * 4 + size_t(i)] = line[i] + clear[i] * invA;
                        }
                    });
                    buffer->WriteFloats(color.data(), 4);
                }
            }
            else if (binding.aovName == HdAovTokens->depth)
                buffer->WriteFloats(_image.depth.data(), 1);
            else if (binding.aovName == HdAovTokens->primId)
                buffer->WriteInts(_image.primId.data());
            else if (binding.aovName == HdAovTokens->instanceId)
                buffer->WriteInts(_image.instanceId.data());
            else if (binding.aovName == HdAovTokens->elementId)
                buffer->WriteInts(_image.elementId.data());
        }
    }
}

// Also an AOV that is not made here: a host would wait for it for ever.
void HdUsdccNprRenderJob::_SetConverged()
{
    for (HdRenderPassAovBinding const& binding : _aovBindings)
        if (binding.renderBuffer)
            static_cast<HdUsdccNprRenderBuffer*>(binding.renderBuffer)->SetConverged(true);
}

PXR_NAMESPACE_CLOSE_SCOPE
