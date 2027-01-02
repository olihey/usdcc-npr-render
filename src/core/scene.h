// The meshes of a scene and the ray tracing structure over them. Surfaces are never drawn:
// they are here because they hide lines.
#pragma once

#include "core/curvature.h"
#include "core/clearMap.h"
#include "core/colorMap.h"
#include "core/cutOut.h"
#include "core/frame.h"
#include "core/intersection.h"
#include "core/mesh.h"
#include "core/mirror.h"
#include "core/paintOver.h"
#include "core/places.h"
#include "core/strands.h"
#include "core/volume.h"

#include <embree4/rtcore.h>

#include <pxr/base/gf/range3d.h>
#include <pxr/usd/sdf/path.h>

#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace usdcc_npr {

// How many times the bound of the rounding still counts as rounding. The bound adds up the errors
// of one point; a plane goes through three.
constexpr double kRoundingSafety = 2.0;

// How much of what is behind it a part of a mesh lets through.
struct ClearPart
{
    float through = 0.0f;  // everywhere, if there is no map
    std::shared_ptr<const ClearMap> map;
    const pxr::GfVec2f* coordinates = nullptr;  // of the corners of all the mesh's triangles, with a map
    // 2 to the power of it are the values of the map along a unit of the mesh's space, more or less.
    double fineness = 0.0;
    int least = 0;  // the first level of the map that has not too many values on the mesh
};

// The color of a material, linear, for marks and paint. For marks a texture counts with its mean.
struct ColorMaterial
{
    pxr::GfVec3f color = pxr::GfVec3f(1.0f);
    // Null if that color is all. Else it says the color, or nothing if it can't. It is only called when a frame needs it.
    std::function<std::optional<pxr::GfVec3f>()> load;
    std::string key;  // the same for those that say the same
    // The color from place to place, for paint. Null if the material has no texture, or several that can't be looked up
    // together, and then paint has the one color too. What it gives counts as white if it is null.
    std::function<std::shared_ptr<const ColorMap>()> loadMap = nullptr;
    pxr::TfToken coordinates = {};  // the name of those by which the map lies on a mesh
    pxr::GfVec2d fallback{0.0};     // where on the map all of a mesh is that has none
    // What it says to lines in the color of strands: a single color, or else whether `load` has the mean of a texture.
    std::optional<pxr::GfVec3f> ofStrands = {};
    bool hasMean = false;
};

// The color of a part of a mesh.
struct ColorPart
{
    pxr::GfVec3f color = pxr::GfVec3f(1.0f);
    std::shared_ptr<const ColorMap> map;        // null if that color is all
    const pxr::GfVec2f* coordinates = nullptr;  // of the corners of all the mesh's triangles, with a map
};

// One placed mesh.
struct Instance
{
    const Mesh* mesh = nullptr;
    pxr::GfMatrix4d transform;
    int index = 0;  // among the instances of its mesh
    // How far a point may be from where it was meant to be, by the rounding of floats alone.
    double rounding = 0.0;
    int styles = 0;  // of its mesh's
    // The parts of its mesh, the faces without a part first. Null if all of it hides what is behind.
    const std::vector<ClearPart>* clear = nullptr;
    // The same for light, which goes through what is clear also where no lines behind it are asked for.
    const std::vector<ClearPart>* glass = nullptr;
    bool shades = true;  // whether it throws a shadow, for what goes by the light: see Scene::shaded()
    // The colors of the parts of its mesh, in the order of `clear`. Null if all of it is white, or nothing asks.
    const std::vector<ColorPart>* colors = nullptr;
    // 2 to the power of it are the pixels along a unit of the mesh's space where it is closest. Only if one of its
    // parts has a map.
    double pixels = 0.0;
    // The borders of what a texture cuts out of it, or null.
    const CutLines* cut = nullptr;
    const pxr::SdfPath* id = nullptr;  // of its mesh

    pxr::GfVec3d point(int index) const
    {
        return transform.Transform(pxr::GfVec3d(mesh->points()[size_t(index)]));
    }
};

// The part a triangle is of: 0 for the faces without one.
inline size_t partOf(const Instance& instance, int triangle)
{
    const MirrorSource& source = instance.mesh->placement.mirror;
    const int face = instance.mesh->triangleFaces()[size_t(triangle)];
    const bool isPart = source.faceParts && face >= 0 && size_t(face) < source.faceParts->size();
    return isPart ? size_t((*source.faceParts)[size_t(face)] + 1) : 0;
}

// The part a triangle is of, or null if it hides all that is behind it. `parts` are those of the instance for lines or
// for light.
inline const ClearPart* clearPartOf(const Instance& instance, int triangle, const std::vector<ClearPart>* parts)
{
    if (!parts)
        return nullptr;
    const size_t part = partOf(instance, triangle);
    if (part >= parts->size())
        return nullptr;
    const ClearPart& found = (*parts)[part];
    return found.map || found.through > 0.0f ? &found : nullptr;
}
inline const ClearPart* clearPartOf(const Instance& instance, int triangle)
{
    return clearPartOf(instance, triangle, instance.clear);
}

// How bright a linear color is, where white is 1.
inline float luminanceOf(const pxr::GfVec3f& color)
{
    return 0.2126f * color[0] + 0.7152f * color[1] + 0.0722f * color[2];
}

// The color of the part a triangle is of, or null if it is white.
inline const ColorPart* colorPartOf(const Instance& instance, int triangle)
{
    const size_t part = instance.colors ? partOf(instance, triangle) : 0;
    return instance.colors && part < instance.colors->size() ? &(*instance.colors)[part] : nullptr;
}

// The one color of a triangle's material, linear.
inline pxr::GfVec3f colorOf(const Instance& instance, int triangle)
{
    const ColorPart* const part = colorPartOf(instance, triangle);
    return part ? part->color : pxr::GfVec3f(1.0f);
}

// The level of its map that an instance is seen with.
inline int levelOf(const Instance& instance, const ClearPart& part)
{
    return std::max(part.map->levelFor(part.fineness - instance.pixels), part.least);
}

// How much shows through a triangle at a place on it, as the parts of its second and third corner in it.
inline float clearAt(const Instance& instance, int triangle, double second, double third,
                     const std::vector<ClearPart>* parts)
{
    const ClearPart* const part = clearPartOf(instance, triangle, parts);
    if (!part || !part->map)
        return part ? part->through : 0.0f;
    const pxr::GfVec2f* const corners = part->coordinates + 3 * size_t(triangle);
    return part->map->at(pxr::GfVec2d(corners[0]) * (1.0 - second - third) + pxr::GfVec2d(corners[1]) * second +
                             pxr::GfVec2d(corners[2]) * third,
                         levelOf(instance, *part));
}
inline float clearAt(const Instance& instance, int triangle, double second, double third)
{
    return clearAt(instance, triangle, second, third, instance.clear);
}

// Whether a ray meets two planes at one place, as far as a rounding of the points tells: two triangles of one
// surface that it meets at once, where they touch. `onFirst` and `onSecond` are where it meets each.
bool isSameCrossing(const pxr::GfVec3d& onFirst, const pxr::GfVec3d& firstNormal, const pxr::GfVec3d& onSecond,
                    const pxr::GfVec3d& secondNormal, double rounding);

// What a place is seen through from another one.
struct Sight
{
    bool isHidden = false;  // by something that is not clear
    int panes = 0;          // the clear surfaces on the way. One that the way meets where two of its triangles touch is one
    float through = 1.0f;   // what all of them let through of what is behind
};

// A surface that is seen from somewhere. Nothing if `instance` is -1.
struct Seen
{
    int instance = -1, triangle = -1;
    pxr::GfVec3d place{0.0};  // on the triangle, in the world
    bool isBehindClear = false;  // whether something clear is before it, other than a hole
};

// The rounding of an instance of a mesh.
double roundingOf(const Mesh& mesh, const pxr::GfMatrix4d& transform);
// The same for anything with points within these bounds.
double roundingOf(const pxr::GfRange3d& bounds, const pxr::GfMatrix4d& transform);

// How far outside of a frame's window lines are followed, as a part of its size: what is cut off there must not show.
constexpr double kGuard = 1.1;

// The triangles a line lies on, which can't hide it: the two at an edge of a mesh, or one of each of
// two surfaces that meet. A triangle is -1 where there is none, and then its instance is that of the other.
struct Faces
{
    int instance[2];
    int triangle[2];
};

// One placed volume.
struct VolumeInstance
{
    const pxr::SdfPath* id = nullptr;
    const Volume* volume = nullptr;
    const VolumePlacement* placement = nullptr;
    int index = 0;  // among the instances of its volume
};

// One placed set of curves.
struct StrandsInstance
{
    const pxr::SdfPath* id = nullptr;
    const Strands* strands = nullptr;
    const StrandPlacement* placement = nullptr;
    int index = 0;  // among the instances of its curves
    // For lines in the color of their strands: that of all of them, unless each has its own in the placement.
    std::optional<pxr::GfVec3f> color = {};

    // What a line on a strand is drawn with, or nothing for the color of its style.
    std::optional<pxr::GfVec3f> lineColorAt(size_t strand, double along) const;
};

struct LockForms;

class Scene
{
public:
    Scene();
    ~Scene();
    Scene(const Scene&) = delete;
    Scene& operator=(const Scene&) = delete;

    // From any thread, also while the scene is drawn: nothing changes before applyEdits(). From then on
    // the mesh is the scene's. The caller makes a new one to change its geometry, and gives the same one
    // again to place it anew.
    void setMesh(const pxr::SdfPath& id, std::shared_ptr<Mesh> mesh, Placement placement);
    void removeMesh(const pxr::SdfPath& id);
    // The same for smoke, which rays do not meet: it is for whoever draws the scene to look at.
    void setVolume(const pxr::SdfPath& id, std::shared_ptr<const Volume> volume, VolumePlacement placement);
    void removeVolume(const pxr::SdfPath& id);
    // The same for curves: they hide nothing, and whoever draws the scene draws them.
    void setStrands(const pxr::SdfPath& id, std::shared_ptr<const Strands> strands, StrandPlacement placement);
    void removeStrands(const pxr::SdfPath& id);
    void setStyle(const pxr::SdfPath& id, const StyleEdits& style);
    void removeStyle(const pxr::SdfPath& id);
    // Whether what has a material is a mirror where it is flat. Without a word it is none.
    void setMirrorMaterial(const pxr::SdfPath& id, bool isMirror);
    // How much of what is behind a material shows through it, from 0 to 1. Without a word it is nothing.
    void setClearMaterial(const pxr::SdfPath& id, float transmission)
    {
        setClearMaterial(id, {transmission, {}, {}, {}});
    }
    // The same with a map. It lies on a mesh by the coordinates it asks for, and a mesh that has none with that name
    // is all at one place of it.
    void setClearMaterial(const pxr::SdfPath& id, ClearMaterial material);
    // How bright a material is, for marks on what has it. Without a word it is white.
    void setColorMaterial(const pxr::SdfPath& id, ColorMaterial material);
    // Only while nothing draws the scene.
    void applyEdits();
    // Meshes that are in the scene on top of its own, after them, from the next commit() on and until others
    // are given. Each has its placement. Only from the thread that draws the scene.
    void setExtras(std::vector<std::shared_ptr<Mesh>> meshes);

    // Brings the instances and the ray tracing structure up to date: meshes with one of the frame's
    // render tags, or all of them when it has none, and curved surfaces as fine as the frame needs.
    // False when `cancelled` stopped it.
    bool commit(const Frame& frame, const std::function<bool()>& cancelled);

    // As of the last commit(), in the order that the meshes' placements ask for.
    const std::vector<Instance>& instances() const { return _instances; }
    // Those that the frame's render tags show, by their paths.
    const std::vector<VolumeInstance>& volumes() const { return _volumeInstances; }
    // The same for curves.
    const std::vector<StrandsInstance>& strands() const { return _strandInstances; }
    // Of the strokes on them. Only for the thread that draws the scene.
    PlaceBook& places() { return _places; }
    // The painted frame that others follow. Only for the thread that draws the scene.
    PaintingCache& paintings() { return _paintings; }
    // Of the lines that follow the form of its meshes. Only for the thread that draws the scene.
    CurvatureCache& curvatures() const { return _curvatures; }
    // The same of the locks of long hair, for hairFlow.cpp, which makes them. Null at first.
    std::shared_ptr<LockForms>& lockForms() const { return _lockForms; }
    // Around all the instances of meshes, as of the same. Empty without any.
    pxr::GfRange3d bounds() const;
    // How many meshes the last commit() had to build.
    size_t builtCount() const { return _builtCount; }
    // The mirrors that the frame's camera sees, if it asks for lines in them.
    const std::vector<Mirror>& mirrors() const { return _mirrors; }
    // Something to say about the mirrors that are too many for the frame's settings, or nothing.
    const std::string& leftOutMirrors() const { return _leftOutMirrors; }
    // Whether any surface is clear, as of the last commit(). None is unless the frame asks for the lines behind them:
    // without that they hide as all others do.
    bool hasClear() const { return _hasClear; }

    // Finds where the instances that are `wanted` run through each other and through themselves, as of
    // the last commit(). False when `cancelled` stopped it.
    bool intersect(const std::vector<char>& wanted, const std::function<bool()>& cancelled)
    {
        return _intersections.update(_instances, wanted, cancelled);
    }
    // As of the last intersect().
    const std::vector<Meeting>& meetings() const { return _intersections.meetings(); }

    // Null when there is no such style.
    const StyleEdits* findStyle(const pxr::SdfPath& id) const;

    // Whether something lies between `from`, a point on `faces`, and `to`. Those don't count, nor do
    // triangles in whose plane `from` lies, as far as rounding can tell, nor does what is clear.
    bool occluded(const pxr::GfVec3d& from, const pxr::GfVec3d& to, const Faces& faces) const;
    // The same for a way towards a light: what throws no shadow does not count either, and what is clear lets it
    // through also if no lines behind it are asked for. For that some instance has to ask for marks or for fur.
    bool shaded(const pxr::GfVec3d& from, const pxr::GfVec3d& to, const Faces& faces) const;
    // As occluded(), with the clear surfaces on the way.
    Sight sight(const pxr::GfVec3d& from, const pxr::GfVec3d& to, const Faces& faces) const;
    // Which part of the way from one place to another is free of surfaces that are not clear. 1 is all of it.
    double firstHit(const pxr::GfVec3d& from, const pxr::GfVec3d& to) const;
    // Whether that is less than `until`, which is faster to say than what it is.
    bool isHit(const pxr::GfVec3d& from, const pxr::GfVec3d& to, double until = 1.0) const;
    // The surface that is seen first on the way from one place to another. What shows through a clear one is what
    // one sees there: the clear one itself only where nothing is behind it. Where a texture cuts a surface out, it is
    // not there.
    Seen firstSeen(const pxr::GfVec3d& from, const pxr::GfVec3d& to) const;

private:
    struct Entry
    {
        std::shared_ptr<Mesh> mesh;
        RTCScene bvh = nullptr;
        uint64_t builtVersion = 0;
        pxr::SdfPathVector order;  // as its placement says
        pxr::SdfPath id;
        // Its flat parts that mirror, as far as they are known: of which geometry, and which of its parts.
        std::shared_ptr<const Mesh> flatsOf;
        std::vector<char> flatParts;
        std::vector<Flat> flats;
        std::vector<ClearPart> clear, glass;  // see Instance
        std::vector<ColorPart> colors;        // the same
        // The finenesses of its maps, and of which geometry they are.
        uint64_t finenessOf = 0;
        std::vector<std::pair<std::shared_ptr<const ClearMap>, ClearPart>> finenesses;
        // The borders of its cut-outs by the levels of its parts' maps, as of the last commit(), and what they are of.
        std::map<std::vector<CutLevel>, std::shared_ptr<const CutLines>> cuts;
        std::vector<std::pair<std::shared_ptr<const ClearMap>, const pxr::GfVec2f*>> cutsOf;
        uint64_t cutsVersion = 0;
    };

    struct MeshEdit
    {
        std::shared_ptr<Mesh> mesh;  // null to remove it
        Placement placement;
    };

    struct VolumeEntry
    {
        std::shared_ptr<const Volume> volume;  // null in an edit that removes it
        VolumePlacement placement;
    };

    struct StrandsEntry
    {
        std::shared_ptr<const Strands> strands;  // null in an edit that removes it
        StrandPlacement placement;
    };

    void _buildMesh(Entry& entry);
    // Whether something that is not clear lies on a way, as for occluded(), and what is clear there if `sight` is
    // not null. With `isLight` it is something that throws a shadow.
    bool _trace(const pxr::GfVec3d& from, const pxr::GfVec3d& to, const Faces& faces, Sight* sight,
                bool isLight = false) const;
    void _sortMeshes();
    // Whether a mesh's parts mirror: the faces without a part first. Empty if none does.
    std::vector<char> _mirrorParts(const Placement& placement) const;
    // Finds what the frame's camera sees of the mirrors among these meshes, without their triangles.
    void _findMirrors(const std::vector<Entry*>& shown, const Frame& frame);
    // Says which parts of these meshes are clear, if the frame asks for the lines behind them or for marks, whose light
    // goes through. They must be built.
    void _findClear(const std::vector<Entry*>& shown, const Frame& frame);
    // Says which color the parts of those of these meshes have whose marks go by it.
    void _findColors(const std::vector<Entry*>& shown);
    void _findStrandColors();
    // Finds the borders of what is cut out of these meshes, whose instances must be there.
    void _findCutLines(const std::vector<Entry*>& shown);
    // Makes the maps of these materials, unless they are there.
    void _loadMaps(const std::set<pxr::SdfPath>& materials);

    RTCDevice _device = nullptr;
    RTCScene _top = nullptr;
    std::mutex _editMutex;
    std::map<pxr::SdfPath, MeshEdit> _meshEdits;
    std::map<pxr::SdfPath, std::optional<StyleEdits>> _styleEdits;  // none to remove it
    std::map<pxr::SdfPath, VolumeEntry> _volumeEdits, _volumes;
    std::vector<VolumeInstance> _volumeInstances;
    std::map<pxr::SdfPath, StrandsEntry> _strandEdits, _strands;
    std::vector<StrandsInstance> _strandInstances;
    PlaceBook _places;
    PaintingCache _paintings;
    mutable CurvatureCache _curvatures;
    mutable std::shared_ptr<LockForms> _lockForms;
    std::map<pxr::SdfPath, Entry> _meshes;
    std::vector<Entry*> _sorted;  // the same ones
    std::vector<Entry> _extras;
    std::map<pxr::SdfPath, StyleEdits> _styles;
    std::map<pxr::SdfPath, bool> _materialEdits;
    std::set<pxr::SdfPath> _mirrorMaterials;
    std::map<pxr::SdfPath, ClearMaterial> _clearEdits, _clearMaterials;
    std::map<std::string, std::shared_ptr<const ClearMap>> _maps;  // by their keys. Null where nothing shows through
    std::map<pxr::SdfPath, ColorMaterial> _colorEdits, _colorMaterials;
    std::map<std::string, pxr::GfVec3f> _colors;  // by the keys of those that have to be loaded
    std::map<std::string, std::shared_ptr<const ColorMap>> _colorMaps;  // the same. Null where one could not be
    bool _hasClear = false;
    std::vector<Mirror> _mirrors;
    std::string _leftOutMirrors;
    std::vector<Instance> _instances;
    size_t _builtCount = 0;
    uint64_t _commit = 0;  // different for every commit of any scene
    Intersections _intersections;
};

}  // namespace usdcc_npr
