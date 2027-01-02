// One frame: the stages of the pipeline in order.
#pragma once

#include "core/frame.h"
#include "core/scene.h"
#include "core/strandLines.h"
#include "core/tufts.h"
#include "core/volumePaint.h"

#include <functional>
#include <string>

namespace usdcc_npr {

struct RenderStats
{
    size_t instances = 0, segments = 0, strokes = 0;
    size_t built = 0;  // meshes whose triangles are new
    size_t motionLines = 0, multiples = 0;  // pieces of lines behind what moves, and meshes drawn again
    size_t mirrors = 0;  // in the picture that show lines
    std::string leftOutMirrors;  // see Scene
    size_t surfaceMarks = 0;  // strokes on solid surfaces
    StrandStats strands;
    TuftStats tufts;
    VolumeStats volumes;
    bool isPainted = false;  // whether any surface is
    std::string paintProblem;  // why no frame is painted over, or its key is not written
    double seconds = 0.0;
};

// Lays the sheet of paper that a frame shows under a picture. For one whose lines were drawn without it.
void layPaper(const Scene& scene, const Frame& frame, Image* image);

// Renders `scene` into `image`. False when `cancelled` stopped it: the image is of no use then.
//
// `isOutdated` is asked once, in a preview, when the lines are there: whether another frame is wanted already. Then
// the ids and the depth of the surfaces between the lines (Settings::pickSurfaces) come from a few places only. They
// are right to some pixels, in much less time, and the lines are the same.
bool render(Scene& scene, const Frame& frame, const std::function<bool()>& cancelled, Image* image,
            RenderStats* stats, const std::function<bool()>& isOutdated = {});

// The same picture, as large, from one with half as many pixels along each side and without the finest brush of paint: what
// there is to see until render() is done. No line is blurred.
bool renderRough(Scene& scene, const Frame& frame, const std::function<bool()>& cancelled, Image* image, RenderStats* stats);

// The same lines as an SVG document of the frame's window. They are found by clipping, whatever the
// settings say: a file may be enlarged, and nothing about it depends on the size of a pixel then but
// the pieces that stand for curves. There is no smoke in it. False when `cancelled` stopped it.
bool renderSvg(Scene& scene, const Frame& frame, const std::function<bool()>& cancelled, std::string* svg);

}  // namespace usdcc_npr
