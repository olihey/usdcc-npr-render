// A Hydra mesh, turned into the line pipeline's.
#pragma once

#include "hydra/lineStyle.h"
#include "core/mesh.h"
#include "core/polygon.h"
#include "core/subdivision.h"
#include "core/surface.h"

#include <pxr/pxr.h>
#include <pxr/imaging/hd/mesh.h>
#include <pxr/imaging/hd/meshTopology.h>

#include <memory>

PXR_NAMESPACE_OPEN_SCOPE

class HdUsdccNprMesh final : public HdMesh
{
public:
    explicit HdUsdccNprMesh(SdfPath const& id);

    HdDirtyBits GetInitialDirtyBitsMask() const override;
    void Sync(HdSceneDelegate* sceneDelegate, HdRenderParam* renderParam, HdDirtyBits* dirtyBits,
              TfToken const& reprToken) override;
    void UpdateRenderTag(HdSceneDelegate* sceneDelegate, HdRenderParam* renderParam) override;
    void Finalize(HdRenderParam* renderParam) override;

protected:
    void _InitRepr(TfToken const& reprToken, HdDirtyBits* dirtyBits) override;
    HdDirtyBits _PropagateDirtyBits(HdDirtyBits bits) const override;

private:
    // Reads what is dirty of the geometry, and builds it if that is not what it was.
    void _SyncGeometry(HdSceneDelegate* sceneDelegate, HdRenderParam* renderParam, HdDirtyBits dirtyBits);
    // Reads the texture coordinates that the materials ask for. False when they are the same as before.
    bool _SyncCoordinates(HdSceneDelegate* sceneDelegate, HdRenderParam* renderParam, HdDirtyBits dirtyBits);
    // Gives them to the corners of the triangles.
    void _PlaceCoordinates(std::vector<GfVec3i> const& corners);
    // Reads where the points are at rest, if there are marks or fur that go by it. False when that is the same as before.
    bool _SyncRest(HdSceneDelegate* sceneDelegate, HdRenderParam* renderParam, HdDirtyBits dirtyBits);
    // Reads what its points say about fur, if it has any. False when that is the same as before.
    bool _SyncFur(HdSceneDelegate* sceneDelegate, HdDirtyBits dirtyBits);
    // False when it is the same as before.
    bool _SetTopology(HdSceneDelegate* sceneDelegate);
    // Reads what is dirty of what says where this is a mirror, and how clear it is.
    void _SyncMirror(HdSceneDelegate* sceneDelegate, HdDirtyBits dirtyBits);
    // Hands the pipeline the kind of geometry this is.
    void _Build(bool sameTopology);
    // Where the mesh was at the times before the frame that the settings ask for, or null if nothing asks or
    // it stands still. `instances` are the places of its instances within an instancer, or null without one.
    std::shared_ptr<const usdcc_npr::Motion> _ReadMotion(HdSceneDelegate* sceneDelegate, HdRenderParam* renderParam,
                                                         GfMatrix4d const& transform,
                                                         std::vector<GfMatrix4d> const* instances);

    // What meshes that are made from the same have between them.
    struct Shared;

    std::shared_ptr<usdcc_npr::Mesh> _mesh;  // the scene's: only ever replaced
    std::shared_ptr<Shared> _shared;   // null for a surface that is not flat faces
    usdcc_npr::Placement _placement;
    // Kept, as Hydra only sends what changed.
    usdcc_npr::MeshInput _input;
    HdMeshTopology _topology;
    usdcc_npr::Polygons _polygons;  // its faces
    struct Coordinates
    {
        TfToken name;
        VtVec2fArray values;
        HdInterpolation interpolation;
        bool isThere = false;  // whether the prim has a primvar with this name, of whatever kind
    };
    std::vector<Coordinates> _coordinates;  // those that its materials ask for
    std::shared_ptr<const usdcc_npr::RoundShape> _shape;  // null unless it was one
    std::shared_ptr<usdcc_npr::SubdivisionTopology> _subdivision;  // null unless it is one
    bool _isBuilt = false;
    bool _hasMarks = false, _hasPaint = false, _hasFur = false;  // as of the last time that it was visible
    bool _isFurRead = false;
    bool _isRestRead = false, _isRestMissed = false;  // whether it was asked for, and could not be told
    usdcc_npr::MirrorSource _mirror;
    std::optional<float> _transmission;  // see usdcc_npr::Placement
    usdcc_npr::StyleBinding _styles;  // of this prim and those above it, not of its instances
    HdUsdccNprMotion _motion;        // what they say about its motion
};

PXR_NAMESPACE_CLOSE_SCOPE
