#include "hydra/mesh.h"

#include "hydra/implicitSurfaceSceneIndexPlugin.h"
#include "hydra/instancer.h"
#include "hydra/lineStyle.h"
#include "hydra/points.h"
#include "hydra/renderParam.h"
#include "hydra/renderSettings.h"

#include <pxr/base/arch/hash.h>
#include <pxr/base/tf/hash.h>
#include <pxr/base/tf/staticTokens.h>
#include <pxr/imaging/hd/capsuleSchema.h>
#include <pxr/imaging/hd/coneSchema.h>
#include <pxr/imaging/hd/cylinderSchema.h>
#include <pxr/imaging/hd/extComputationInputComputationSchema.h>
#include <pxr/imaging/hd/extComputationPrimvarSchema.h>
#include <pxr/imaging/hd/extComputationPrimvarsSchema.h>
#include <pxr/imaging/hd/extComputationSchema.h>
#include <pxr/imaging/hd/extComputationUtils.h>
#include <pxr/imaging/hd/meshSchema.h>
#include <pxr/imaging/hd/meshTopologySchema.h>
#include <pxr/imaging/hd/primvarSchema.h>
#include <pxr/imaging/hd/primvarsSchema.h>
#include <pxr/imaging/hd/renderIndex.h>
#include <pxr/imaging/hd/sceneDelegate.h>
#include <pxr/imaging/hd/sceneIndex.h>
#include <pxr/imaging/hd/sphereSchema.h>
#include <pxr/imaging/hd/tokens.h>
#include <pxr/imaging/hd/xformSchema.h>
#include <pxr/imaging/pxOsd/tokens.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>
#include <mutex>
#include <unordered_map>
#include <utility>

PXR_NAMESPACE_OPEN_SCOPE

// Authored edges, each a list of pairs of points.
TF_DEFINE_PRIVATE_TOKENS(_tokens,
                         ((forcedEdges, "npr:forcedEdges"))
                         ((conditionalEdges, "npr:conditionalEdges"))
                         ((suppressedEdges, "npr:suppressedEdges"))
                         // Where the points are at rest, by the names that others have for it.
                         (Pref)
                         (rest)
                         // Whether its flat faces are mirrors, whatever its materials are.
                         ((mirror, "npr:mirror"))
                         // How much of what is behind it shows through, from 0 to 1, whatever its materials are.
                         ((transmission, "npr:transmission"))
                         // What its points say about fur, in the place of what the attributes with these names do.
                         ((furLength, "npr:fur:length"))
                         ((furDirection, "npr:fur:direction"))
                         ((furLift, "npr:fur:lift")));

namespace {

// The edges of a subdivision surface's creases, as pairs of points.
std::vector<int> CreasePairs(PxOsdSubdivTags const& tags)
{
    std::vector<int> pairs;
    const VtIntArray indices = tags.GetCreaseIndices();
    const VtIntArray lengths = tags.GetCreaseLengths();
    const VtFloatArray weights = tags.GetCreaseWeights();
    // One weight a crease, or one for each of its edges.
    const bool perCrease = weights.size() == lengths.size();
    size_t start = 0, edge = 0;
    for (size_t c = 0; c < lengths.size(); ++c)
    {
        const size_t length = size_t(std::max(lengths[c], 0));
        for (size_t i = 0; i + 1 < length && start + i + 1 < indices.size(); ++i, ++edge)
        {
            const size_t weight = perCrease ? c : edge;
            if (weight < weights.size() && weights[weight] > 0.0f)
            {
                pairs.push_back(indices[start + i]);
                pairs.push_back(indices[start + i + 1]);
            }
        }
        start += length;
    }
    return pairs;
}

double Read(HdDoubleDataSourceHandle const& source, double fallback)
{
    return source ? source->GetTypedValue(0.0f) : fallback;
}

// The sphere, cylinder, cone or capsule a prim is, or null.
std::shared_ptr<const usdcc_npr::RoundShape> ReadRoundShape(HdRenderIndex const& index, SdfPath const& id)
{
    using Shape = usdcc_npr::RoundShape;
    const HdSceneIndexBaseRefPtr scene = index.GetTerminalSceneIndex();
    HdContainerDataSourceHandle const prim = scene ? scene->GetPrim(id).dataSource : nullptr;
    HdContainerDataSourceHandle const parent =
        prim ? HdContainerDataSource::Cast(prim->Get(HdUsdccNprShapeTokens->roundShape)) : nullptr;
    if (!parent)
        return nullptr;
    const auto axis = [](HdTokenDataSourceHandle const& source) {
        const TfToken name = source ? source->GetTypedValue(0.0f) : TfToken();
        return name == HdCylinderSchemaTokens->X ? 0 : name == HdCylinderSchemaTokens->Y ? 1 : 2;
    };
    if (const auto sphere = HdSphereSchema::GetFromParent(parent))
    {
        const double radius = Read(sphere.GetRadius(), 1.0);
        return std::make_shared<Shape>(Shape::Kind::kSphere, 2, 2.0 * radius, radius, radius);
    }
    if (const auto cone = HdConeSchema::GetFromParent(parent))
        return std::make_shared<Shape>(Shape::Kind::kCylinder, axis(cone.GetAxis()), Read(cone.GetHeight(), 2.0),
                                       Read(cone.GetRadius(), 1.0), 0.0);
    // These two have either one radius or two.
    const auto taper = [&](auto const& shape, Shape::Kind kind, double fallback) {
        const double radius = Read(shape.GetRadius(), fallback);
        return std::make_shared<Shape>(kind, axis(shape.GetAxis()), Read(shape.GetHeight(), 2.0 * fallback),
                                       Read(shape.GetRadiusBottom(), radius), Read(shape.GetRadiusTop(), radius));
    };
    if (const auto cylinder = HdCylinderSchema::GetFromParent(parent))
        return taper(cylinder, Shape::Kind::kCylinder, 1.0);
    if (const auto capsule = HdCapsuleSchema::GetFromParent(parent))
        return taper(capsule, Shape::Kind::kCapsule, 0.5);
    return nullptr;
}

// The value at a time, of samples that have one at least: the one of that time, or one between its neighbours.
template <class T, unsigned capacity>
T At(HdTimeSampleArray<T, capacity> const& samples, float time)
{
    for (size_t i = 0; i < samples.count; ++i)
        if (std::abs(samples.times[i] - time) < 1e-4f)
            return samples.values[i];
    return samples.count == 1 ? samples.values[0] : samples.Resample(time);
}

// Where a prim is at a time before the frame, in frames from it. Hydra's samples are those a stage has, and
// between two of them a prim that turns would go straight. The scene itself knows where it is at any time.
GfMatrix4d ReadTransformAt(HdSceneDelegate* sceneDelegate, SdfPath const& id, float time, GfMatrix4d const& now)
{
    const HdSceneIndexBaseRefPtr scene = sceneDelegate->GetRenderIndex().GetTerminalSceneIndex();
    if (HdContainerDataSourceHandle const prim = scene ? scene->GetPrim(id).dataSource : nullptr)
        if (HdMatrixDataSourceHandle const matrix = HdXformSchema::GetFromParent(prim).GetMatrix())
            return matrix->GetTypedValue(time);
    HdTimeSampleArray<GfMatrix4d, 4> samples;
    sceneDelegate->SampleTransform(id, time, time, &samples);
    return samples.count > 0 ? At(samples, time) : now;
}

// The points of a mesh at the times between one before the frame, in frames from it, and the frame: as many
// samples as the scene has there. None if they never change. Those of a skeleton come from a computation, which
// runs once for each time the skeleton has a pose at.
using PointSamples = HdTimeSampleArray<VtValue, 8>;
constexpr size_t kMostSamples = 256;

PointSamples SamplePoints(HdSceneDelegate* sceneDelegate, SdfPath const& id, float start)
{
    PointSamples samples;
    for (HdExtComputationPrimvarDescriptor const& primvar :
         sceneDelegate->GetExtComputationPrimvarDescriptors(id, HdInterpolationVertex))
    {
        if (primvar.name != HdTokens->points)
            continue;
        HdExtComputationUtils::SampledValueStore<8> values;
        HdExtComputationUtils::SampleComputedPrimvarValues<8>({primvar}, sceneDelegate, start, 0.0f, kMostSamples,
                                                              &values);
        const auto points = values.find(HdTokens->points);
        return points != values.end() ? points->second : samples;
    }
    sceneDelegate->SamplePrimvar(id, HdTokens->points, start, 0.0f, &samples);
    if (samples.count <= 1)
        samples.Resize(0);
    return samples;
}

// For each of the joints that are named and that the mesh follows: how much each of its points follows the
// joint or one below it, as a skeleton binds them.
std::vector<std::vector<float>> ReadParts(HdSceneDelegate* sceneDelegate, SdfPath const& id,
                                          VtTokenArray const& names, size_t pointCount)
{
    static const TfToken skelBinding("skelBinding"), joints("joints"), skeleton("skeleton");
    static const TfToken jointIndices("skel:jointIndices"), jointWeights("skel:jointWeights");
    std::vector<std::vector<float>> parts;
    const HdSceneIndexBaseRefPtr scene = sceneDelegate->GetRenderIndex().GetTerminalSceneIndex();
    HdContainerDataSourceHandle const prim = scene ? scene->GetPrim(id).dataSource : nullptr;
    HdContainerDataSourceHandle const binding = prim ? HdContainerDataSource::Cast(prim->Get(skelBinding)) : nullptr;
    if (!binding || names.empty() || pointCount == 0)
        return parts;
    const auto read = [](HdContainerDataSourceHandle const& from, TfToken const& name) {
        auto const source = from ? HdSampledDataSource::Cast(from->Get(name)) : nullptr;
        return source ? source->GetValue(0.0f) : VtValue();
    };
    // The mesh may name the joints it is bound to. Otherwise they are the skeleton's.
    VtTokenArray order = read(binding, joints).GetWithDefault<VtTokenArray>();
    if (order.empty())
    {
        const SdfPath path = read(binding, skeleton).GetWithDefault<SdfPath>();
        HdContainerDataSourceHandle const bound = path.IsEmpty() ? nullptr : scene->GetPrim(path).dataSource;
        order = read(bound ? HdContainerDataSource::Cast(bound->Get(skeleton)) : nullptr, joints)
                    .GetWithDefault<VtTokenArray>();
    }
    const VtIntArray indices = sceneDelegate->Get(id, jointIndices).GetWithDefault<VtIntArray>();
    const VtFloatArray weights = sceneDelegate->Get(id, jointWeights).GetWithDefault<VtFloatArray>();
    if (order.empty() || indices.empty() || indices.size() != weights.size())
        return parts;
    // As many for each point, or the same ones for all of them.
    const bool perPoint = indices.size() % pointCount == 0;
    const size_t each = perPoint ? indices.size() / pointCount : indices.size();
    for (TfToken const& name : names)
    {
        // A joint is named by its path within the skeleton.
        const std::string within = "/" + name.GetString() + "/";
        std::vector<char> follows;
        for (TfToken const& joint : order)
            follows.push_back(("/" + joint.GetString() + "/").find(within) != std::string::npos);
        std::vector<float> part(pointCount, 0.0f);
        bool any = false;
        for (size_t p = 0; p < pointCount; ++p)
            for (size_t k = 0; k < each; ++k)
            {
                const size_t at = (perPoint ? p * each : 0) + k;
                const int joint = indices[at];
                if (joint < 0 || size_t(joint) >= follows.size() || !follows[size_t(joint)] || !(weights[at] > 0.0f))
                    continue;
                part[p] += weights[at];
                any = true;
            }
        if (any)
            parts.push_back(std::move(part));
    }
    return parts;
}

}  // namespace

HdUsdccNprMesh::HdUsdccNprMesh(SdfPath const& id) : HdMesh(id) {}

HdDirtyBits HdUsdccNprMesh::GetInitialDirtyBitsMask() const
{
    return HdChangeTracker::Clean | HdChangeTracker::InitRepr | HdChangeTracker::DirtyPoints |
           HdChangeTracker::DirtyTopology | HdChangeTracker::DirtyTransform | HdChangeTracker::DirtyVisibility |
           HdChangeTracker::DirtyPrimvar | HdChangeTracker::DirtySubdivTags | HdChangeTracker::DirtyInstancer |
           HdChangeTracker::DirtyInstanceIndex | HdChangeTracker::DirtyPrimID | HdChangeTracker::DirtyRenderTag |
           HdChangeTracker::DirtyMaterialId | HdChangeTracker::DirtyDoubleSided;
}

void HdUsdccNprMesh::_InitRepr(TfToken const&, HdDirtyBits*) {}

HdDirtyBits HdUsdccNprMesh::_PropagateDirtyBits(HdDirtyBits bits) const
{
    return bits;
}

bool HdUsdccNprMesh::_SetTopology(HdSceneDelegate* sceneDelegate)
{
    HdMeshTopology topology = GetMeshTopology(sceneDelegate);
    topology.SetSubdivTags(GetSubdivTags(sceneDelegate));
    if (topology == _topology)
        return false;
    _topology = topology;

    _polygons.counts = topology.GetFaceVertexCounts();
    _polygons.indices = topology.GetFaceVertexIndices();
    _polygons.holes = topology.GetHoleIndices();
    _polygons.leftHanded = topology.GetOrientation() == HdTokens->leftHanded;

    _input.faceParts.clear();
    HdGeomSubsets const& subsets = topology.GetGeomSubsets();
    if (!subsets.empty())
        _input.faceParts.assign(size_t(topology.GetNumFaces()), -1);
    for (size_t s = 0; s < subsets.size(); ++s)
        for (const int face : subsets[s].indices)
            if (face >= 0 && size_t(face) < _input.faceParts.size())
                _input.faceParts[size_t(face)] = int(s);
    // Only some of the subsets may have a material of their own.
    std::vector<int> withMaterial(_input.faceParts.size(), -1);
    _mirror.partMaterials.clear();
    for (HdGeomSubset const& subset : subsets)
    {
        if (subset.materialId.IsEmpty())
            continue;
        for (const int face : subset.indices)
            if (face >= 0 && size_t(face) < withMaterial.size())
                withMaterial[size_t(face)] = int(_mirror.partMaterials.size());
        _mirror.partMaterials.push_back(subset.materialId);
    }
    _mirror.faceParts = _mirror.partMaterials.empty()
                            ? nullptr
                            : std::make_shared<const std::vector<int>>(std::move(withMaterial));

    const TfToken scheme = topology.GetScheme();
    _input.smooth = scheme == PxOsdOpenSubdivTokens->catmullClark || scheme == PxOsdOpenSubdivTokens->loop;
    _input.sharpPairs.clear();
    if (_input.smooth)
        _input.sharpPairs = CreasePairs(topology.GetSubdivTags());
    return true;
}

// A scene of many parts has the same part many times, and often as meshes of their own, not as instances. Those
// have one geometry between them, and so one of all that is made for it.
struct HdUsdccNprMesh::Shared
{
    // All that the geometry of a mesh of flat faces is made from.
    struct Source
    {
        VtVec3fArray points, rest;
        usdcc_npr::Polygons polygons;
        std::vector<int> faceParts, sharpPairs;
        VtIntArray forcedPairs, conditionalPairs, suppressedPairs;
        bool smooth = false;
        std::vector<Coordinates> coordinates;
        usdcc_npr::FurValues fur;

        bool operator==(Source const& other) const
        {
            // An array that two prims have from one file is the same without a look at what is in it.
            return smooth == other.smooth && polygons.leftHanded == other.polygons.leftHanded &&
                   points == other.points && rest == other.rest && fur == other.fur &&
                   polygons.counts == other.polygons.counts &&
                   polygons.indices == other.polygons.indices && polygons.holes == other.polygons.holes &&
                   faceParts == other.faceParts && sharpPairs == other.sharpPairs &&
                   forcedPairs == other.forcedPairs && conditionalPairs == other.conditionalPairs &&
                   suppressedPairs == other.suppressedPairs &&
                   std::equal(coordinates.begin(), coordinates.end(), other.coordinates.begin(),
                              other.coordinates.end(), [](Coordinates const& a, Coordinates const& b) {
                                  return a.name == b.name && a.interpolation == b.interpolation &&
                                         a.isThere == b.isThere && a.values == b.values;
                              });
        }

        size_t Hash() const
        {
            const auto bytes = [](const auto* data, size_t count) {
                return count ? ArchHash64(reinterpret_cast<const char*>(data), count * sizeof(*data)) : count;
            };
            size_t hash = TfHash::Combine(
                smooth, polygons.leftHanded, points.size(), bytes(points.cdata(), points.size()),
                rest.size(), bytes(rest.cdata(), rest.size()),
                polygons.counts.size(), bytes(polygons.counts.cdata(), polygons.counts.size()),
                bytes(polygons.indices.cdata(), polygons.indices.size()),
                bytes(polygons.holes.cdata(), polygons.holes.size()), bytes(faceParts.data(), faceParts.size()),
                bytes(sharpPairs.data(), sharpPairs.size()), bytes(forcedPairs.cdata(), forcedPairs.size()),
                bytes(conditionalPairs.cdata(), conditionalPairs.size()),
                bytes(suppressedPairs.cdata(), suppressedPairs.size()),
                bytes(fur.directions.cdata(), fur.directions.size()), bytes(fur.shapes.cdata(), fur.shapes.size()),
                fur.hasLength, fur.hasLift);
            for (Coordinates const& one : coordinates)
                hash = TfHash::Combine(hash, one.name, int(one.interpolation), one.isThere, one.values.size(),
                                       bytes(one.values.cdata(), one.values.size()));
            return hash;
        }
    };

    Source source;
    std::once_flag once;  // for the first mesh, which makes what follows
    std::shared_ptr<const usdcc_npr::Geometry> geometry;
    VtVec3iArray triangles;
    std::vector<int> triangleFaces;

    // The one of the meshes that are made from this, which lives as long as one of them has it.
    static std::shared_ptr<Shared> Find(Source&& source)
    {
        static std::mutex mutex;
        static std::unordered_multimap<size_t, std::weak_ptr<Shared>> known;
        static size_t sweptSize = 0;
        const size_t hash = source.Hash();
        // Compared without the lock, as it may take long. They are held, so that none comes back as another.
        std::vector<std::shared_ptr<Shared>> compared;
        for (;;)
        {
            std::vector<std::shared_ptr<Shared>> candidates;
            {
                const std::lock_guard<std::mutex> lock(mutex);
                const auto range = known.equal_range(hash);
                for (auto it = range.first; it != range.second; ++it)
                    if (std::shared_ptr<Shared> candidate = it->second.lock();
                        candidate && std::find(compared.begin(), compared.end(), candidate) == compared.end())
                        candidates.push_back(std::move(candidate));
                if (candidates.empty())
                {
                    // Those that no mesh has any more go when there are as many of them as others.
                    if (known.size() > 2 * sweptSize + 64)
                    {
                        for (auto it = known.begin(); it != known.end();)
                            it = it->second.expired() ? known.erase(it) : std::next(it);
                        sweptSize = known.size();
                    }
                    const std::shared_ptr<Shared> made = std::make_shared<Shared>();
                    made->source = std::move(source);
                    known.emplace(hash, made);
                    return made;
                }
            }
            for (std::shared_ptr<Shared>& candidate : candidates)
            {
                if (candidate->source == source)
                    return candidate;
                compared.push_back(std::move(candidate));
            }
        }
    }
};

void HdUsdccNprMesh::_Build(bool sameTopology)
{
    // The one before may be at work in a frame that is still being drawn.
    _mesh = std::make_shared<usdcc_npr::Mesh>();
    _shared = nullptr;
    if (_shape)
    {
        _mesh->setSurface(_shape);
        return;
    }
    // Which points are at one place may change with the points, but not in a mesh that is only posed.
    if (!sameTopology)
        _subdivision = nullptr;
    const auto triangulate = [this] {
        // Not by HdMeshUtil: it makes fans, which cover the bays of a face and lose sides on a line.
        std::vector<GfVec3i> corners;
        usdcc_npr::triangulate(_polygons, _input.points, &_input.triangles, &_input.triangleFaces,
                               _coordinates.empty() ? nullptr : &corners);
        _PlaceCoordinates(corners);
    };
    if (_input.smooth)
    {
        triangulate();
        if (!_subdivision && !_input.points.empty())
            _subdivision = usdcc_npr::SubdivisionTopology::create(_topology.GetPxOsdMeshTopology(), _input);
        // A surface has triangles of its own for each frame that looks at it from elsewhere.
        if (_subdivision && _subdivision->pointCount() <= _input.points.size())
        {
            _mesh->setSurface(std::make_shared<usdcc_npr::Subdivision>(_subdivision, _input));
            return;
        }
    }
    _shared = Shared::Find({_input.points, _input.rest, _polygons, _input.faceParts, _input.sharpPairs, _input.forcedPairs,
                            _input.conditionalPairs, _input.suppressedPairs, _input.smooth, _coordinates, _input.fur});
    bool isFirst = false;
    std::call_once(_shared->once, [&] {
        isFirst = true;
        if (!_input.smooth)
            triangulate();
        _shared->geometry = std::make_shared<const usdcc_npr::Geometry>(_input);
        _shared->triangles = _input.triangles;
        _shared->triangleFaces = _input.triangleFaces;
    });
    _mesh->setGeometry(_shared->geometry);
    if (isFirst)
        return;
    // As the first one has them, and of the arrays the very same, so that there is one of each.
    _input.points = _shared->source.points;
    _polygons = _shared->source.polygons;
    _input.triangles = _shared->triangles;
    _input.triangleFaces = _shared->triangleFaces;
    // Only for the geometry, which is made.
    _input.coordinates.clear();
}

bool HdUsdccNprMesh::_SyncCoordinates(HdSceneDelegate* sceneDelegate, HdRenderParam* renderParam, HdDirtyBits dirtyBits)
{
    SdfPath const& id = GetId();
    HdUsdccNprRenderParam* const param = static_cast<HdUsdccNprRenderParam*>(renderParam);
    std::vector<TfToken> names;
    const auto ask = [&](SdfPath const& material) {
        HdUsdccNprRenderParam::Coordinates const asked = param->GetCoordinates(material);
        for (TfToken const& name : {asked.clear, _hasPaint ? asked.color : TfToken()})
            if (!name.IsEmpty() && std::find(names.begin(), names.end(), name) == names.end())
                names.push_back(name);
    };
    // A round shape has none that go with its triangles.
    if (!_shape)
    {
        ask(_mirror.material);
        for (SdfPath const& material : _mirror.partMaterials)
            ask(material);
    }
    const bool isSame = names.size() == _coordinates.size() &&
                        std::equal(names.begin(), names.end(), _coordinates.begin(),
                                   [](TfToken const& name, Coordinates const& had) { return name == had.name; });
    if (isSame && std::none_of(names.begin(), names.end(), [&](TfToken const& name) {
            return HdChangeTracker::IsPrimvarDirty(dirtyBits, id, name);
        }))
        return false;
    std::vector<Coordinates> read;
    for (TfToken const& name : names)
    {
        Coordinates found{name, {}, HdInterpolationConstant, false};
        for (const HdInterpolation interpolation : {HdInterpolationFaceVarying, HdInterpolationVertex,
                                                    HdInterpolationVarying, HdInterpolationUniform,
                                                    HdInterpolationConstant})
            for (HdPrimvarDescriptor const& primvar : sceneDelegate->GetPrimvarDescriptors(id, interpolation))
                if (primvar.name == name && found.values.empty())
                {
                    VtValue const value = sceneDelegate->Get(id, name);
                    found.isThere = true;
                    found.interpolation = interpolation;
                    found.values = value.IsHolding<GfVec2f>() ? VtVec2fArray(1, value.UncheckedGet<GfVec2f>())
                                                              : value.GetWithDefault<VtVec2fArray>();
                }
        read.push_back(std::move(found));
    }
    const bool isEqual = isSame && std::equal(read.begin(), read.end(), _coordinates.begin(),
                                              [](Coordinates const& a, Coordinates const& b) {
                                                  return a.interpolation == b.interpolation &&
                                                         a.isThere == b.isThere && a.values == b.values;
                                              });
    _coordinates = std::move(read);
    return !isEqual;
}

bool HdUsdccNprMesh::_SyncRest(HdSceneDelegate* sceneDelegate, HdRenderParam* renderParam, HdDirtyBits dirtyBits)
{
    SdfPath const& id = GetId();
    // Something round only gets larger or smaller.
    const bool isShown = static_cast<HdUsdccNprRenderParam*>(renderParam)->IsRestShown();
    const bool isWanted = (_hasMarks || _hasFur || isShown) && !_shape;
    if (isWanted == _isRestRead && !(isWanted && (HdChangeTracker::IsTopologyDirty(dirtyBits, id) ||
                                                  HdChangeTracker::IsPrimvarDirty(dirtyBits, id, HdTokens->points) ||
                                                  HdChangeTracker::IsPrimvarDirty(dirtyBits, id, _tokens->Pref) ||
                                                  HdChangeTracker::IsPrimvarDirty(dirtyBits, id, _tokens->rest))))
        return false;
    _isRestRead = isWanted;
    VtVec3fArray rest;
    if (isWanted)
    {
        const bool wasMissed = _isRestMissed;
        rest = HdUsdccNprReadRest(sceneDelegate->GetRenderIndex(), id, _input.points, &_isRestMissed);
        if (_isRestMissed && !wasMissed)
            TF_WARN("usdcc NPR: the marks, the fur or the painting on <%s> do not stay in place while it changes its shape: its faces "
                    "change, and it has no primvar Pref or rest with its points at rest", id.GetText());
    }
    if (rest == _input.points)
        rest.clear();
    if (rest == _input.rest)
        return false;
    _input.rest = std::move(rest);
    return true;
}

bool HdUsdccNprMesh::_SyncFur(HdSceneDelegate* sceneDelegate, HdDirtyBits dirtyBits)
{
    SdfPath const& id = GetId();
    // The points of something round are not its own.
    const bool isWanted = _hasFur && !_shape;
    const std::array<TfToken, 3> names = {_tokens->furLength, _tokens->furDirection, _tokens->furLift};
    const bool isDirty = HdChangeTracker::IsTopologyDirty(dirtyBits, id) ||
                         HdChangeTracker::IsPrimvarDirty(dirtyBits, id, HdTokens->points) ||
                         std::any_of(names.begin(), names.end(), [&](TfToken const& name) {
                             return HdChangeTracker::IsPrimvarDirty(dirtyBits, id, name);
                         });
    if (isWanted == _isFurRead && !(isWanted && isDirty))
        return false;
    _isFurRead = isWanted;

    usdcc_npr::FurValues fur;
    const size_t pointCount = _input.points.size();
    // One value for each point. Empty if the mesh does not say it, or not for all of them.
    const auto read = [&](TfToken const& name, auto none) {
        using T = decltype(none);
        VtArray<T> each;
        for (const HdInterpolation interpolation : {HdInterpolationVertex, HdInterpolationVarying, HdInterpolationFaceVarying,
                                                    HdInterpolationUniform, HdInterpolationConstant})
            for (HdPrimvarDescriptor const& primvar : sceneDelegate->GetPrimvarDescriptors(id, interpolation))
            {
                if (primvar.name != name)
                    continue;
                VtValue const value = sceneDelegate->Get(id, name);
                VtArray<T> const said = value.CanCast<T>() ? VtArray<T>(1, VtValue::Cast<T>(value).template Get<T>())
                                                           : VtValue::Cast<VtArray<T>>(value).template GetWithDefault<VtArray<T>>();
                const bool isOfFaces = interpolation == HdInterpolationUniform;
                if (interpolation == HdInterpolationConstant && !said.empty())
                    each.assign(pointCount, said[0]);
                else if ((interpolation == HdInterpolationVertex || interpolation == HdInterpolationVarying) &&
                         said.size() >= pointCount)
                    each.assign(said.cbegin(), said.cbegin() + std::ptrdiff_t(pointCount));
                else if (said.size() >= (isOfFaces ? _polygons.counts.size() : _polygons.indices.size()) &&
                         (isOfFaces || interpolation == HdInterpolationFaceVarying))
                {
                    // The mean of those that meet at a point.
                    each.assign(pointCount, none);
                    std::vector<int> counts(pointCount, 0);
                    T* const sums = each.data();
                    size_t corner = 0;
                    for (size_t face = 0; face < _polygons.counts.size(); ++face)
                        for (int i = 0; i < _polygons.counts.cdata()[face] && corner < _polygons.indices.size(); ++i, ++corner)
                            if (const int point = _polygons.indices.cdata()[corner]; point >= 0 && size_t(point) < pointCount)
                            {
                                sums[point] += said.cdata()[isOfFaces ? face : corner];
                                ++counts[size_t(point)];
                            }
                    for (size_t p = 0; p < pointCount; ++p)
                        sums[p] /= float(std::max(counts[p], 1));
                }
                else
                    TF_WARN("usdcc NPR: <%s> has not as many primvars:%s as it needs", id.GetText(), name.GetText());
                return each;
            }
        return each;
    };
    if (isWanted && pointCount > 0)
    {
        fur.directions = read(_tokens->furDirection, GfVec3f(0.0f));
        const VtFloatArray lengths = read(_tokens->furLength, 0.0f), lifts = read(_tokens->furLift, 0.0f);
        fur.hasLength = !lengths.empty();
        fur.hasLift = !lifts.empty();
        if (fur.hasLength || fur.hasLift)
        {
            fur.shapes.resize(pointCount);
            GfVec3f* const shapes = fur.shapes.data();
            for (size_t p = 0; p < pointCount; ++p)
                shapes[p] = GfVec3f(fur.hasLength ? lengths.cdata()[p] : 0.0f, fur.hasLift ? lifts.cdata()[p] : 0.0f, 0.0f);
        }
    }
    if (fur == _input.fur)
        return false;
    _input.fur = std::move(fur);
    return true;
}

void HdUsdccNprMesh::_PlaceCoordinates(std::vector<GfVec3i> const& corners)
{
    _input.coordinates.clear();
    _input.absentCoordinates.clear();
    for (Coordinates const& from : _coordinates)
    {
        // The prim has none: not the same as some that can't be read, which hide what is behind.
        if (!from.isThere)
        {
            _input.absentCoordinates.push_back(from.name);
            continue;
        }
        usdcc_npr::TextureCoordinates to;
        to.name = from.name;
        const auto valueOf = [&](int corner, int point, int face) {
            const int at = from.interpolation == HdInterpolationFaceVarying ? corner
                           : from.interpolation == HdInterpolationUniform   ? face
                           : from.interpolation == HdInterpolationConstant  ? 0
                                                                            : point;
            return at >= 0 && size_t(at) < from.values.size() ? from.values.cdata()[at] : GfVec2f(NAN);
        };
        for (size_t t = 0; t < corners.size(); ++t)
            for (int i = 0; i < 3; ++i)
                to.corners.push_back(
                    valueOf(corners[t][i], _input.triangles.cdata()[t][i], _input.triangleFaces[t]));
        if (_input.smooth)
        {
            int begin = 0;
            for (size_t face = 0; face < _polygons.counts.size(); ++face)
            {
                const int count = _polygons.counts.cdata()[face];
                if (count < 0 || size_t(begin + count) > _polygons.indices.size())
                    break;
                for (int i = 0; i < count; ++i)
                {
                    const int corner = begin + (_polygons.leftHanded && i > 0 ? count - i : i);
                    to.faceCorners.push_back(valueOf(corner, _polygons.indices.cdata()[corner], int(face)));
                }
                begin += count;
            }
        }
        // It has none, or too few.
        if (std::any_of(to.corners.begin(), to.corners.end(), [](GfVec2f const& at) { return std::isnan(at[0]); }))
            continue;
        _input.coordinates.push_back(std::move(to));
    }
}

// Hydra marks all of a prim as dirty when anything above it is composed again, such as for a reference
// to another line style. Building the geometry takes far longer than comparing it.
void HdUsdccNprMesh::_SyncGeometry(HdSceneDelegate* sceneDelegate, HdRenderParam* renderParam, HdDirtyBits dirtyBits)
{
    SdfPath const& id = GetId();
    const bool isTopologyDirty =
        HdChangeTracker::IsTopologyDirty(dirtyBits, id) || HdChangeTracker::IsSubdivTagsDirty(dirtyBits, id);
    const bool arePointsDirty = HdChangeTracker::IsPrimvarDirty(dirtyBits, id, HdTokens->points);
    bool hasChanged = !_isBuilt, sameTopology = !isTopologyDirty;
    if (isTopologyDirty && _SetTopology(sceneDelegate))
        hasChanged = true;
    if (arePointsDirty)
    {
        VtVec3fArray points = HdUsdccNprReadPoints(sceneDelegate, id);
        if (points != _input.points)
        {
            _input.points = std::move(points);
            hasChanged = true;
        }
    }
    const auto readPairs = [&](TfToken const& name, VtIntArray* pairs) {
        if (!HdChangeTracker::IsPrimvarDirty(dirtyBits, id, name))
            return;
        VtIntArray value = sceneDelegate->Get(id, name).GetWithDefault<VtIntArray>();
        if (value == *pairs)
            return;
        *pairs = std::move(value);
        hasChanged = true;
        sameTopology = false;
    };
    readPairs(_tokens->forcedEdges, &_input.forcedPairs);
    readPairs(_tokens->conditionalEdges, &_input.conditionalPairs);
    readPairs(_tokens->suppressedEdges, &_input.suppressedPairs);
    if (isTopologyDirty || arePointsDirty)
    {
        // A scene index made a mesh of what was a round shape, with few sides. The shape is still there.
        const std::shared_ptr<const usdcc_npr::RoundShape> shape = ReadRoundShape(sceneDelegate->GetRenderIndex(), id);
        if (bool(shape) != bool(_shape) || (shape && !(*shape == *_shape)))
            hasChanged = true;
        _shape = shape;
    }
    if (_SyncCoordinates(sceneDelegate, renderParam, dirtyBits))
        hasChanged = true;
    if (_SyncRest(sceneDelegate, renderParam, dirtyBits))
        hasChanged = true;
    if (_SyncFur(sceneDelegate, dirtyBits))
        hasChanged = true;
    if (!hasChanged)
        return;
    _Build(sameTopology);
    _isBuilt = true;
}

std::shared_ptr<const usdcc_npr::Motion> HdUsdccNprMesh::_ReadMotion(HdSceneDelegate* sceneDelegate,
                                                                     HdRenderParam* renderParam,
                                                                     GfMatrix4d const& transform,
                                                                     std::vector<GfMatrix4d> const* instances)
{
    SdfPath const& id = GetId();
    HdRenderIndex& index = sceneDelegate->GetRenderIndex();
    const usdcc_npr::MotionSettings settings = HdUsdccNprReadMotionSampling(*index.GetRenderDelegate(), index);
    static_cast<HdUsdccNprRenderParam*>(renderParam)->SetSampling(HdUsdccNprRenderParam::SamplingOf(settings));
    if (_motion.kind.value_or(settings.kind) == usdcc_npr::MotionKind::kNone)
        return nullptr;
    const std::shared_ptr<usdcc_npr::Motion> motion = std::make_shared<usdcc_npr::Motion>();
    motion->kind = _motion.kind;
    motion->figure = _motion.figure;
    motion->step = settings.step();
    motion->byParts = !_motion.joints.empty();
    const int steps = settings.steps();
    const auto timeOf = [&](int step) { return float(-step * motion->step); };

    HdTimeSampleArray<GfMatrix4d, 4> placed;
    sceneDelegate->SampleTransform(id, timeOf(steps), 0.0f, &placed);
    const bool isPlacedAnew = placed.count > 1;
    bool moves = false;
    for (int step = 1; step <= steps; ++step)
    {
        const GfMatrix4d then = isPlacedAnew ? ReadTransformAt(sceneDelegate, id, timeOf(step), transform) : transform;
        moves = moves || then != transform;
        motion->instances.emplace_back();
        // An instancer stays where it is.
        if (instances)
            for (GfMatrix4d const& instance : *instances)
                motion->instances.back().push_back(then * instance);
        else
            motion->instances.back().push_back(then);
    }

    bool bends = false;
    if (const PointSamples samples = _shape || _input.points.empty() ? PointSamples()
                                                                     : SamplePoints(sceneDelegate, id, timeOf(steps));
        samples.count > 0)
    {
        motion->points.push_back(_input.points);
        for (int step = 1; step <= steps; ++step)
        {
            motion->points.push_back(At(samples, timeOf(step)).GetWithDefault<VtVec3fArray>());
            // With other faces it was another mesh.
            if (motion->points.back().size() != _input.points.size())
            {
                bends = false;
                break;
            }
            bends = bends || motion->points.back() != _input.points;
        }
        if (bends)
        {
            motion->triangles = _input.triangles;
            motion->triangleFaces = _input.triangleFaces;
            if (motion->byParts)
                motion->parts = ReadParts(sceneDelegate, id, _motion.joints, _input.points.size());
        }
        else
            motion->points.clear();
    }
    if (moves || bends)
        return motion;
    // What stands still of a figure still covers the rest of it.
    if (motion->figure.IsEmpty())
        return nullptr;
    motion->instances.clear();
    return motion;
}

void HdUsdccNprMesh::_SyncMirror(HdSceneDelegate* sceneDelegate, HdDirtyBits dirtyBits)
{
    SdfPath const& id = GetId();
    if (HdChangeTracker::IsDoubleSidedDirty(dirtyBits, id))
        _mirror.isDoubleSided = sceneDelegate->GetDoubleSided(id);
    if (HdChangeTracker::IsPrimvarDirty(dirtyBits, id, _tokens->transmission))
    {
        const VtValue value = VtValue::Cast<float>(sceneDelegate->Get(id, _tokens->transmission));
        _transmission = value.IsHolding<float>() ? std::optional<float>(value.UncheckedGet<float>()) : std::nullopt;
    }
    if (!HdChangeTracker::IsPrimvarDirty(dirtyBits, id, _tokens->mirror))
        return;
    const VtValue value = VtValue::Cast<bool>(sceneDelegate->Get(id, _tokens->mirror));
    _mirror.isMirror = value.IsHolding<bool>() ? std::optional<bool>(value.UncheckedGet<bool>()) : std::nullopt;
}

void HdUsdccNprMesh::Sync(HdSceneDelegate* sceneDelegate, HdRenderParam* renderParam, HdDirtyBits* dirtyBits,
                          TfToken const&)
{
    SdfPath const& id = GetId();
    if (*dirtyBits & HdChangeTracker::DirtyMaterialId)
        _mirror.material = sceneDelegate->GetMaterialId(id);
    _UpdateVisibility(sceneDelegate, dirtyBits);
    _UpdateInstancer(sceneDelegate, dirtyBits);
    HdInstancer::_SyncInstancerAndParents(sceneDelegate->GetRenderIndex(), GetInstancerId());
    const GfMatrix4d transform = sceneDelegate->GetTransform(id);
    // The scene index reports a change of the styles as one of a primvar.
    if (HdChangeTracker::IsPrimvarDirty(*dirtyBits, id, HdUsdccNprLineTokens->lineBinding))
    {
        _styles = HdUsdccNprReadBinding(sceneDelegate->GetRenderIndex(), id);
        _motion = HdUsdccNprReadMotion(sceneDelegate->GetRenderIndex(), id);
    }
    _placement = {};
    std::optional<std::vector<GfMatrix4d>> within;  // the places of its instances in their instancer
    if (IsVisible())
    {
        if (GetInstancerId().IsEmpty())
        {
            _placement.instances.push_back(transform);
            _placement.styles.push_back(_styles);
            _placement.instanceStyles.push_back(0);
        }
        else if (const auto* instancer =
                     static_cast<HdUsdccNprInstancer*>(sceneDelegate->GetRenderIndex().GetInstancer(GetInstancerId())))
        {
            HdUsdccNprInstances instances = instancer->ComputeInstances(id);
            for (GfMatrix4d const& instance : instances.transforms)
                _placement.instances.push_back(transform * instance);
            for (usdcc_npr::StyleBinding const& above : instances.styles)
                _placement.styles.push_back(_styles.over(above));
            _placement.instanceStyles = std::move(instances.instanceStyles);
            _placement.order = instancer->ComputeOrder(id);
            within = std::move(instances.transforms);
        }
        _hasMarks = _hasPaint = false;
        for (usdcc_npr::StyleBinding const& binding : _placement.styles)
        {
            const usdcc_npr::SurfaceMarks marks = binding.marks.marks.value_or(usdcc_npr::SurfaceMarks::kNone);
            _hasMarks = _hasMarks || marks != usdcc_npr::SurfaceMarks::kNone;
            // Painted fur has the colors of its skin too.
            _hasPaint = _hasPaint || usdcc_npr::isInColor(marks) ||
                        binding.fur.fur.value_or(usdcc_npr::SurfaceFur::kNone) == usdcc_npr::SurfaceFur::kPaint;
        }
        _hasFur = std::any_of(_placement.styles.begin(), _placement.styles.end(),
                              [](usdcc_npr::StyleBinding const& binding) { return binding.fur.grows(); });
    }
    _SyncGeometry(sceneDelegate, renderParam, *dirtyBits);
    _SyncMirror(sceneDelegate, *dirtyBits);
    if (IsVisible() && (within || GetInstancerId().IsEmpty()))
        _placement.motion = _ReadMotion(sceneDelegate, renderParam, transform, within ? &*within : nullptr);
    // As the scene asks: a style for lines in mirrors or behind clear surfaces has them drawn, whatever the settings
    // say. The light that marks and fur go by falls through what is clear.
    for (usdcc_npr::StyleBinding const& binding : _placement.styles)
        if (!binding.reflection.IsEmpty() || !binding.through.IsEmpty() || binding.fur.grows() ||
            binding.marks.marks.value_or(usdcc_npr::SurfaceMarks::kNone) != usdcc_npr::SurfaceMarks::kNone)
            static_cast<HdUsdccNprRenderParam*>(renderParam)->AskForMaterials();
    _placement.primId = GetPrimId();
    _placement.renderTag = GetRenderTag();
    _placement.mirror = _mirror;
    _placement.transmission = _transmission;
    static_cast<HdUsdccNprRenderParam*>(renderParam)->EditScene()->setMesh(id, _mesh, _placement);

    *dirtyBits &= HdChangeTracker::Varying;
}

void HdUsdccNprMesh::UpdateRenderTag(HdSceneDelegate* sceneDelegate, HdRenderParam* renderParam)
{
    HdRprim::UpdateRenderTag(sceneDelegate, renderParam);
    // The first Sync() reads it too.
    if (!_isBuilt || GetRenderTag() == _placement.renderTag)
        return;
    _placement.renderTag = GetRenderTag();
    static_cast<HdUsdccNprRenderParam*>(renderParam)->EditScene()->setMesh(GetId(), _mesh, _placement);
}

void HdUsdccNprMesh::Finalize(HdRenderParam* renderParam)
{
    static_cast<HdUsdccNprRenderParam*>(renderParam)->EditScene()->removeMesh(GetId());
}

PXR_NAMESPACE_CLOSE_SCOPE
