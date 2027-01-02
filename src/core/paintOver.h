// One frame that someone has painted over, and how the others follow it. A key file says what was seen at each pixel of that
// frame: which object, where on it, and in which light. So each pixel of another frame finds its place in the painting.
#pragma once

#include "core/frame.h"

#include <pxr/pxr.h>
#include <pxr/base/gf/matrix4d.h>
#include <pxr/base/gf/rect2i.h>
#include <pxr/base/gf/vec3d.h>
#include <pxr/base/gf/vec3f.h>

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace usdcc_npr {

class Scene;

// What is seen in a frame. Rows count from the bottom.
struct PaintKey
{
    struct Object
    {
        std::string path;  // of its mesh
        int instance = 0;  // among those of the mesh
        // How long the axes of its space are in the world, so that what is wide in one and narrow in another counts alike.
        pxr::GfVec3f scale{1.0f};
    };

    int width = 0, height = 0;
    pxr::GfRect2i window;  // the pixels that the projection covers
    pxr::GfMatrix4d view{1.0}, projection{1.0};
    pxr::GfVec3d light{0.0, 1.0, 0.0};  // towards it, in the world
    std::vector<Object> objects;
    // For each pixel: the object or -1, and where on it that is and which way it faces there. Both are of the object at rest,
    // in its own space, and as long as it is in the world.
    std::vector<int> object;
    std::vector<pxr::GfVec3f> place, normal;
    std::vector<float> lit;    // how much of the light it gets, from 0 in the shadow to 1
    std::vector<float> away;    // how far it is from the camera

    size_t size() const { return size_t(width) * size_t(height); }
};

// Finds the key of a frame for a scene that is committed for it. False if `cancelled` says so, from any thread.
bool findPaintKey(const Scene& scene, const Frame& frame, const std::function<bool()>& cancelled, PaintKey* key);

// The key as the bytes of a file, and back. The second one is false for anything else, also if it is damaged.
std::string packPaintKey(const PaintKey& key);
bool unpackPaintKey(const std::string& bytes, PaintKey* key);
// The file is whole, or as it was when something goes wrong, which is false and a problem.
bool writePaintKey(const std::string& path, const PaintKey& key, std::string* problem);

// A painted frame with its key, ready to look places up in.
class Painting;

// Keeps the last one that was asked for, as long as its files stay the same.
class PaintingCache
{
public:
    // Null and a problem if one of the files can't be used. The problem is there every time.
    std::shared_ptr<const Painting> find(const std::string& image, const std::string& key, std::string* problem);

private:
    std::string _image, _key, _problem;
    double _times[2] = {0.0, 0.0};
    std::shared_ptr<const Painting> _painting;
};

// From a picture with the size of the key: four floats a pixel, linear and premultiplied.
std::shared_ptr<const Painting> makePainting(PaintKey key, std::vector<float> color);

// Lays the painting over a picture of a scene that is committed for its frame, and the ids and the depth of what is painted
// with it. Objects that the painted frame does not show stay as they are drawn. False if `cancelled` says so.
bool layPainting(const Scene& scene, const Frame& frame, const Painting& painting, const std::function<bool()>& cancelled,
                 Image* image);

}  // namespace usdcc_npr
