// The frame the render thread works on, and where its result goes.
#pragma once

#include "core/renderer.h"
#include "core/styleFrame.h"
#include "hydra/baseRenderer.h"
#include "hydra/renderProducts.h"

#include <pxr/pxr.h>
#include <pxr/imaging/hd/aov.h>
#include <pxr/imaging/hd/renderThread.h>

#include <atomic>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

PXR_NAMESPACE_OPEN_SCOPE

class HdUsdccNprRenderJob
{
public:
    HdUsdccNprRenderJob(usdcc_npr::Scene* scene, HdUsdccNprBaseRenderer* baseRenderer)
        : _scene(scene), _baseRenderer(baseRenderer)
    {
    }

    // Only while the render thread is stopped. The frame shows the scene with all edits so far.
    void Set(usdcc_npr::Frame const& frame, HdRenderPassAovBindingVector const& aovBindings,
             std::vector<HdUsdccNprSvgFile> const& files, bool isViewport, int sceneVersion = 0,
             int baseSceneVersion = 0, int lineSettingsVersion = 0)
    {
        _frame = frame;
        _aovBindings = aovBindings;
        _files = files;
        _isViewport = isViewport;
        _sceneVersion = sceneVersion;
        _baseSceneVersion = baseSceneVersion;
        _lineSettingsVersion = lineSettingsVersion;
        _scene->applyEdits();
        std::lock_guard<std::mutex> lock(_stateMutex);
        _isDrawing = true;
        _isWhole = false;
        _isCoarse = false;
        _next.reset();
    }

    // For a frame that differs from the one at work by no more than the camera and edits of the scene.
    // Returns false if none is at work, or only one that is whole and starts again. Otherwise that one is
    // finished and shown, but its buffers don't converge, so the host comes back and `next` can be drawn. If
    // each step of a moving camera or of an animation stopped the frame before, none would ever be whole where
    // one takes longer than a step.
    bool FinishBefore(usdcc_npr::Frame const& next);
    // The camera is back where it was, in the same scene: the frame that was set is the last one after all. Returns
    // false if it has to be set again, as it was taken for outdated and some of it is coarse.
    bool KeepFrame();
    // How many rough pictures have been shown before a whole one, or in its place.
    int GetRoughFrames() const { return _roughFrames; }

    // On the render thread. The buffers keep the last image until this one is whole. The files are
    // written before that, so that a host that waits for the image finds them.
    void Run(HdRenderThread* renderThread);

    // Writes the last frame that was asked for. Only while the render thread is stopped.
    bool WriteSvg(std::string const& path);

    // Of the last whole frame.
    usdcc_npr::RenderStats GetStats() const
    {
        std::lock_guard<std::mutex> lock(_statsMutex);
        return _stats;
    }

private:
    void _WriteAovs();
    void _SetConverged();

    struct LinesCacheKey
    {
        int sceneVersion = -1;
        int lineSettingsVersion = -1;
        int width = 0, height = 0;
        pxr::GfRect2i window;
        double fullHeight = 0.0;
        pxr::GfMatrix4d view{0.0}, projection{0.0};
        pxr::TfTokenVector renderTags;
        usdcc_npr::Lens lens;
        std::optional<double> time;
        bool inParts = false;
        bool pickSurfaces = false;
        bool hasPaper = false;

        bool operator==(const LinesCacheKey& o) const
        {
            return sceneVersion == o.sceneVersion && lineSettingsVersion == o.lineSettingsVersion &&
                   width == o.width && height == o.height && window == o.window && fullHeight == o.fullHeight &&
                   view == o.view && projection == o.projection && renderTags == o.renderTags && lens == o.lens &&
                   time == o.time && inParts == o.inParts && pickSurfaces == o.pickSurfaces &&
                   hasPaper == o.hasPaper;
        }
    };

    struct BaseCacheKey
    {
        int baseSceneVersion = -1;
        int width = 0, height = 0;
        pxr::GfRect2i window;
        pxr::GfMatrix4d view{0.0}, projection{0.0};
        pxr::TfTokenVector renderTags;
        int baseSamples = 0;
        bool baseDenoise = false;
        bool baseShowsDome = true;
        int seed = 0;
        bool needLpes = false;

        bool operator==(const BaseCacheKey& o) const
        {
            return baseSceneVersion == o.baseSceneVersion && width == o.width && height == o.height &&
                   window == o.window && view == o.view && projection == o.projection &&
                   renderTags == o.renderTags && baseSamples == o.baseSamples && baseDenoise == o.baseDenoise &&
                   baseShowsDome == o.baseShowsDome && seed == o.seed && needLpes == o.needLpes;
        }
    };

    usdcc_npr::Scene* _scene;
    HdUsdccNprBaseRenderer* _baseRenderer;
    usdcc_npr::Frame _frame;
    HdRenderPassAovBindingVector _aovBindings;
    std::vector<HdUsdccNprSvgFile> _files;
    bool _isViewport = true;
    int _sceneVersion = 0;
    int _baseSceneVersion = 0;
    int _lineSettingsVersion = 0;
    usdcc_npr::Image _image;
    std::optional<double> _paintTook;  // seconds for the last whole picture, if there was paint in it
    usdcc_npr::StyleBuffers _styleBuffers;
    bool _hasLinesCache = false;
    LinesCacheKey _cachedLinesKey;
    usdcc_npr::Image _cachedLinesImage;
    usdcc_npr::RenderStats _cachedLinesStats;
    bool _hasBaseCache = false;
    BaseCacheKey _cachedBaseKey;
    std::atomic<int> _roughFrames{0};
    std::mutex _stateMutex;
    bool _isDrawing = false;
    bool _isWhole = false;  // the buffers show the frame that was set: it may be stopped and start again before
    bool _isCoarse = false;  // the frame that was set was outdated when its lines were there (usdcc_npr::render()),
                             // or there is a rough one only
    std::optional<usdcc_npr::Frame> _next;  // what the frame that was set is outdated by
    mutable std::mutex _statsMutex;
    usdcc_npr::RenderStats _stats;
    // What has been said of them, by the thread that renders.
    std::string _leftOutMirrors, _volumeProblem;
    std::string _paintProblem;
};

PXR_NAMESPACE_CLOSE_SCOPE
