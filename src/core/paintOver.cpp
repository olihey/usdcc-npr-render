#include "core/paintOver.h"

#include "core/noise.h"
#include "core/paint.h"
#include "core/scene.h"
#include "core/styleImage.h"

#include <pxr/base/arch/fileSystem.h>
#include <pxr/base/gf/vec2d.h>
#include <pxr/base/gf/vec2f.h>
#include <pxr/base/tf/atomicOfstreamWrapper.h>
#include <pxr/base/tf/errorMark.h>
#include <pxr/base/tf/fastCompression.h>
#include <pxr/base/tf/fileUtils.h>
#include <pxr/base/tf/pathUtils.h>
#include <pxr/base/work/loops.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstring>
#include <fstream>
#include <limits>
#include <map>
#include <numeric>
#include <sstream>
#include <tuple>
#include <unordered_map>

using namespace pxr;

namespace usdcc_npr {

namespace {

// Lengths here are in pixels of the painted frame, unless they say something else.

// Paint is taken from no closer to what is before it than this: a line around that, or the edge of a stroke, may lie there.
constexpr int kBesideOthers = 3;
// How far a place may be from the nearest one that is painted, to be the same one.
constexpr float kSamePlace = 1.5f;
// Up to here the paint beside a gap goes on into it, as if in a mirror. Farther in there are patches from elsewhere.
constexpr float kMirrored = 10.0f;
// How many times longer than wide a pixel may get on the way from the painted frame.
constexpr float kMostStretched = 5.0f;
// Light that differs by more than this is another light.
constexpr float kOtherLight = 0.35f;
// How far around a place there may be paint in the right light.
constexpr int kLightReach = 2;
// How far strokes go beyond the border of a shadow.
constexpr int kBesideShadow = 9;
// The size of a patch, how uneven its border is as a part of that, and how many places of an object it is chosen from.
constexpr float kPatch = 26.0f, kTorn = 0.35f;
constexpr int kChoices = 1500;
// How many places along each side of a patch say whether it shows something that is not all over the object.
constexpr int kLooks = 9;
// Pixels of the picture that are drawn together, and how many places along each side of one are looked up.
constexpr int kTile = 32, kFine = 3;

// What is seen at a place of a picture, as in PaintKey.
struct Spot
{
    int instance = -1, triangle = -1;
    GfVec3f place{0.0f}, normal{0.0f};
    float lit = 0.0f, away = 0.0f, depth = 1.0f;
    float facing = 0.0f;  // how much of the light it gets if nothing is in between
};

GfVec3f lengthsOf(const GfMatrix4d& transform)
{
    return GfVec3f(float(transform.GetRow3(0).GetLength()), float(transform.GetRow3(1).GetLength()),
                   float(transform.GetRow3(2).GetLength()));
}

// Looks at the places of a picture.
class Eye
{
public:
    Eye(const Scene& scene, const Frame& frame, const GfVec3d& light)
        : _scene(scene), _window(frame.window), _toClip(frame.view * frame.projection), _toWorld(_toClip.GetInverse()),
          _light(light)
    {
        const GfRange3d bounds = scene.bounds();
        _middle = bounds.IsEmpty() ? GfVec3d(0.0) : bounds.GetMidpoint();
        _size = bounds.IsEmpty() ? 0.0 : bounds.GetSize().GetLength();
    }

    // On the plane that is nearest to the camera, or on the farthest one.
    GfVec3d through(const GfVec2d& at, double depth) const
    {
        const double u = 2.0 * (at[0] - _window.GetMinX()) / _window.GetWidth() - 1.0;
        const double v = 2.0 * (at[1] - _window.GetMinY()) / _window.GetHeight() - 1.0;
        return _toWorld.Transform(GfVec3d(u, v, depth));
    }

    // `scaleOf` gives the lengths of an instance's axes, or null if nobody asks about that instance.
    template <class ScaleOf>
    Spot look(const GfVec2d& at, ScaleOf&& scaleOf) const
    {
        Spot spot;
        const GfVec3d eye = through(at, -1.0);
        const Seen seen = _scene.firstSeen(eye, through(at, 1.0));
        if (seen.instance < 0)
            return spot;
        spot.instance = seen.instance;
        spot.triangle = seen.triangle;
        const GfVec4d clip = GfVec4d(seen.place[0], seen.place[1], seen.place[2], 1.0) * _toClip;
        spot.depth = clip[3] > 0.0 ? std::clamp(float(0.5 * clip[2] / clip[3] + 0.5), 0.0f, 1.0f) : 0.0f;
        spot.away = float((seen.place - eye).GetLength());
        const GfVec3f* const scale = scaleOf(seen.instance);
        if (!scale)
            return spot;
        const Instance& instance = _scene.instances()[size_t(seen.instance)];
        const Mesh& mesh = *instance.mesh;
        const GfVec3i& corners = mesh.triangles()[size_t(seen.triangle)];
        const bool hasRest = !mesh.restCorners().empty();
        GfVec3d now[3], rest[3];
        for (int i = 0; i < 3; ++i)
        {
            now[i] = instance.point(corners[i]);
            const GfVec3f& own = hasRest ? mesh.restCorners()[3 * size_t(seen.triangle) + size_t(i)] : mesh.points()[size_t(corners[i])];
            rest[i] = GfVec3d(GfCompMult(own, *scale));
        }
        const GfVec3d ab = now[1] - now[0], ac = now[2] - now[0], flat = GfCross(ab, ac), on = seen.place - now[0];
        const double area = flat.GetLengthSq();
        double second = 0.0, third = 0.0;
        if (area > 0.0)
        {
            second = std::clamp(GfDot(GfCross(on, ac), flat) / area, 0.0, 1.0);
            third = std::clamp(GfDot(GfCross(ab, on), flat) / area, 0.0, 1.0 - second);
        }
        const GfVec3d restAb = rest[1] - rest[0], restAc = rest[2] - rest[0];
        spot.place = GfVec3f(rest[0] + restAb * second + restAc * third);
        const double side = GfDot(flat, eye - seen.place) < 0.0 ? -1.0 : 1.0;
        spot.normal = GfVec3f((GfCross(restAb, restAc) * side).GetNormalized());
        const double facing = GfDot(flat.GetNormalized() * side, _light);
        spot.facing = float(std::max(facing, 0.0));
        spot.lit = facing > 0.0 && !_isShaded(seen.place, spot) ? spot.facing : 0.0f;
        return spot;
    }

    // How much of the light a place beside a spot gets, which lies in the same plane. `way` leads there as PaintKey has places.
    float litBeside(const GfVec2d& at, const Spot& spot, const GfVec3f& way, const GfVec3f& scale) const
    {
        if (!(spot.facing > 0.0f))
            return 0.0f;
        const Instance& instance = _scene.instances()[size_t(spot.instance)];
        const Mesh& mesh = *instance.mesh;
        const GfVec3i& corners = mesh.triangles()[size_t(spot.triangle)];
        const bool hasRest = !mesh.restCorners().empty();
        GfVec3d now[3], rest[3];
        for (int i = 0; i < 3; ++i)
        {
            now[i] = instance.point(corners[i]);
            const GfVec3f& own = hasRest ? mesh.restCorners()[3 * size_t(spot.triangle) + size_t(i)] : mesh.points()[size_t(corners[i])];
            rest[i] = GfVec3d(GfCompMult(own, scale));
        }
        const GfVec3d ab = rest[1] - rest[0], ac = rest[2] - rest[0], flat = GfCross(ab, ac), to(way);
        const double area = flat.GetLengthSq();
        if (!(area > 0.0))
            return spot.lit;
        const GfVec3d aside = (now[1] - now[0]) * (GfDot(GfCross(to, ac), flat) / area) + (now[2] - now[0]) * (GfDot(GfCross(ab, to), flat) / area);
        const Seen seen = _scene.firstSeen(through(at, -1.0), through(at, 1.0));
        return _isShaded(seen.place + aside, spot) ? 0.0f : spot.facing;
    }

private:
    bool _isShaded(const GfVec3d& place, const Spot& spot) const
    {
        const Faces faces{{spot.instance, spot.instance}, {spot.triangle, -1}};
        return _scene.shaded(place, place + _light * ((place - _middle).GetLength() + _size), faces);
    }

    const Scene& _scene;
    GfRect2i _window;
    GfMatrix4d _toClip, _toWorld;
    GfVec3d _light, _middle;
    double _size = 0.0;
};

// Runs something for each number below `count`. False if it was cancelled.
template <class Run>
bool forEach(int count, const std::function<bool()>& cancelled, Run&& run)
{
    std::atomic<bool> isStopped{false};
    WorkParallelForN(size_t(count), [&](size_t begin, size_t end) {
        for (size_t i = begin; i < end && !isStopped; ++i)
        {
            if (cancelled && cancelled())
                isStopped = true;
            else
                run(int(i));
        }
    }, 1);
    return !isStopped;
}

// Places of one object, to find the nearest one that faces the same way.
class PlaceTree
{
public:
    void build(const PaintKey& key, std::vector<int> pixels)
    {
        _key = &key;
        _pixels = std::move(pixels);
        _axes.assign(_pixels.size(), 0);
        _split(0, _pixels.size());
    }

    // The pixel, or -1 if none is closer than `*distance`, which becomes its distance.
    int nearest(const GfVec3f& place, const GfVec3f& normal, float* distance) const
    {
        int found = -1;
        float most = *distance * *distance;
        _search(0, _pixels.size(), place, normal, &found, &most);
        *distance = std::sqrt(most);
        return found;
    }

private:
    static constexpr size_t kLeaf = 8;

    void _split(size_t begin, size_t end)
    {
        if (end - begin <= kLeaf)
            return;
        GfVec3f low(std::numeric_limits<float>::max()), high = -low;
        for (size_t i = begin; i < end; ++i)
            for (int k = 0; k < 3; ++k)
            {
                low[k] = std::min(low[k], _placeOf(i)[k]);
                high[k] = std::max(high[k], _placeOf(i)[k]);
            }
        const GfVec3f size = high - low;
        const int axis = size[0] >= size[1] && size[0] >= size[2] ? 0 : size[1] >= size[2] ? 1 : 2;
        const size_t middle = begin + (end - begin) / 2;
        std::nth_element(_pixels.begin() + ptrdiff_t(begin), _pixels.begin() + ptrdiff_t(middle), _pixels.begin() + ptrdiff_t(end),
                         [&](int a, int b) {
                             return std::make_pair(_key->place[size_t(a)][axis], a) < std::make_pair(_key->place[size_t(b)][axis], b);
                         });
        _axes[middle] = char(axis);
        _split(begin, middle);
        _split(middle + 1, end);
    }

    const GfVec3f& _placeOf(size_t i) const { return _key->place[size_t(_pixels[i])]; }

    void _try(size_t i, const GfVec3f& place, const GfVec3f& normal, int* found, float* most) const
    {
        const float distance = (_placeOf(i) - place).GetLengthSq();
        if (distance < *most && GfDot(_key->normal[size_t(_pixels[i])], normal) > 0.2f)
        {
            *most = distance;
            *found = _pixels[i];
        }
    }

    void _search(size_t begin, size_t end, const GfVec3f& place, const GfVec3f& normal, int* found, float* most) const
    {
        if (end - begin <= kLeaf)
        {
            for (size_t i = begin; i < end; ++i)
                _try(i, place, normal, found, most);
            return;
        }
        const size_t middle = begin + (end - begin) / 2;
        const int axis = _axes[middle];
        const float off = place[axis] - _placeOf(middle)[axis];
        const bool isLow = off < 0.0f;
        _search(isLow ? begin : middle + 1, isLow ? middle : end, place, normal, found, most);
        _try(middle, place, normal, found, most);
        if (off * off < *most)
            _search(isLow ? middle + 1 : begin, isLow ? end : middle, place, normal, found, most);
    }

    const PaintKey* _key = nullptr;
    std::vector<int> _pixels;
    std::vector<char> _axes;  // along which the one in the middle of a part divides it
};

// How a place goes on from a pixel to the ones beside it, and the other way around.
struct Steps
{
    GfVec3f right{0.0f}, up{0.0f};
    bool isSet = false;

    float longest() const { return std::max(right.GetLength(), up.GetLength()); }
    // How many times longer a pixel is than wide.
    float stretch() const
    {
        const float a = GfDot(right, right), b = GfDot(right, up), c = GfDot(up, up);
        const float middle = 0.5f * (a + c), off = std::sqrt(std::max(0.25f * (a - c) * (a - c) + b * b, 0.0f));
        return std::sqrt((middle + off) / std::max(middle - off, 1e-6f * middle + 1e-30f));
    }
    // The pixels that lead along a way on the surface.
    GfVec2f pixelsFor(const GfVec3f& way) const
    {
        const float a = GfDot(right, right), b = GfDot(right, up), c = GfDot(up, up), all = a * c - b * b;
        if (!(all > 1e-6f * a * c))
            return GfVec2f(0.0f);
        const float x = GfDot(right, way), y = GfDot(up, way);
        return GfVec2f((c * x - b * y) / all, (a * y - b * x) / all);
    }
};

// Two ways along a surface, the same ones wherever it faces the same way.
void basisOf(const GfVec3f& normal, GfVec3f* first, GfVec3f* second)
{
    const GfVec3f up = std::abs(normal[1]) < 0.8f ? GfVec3f(0.0f, 1.0f, 0.0f) : GfVec3f(0.0f, 0.0f, 1.0f);
    *first = GfCross(up, normal).GetNormalized();
    *second = GfCross(normal, *first);
}

}  // namespace

class Painting
{
public:
    Painting(PaintKey key, std::vector<float> color) : _key(std::move(key)), _color(std::move(color))
    {
        for (size_t i = 0; i < _key.objects.size(); ++i)
            _numbers[{_key.objects[i].path, _key.objects[i].instance}] = int(i);
        _findUsable();
        _findShadows();
        _findRoom();
        _findObjects();
        _findBackground();
    }

    const PaintKey& key() const { return _key; }
    // -1 if the painted frame does not show it.
    int numberOf(const std::string& path, int instance) const
    {
        const auto found = _numbers.find({path, instance});
        return found == _numbers.end() ? -1 : found->second;
    }
    GfVec4f at(size_t pixel) const { return GfVec4f(&_color[4 * pixel]); }

    // Whether a pixel has shown the very same.
    bool isSame(size_t pixel, int object, const Spot& spot) const
    {
        if (_key.object[pixel] != object)
            return false;
        if (object < 0)
            return true;
        const float close = 0.02f * _objects[size_t(object)].usual;
        return (_key.place[pixel] - spot.place).GetLengthSq() <= close * close && std::abs(_key.lit[pixel] - spot.lit) < 0.02f;
    }

    // Strokes go over the border of a shadow, so paint beside one that is not there any more shows some of it. `litBeside` says
    // how much light there is some way from a place.
    template <class LitBeside>
    bool isLeft(size_t pixel, const Spot& spot, LitBeside&& litBeside) const
    {
        const int border = _shadows[pixel];
        return border >= 0 && std::abs(litBeside(_key.place[size_t(border)] - spot.place) - _key.lit[size_t(border)]) > kOtherLight;
    }

    // The patches that have been chosen so far, by one thread.
    using Patches = std::unordered_map<uint64_t, int>;

    // The paint at a place of an object. `steps` are to the places beside it.
    template <class LitBeside>
    GfVec4f paintAt(int object, const Spot& spot, const Steps& steps, Patches* patches, LitBeside&& litBeside) const
    {
        const Object& own = _objects[size_t(object)];
        float distance = kMirrored * std::max(own.usual, steps.longest());
        int nearest = own.tree.nearest(spot.place, spot.normal, &distance);
        if (nearest >= 0)
        {
            const Steps there = _stepsAt(nearest);
            const float pixel = there.isSet ? there.longest() : own.usual;
            const bool isStretched = there.isSet && steps.isSet && there.stretch() > kMostStretched * steps.stretch();
            if (!isStretched && distance <= kMirrored * pixel)
            {
                nearest = _inLight(nearest, spot);
                if (nearest >= 0 && !isLeft(size_t(nearest), spot, litBeside))
                {
                    GfVec2f off = there.isSet ? there.pixelsFor(spot.place - _key.place[size_t(nearest)]) : GfVec2f(0.0f);
                    const float across = std::max(std::abs(off[0]), std::abs(off[1]));
                    // What is beyond the border of what is painted is as the same way inside it.
                    if (distance > kSamePlace * pixel || across > kSamePlace)
                        off = -off;
                    if (across <= kMirrored)
                        return _sample(nearest, off, object);
                }
            }
        }
        return _patchAt(object, spot, patches);
    }

    // The paint behind everything, for a way from the camera or a part of the picture. Nothing if all of it was hidden.
    GfVec4f backgroundAt(GfVec2f at) const
    {
        if (_behind.empty())
            return GfVec4f(0.0f);
        const auto inside = [](float value, int size) {
            // Beyond a border it goes on as in a mirror.
            const float period = 2.0f * float(size);
            value = std::fmod(value, period);
            value = value < 0.0f ? value + period : value;
            return value > float(size) ? period - value : value;
        };
        at = GfVec2f(inside(at[0], _key.width), inside(at[1], _key.height));
        const int x = std::min(int(at[0]), _key.width - 1), y = std::min(int(at[1]), _key.height - 1);
        int pixel = _indexOf(x, y);
        GfVec2f off = at - GfVec2f(float(x) + 0.5f, float(y) + 0.5f);
        if (const int from = _behind[size_t(pixel)]; from != pixel)
        {
            off = GfVec2f(float(from % _key.width - x), float(from / _key.width - y)) - off;
            pixel = from;
        }
        return _sample(pixel, off, -1);
    }

private:
    struct Object
    {
        PlaceTree tree;
        float usual = 0.0f;        // how long a step to the next pixel is in most places
        std::vector<int> choices;  // for patches
        std::vector<float> odd;    // how much each of those shows that is not all over the object
        float size = 0.0f;
    };

    int _indexOf(int x, int y) const { return y * _key.width + x; }
    bool _isIn(int x, int y) const { return x >= 0 && y >= 0 && x < _key.width && y < _key.height; }

    // From which pixels paint is taken.
    void _findUsable()
    {
        _usable.assign(_key.size(), 1);
        std::vector<char> hasAny(_key.objects.size() + 1, 0);
        WorkParallelForN(size_t(_key.height), [&](size_t begin, size_t end) {
            for (int y = int(begin); y < int(end); ++y)
                for (int x = 0; x < _key.width; ++x)
                {
                    const size_t pixel = size_t(_indexOf(x, y));
                    for (int dy = -kBesideOthers; dy <= kBesideOthers && _usable[pixel]; ++dy)
                        for (int dx = -kBesideOthers; dx <= kBesideOthers && _usable[pixel]; ++dx)
                        {
                            if (!_isIn(x + dx, y + dy) || dx * dx + dy * dy > kBesideOthers * kBesideOthers)
                                continue;
                            const size_t other = size_t(_indexOf(x + dx, y + dy));
                            if (_key.object[other] == _key.object[pixel])
                                continue;
                            const bool isBehind = _key.object[other] >= 0 &&
                                                  (_key.object[pixel] < 0 || _key.away[other] < _key.away[pixel]);
                            // The pixels at a border show some of both.
                            if (isBehind || std::abs(dx) + std::abs(dy) == 1)
                                _usable[pixel] = 0;
                        }
                }
        });
        for (size_t pixel = 0; pixel < _key.size(); ++pixel)
            if (_usable[pixel])
                hasAny[size_t(_key.object[pixel] + 1)] = 1;
        // What is too thin for that has nothing else.
        for (size_t pixel = 0; pixel < _key.size(); ++pixel)
            if (!hasAny[size_t(_key.object[pixel] + 1)])
                _usable[pixel] = 1;
    }

    // For each pixel the nearest one of the same object in another light, if there is one close to it that faces the same way.
    void _findShadows()
    {
        _shadows.assign(_key.size(), -1);
        std::vector<std::array<int, 3>> around;
        for (int dy = -kBesideShadow; dy <= kBesideShadow; ++dy)
            for (int dx = -kBesideShadow; dx <= kBesideShadow; ++dx)
                if (const int off = dx * dx + dy * dy; off > 0 && off <= kBesideShadow * kBesideShadow)
                    around.push_back({off, dx, dy});
        std::sort(around.begin(), around.end());
        WorkParallelForN(size_t(_key.height), [&](size_t begin, size_t end) {
            for (int y = int(begin); y < int(end); ++y)
                for (int x = 0; x < _key.width; ++x)
                {
                    const size_t pixel = size_t(_indexOf(x, y));
                    if (_key.object[pixel] < 0)
                        continue;
                    for (const auto& [off, dx, dy] : around)
                    {
                        if (!_isIn(x + dx, y + dy))
                            continue;
                        const size_t other = size_t(_indexOf(x + dx, y + dy));
                        if (_key.object[other] == _key.object[pixel] && std::abs(_key.lit[other] - _key.lit[pixel]) > kOtherLight &&
                            GfDot(_key.normal[other], _key.normal[pixel]) > 0.9f)
                        {
                            _shadows[pixel] = int(other);
                            break;
                        }
                    }
                }
        });
    }

    // How far each pixel is from the nearest one that is not of use for the same object, by rows and columns.
    void _findRoom()
    {
        _room.assign(_key.size(), 0);
        const auto pass = [&](int y, int x, int step) {
            const size_t pixel = size_t(_indexOf(x, y));
            if (!_usable[pixel] || _shadows[pixel] >= 0)
                return;
            int room = step > 0 ? 250 : int(_room[pixel]);
            for (const auto& [dx, dy] : {std::pair(-step, 0), std::pair(0, -step), std::pair(-step, -step), std::pair(step, -step)})
            {
                const bool isIn = _isIn(x + dx, y + dy);
                const size_t other = isIn ? size_t(_indexOf(x + dx, y + dy)) : 0;
                room = std::min(room, isIn && _key.object[other] == _key.object[pixel] ? int(_room[other]) + 1 : 1);
            }
            _room[pixel] = uint8_t(room);
        };
        for (int y = 0; y < _key.height; ++y)
            for (int x = 0; x < _key.width; ++x)
                pass(y, x, 1);
        for (int y = _key.height - 1; y >= 0; --y)
            for (int x = _key.width - 1; x >= 0; --x)
                pass(y, x, -1);
    }

    void _findObjects()
    {
        std::vector<std::vector<int>> pixels(_key.objects.size());
        for (size_t pixel = 0; pixel < _key.size(); ++pixel)
            if (_key.object[pixel] >= 0 && _usable[pixel])
                pixels[size_t(_key.object[pixel])].push_back(int(pixel));
        _objects.resize(_key.objects.size());
        WorkParallelForN(_objects.size(), [&](size_t begin, size_t end) {
            for (size_t i = begin; i < end; ++i)
            {
                Object& object = _objects[i];
                std::vector<int>& own = pixels[i];
                const size_t every = own.size() / size_t(kChoices) + 1;
                std::vector<float> lengths;
                GfVec3f low(std::numeric_limits<float>::max()), high = -low;
                for (size_t k = 0; k < own.size(); k += every)
                {
                    // By chance, or they would all be in a few columns.
                    const size_t at = std::min(k + scramble(uint32_t(k)) % uint32_t(every), own.size() - 1);
                    object.choices.push_back(own[at]);
                    if (const Steps steps = _stepsAt(own[at]); steps.isSet)
                        lengths.push_back(steps.longest());
                    for (int c = 0; c < 3; ++c)
                    {
                        low[c] = std::min(low[c], _key.place[size_t(own[at])][c]);
                        high[c] = std::max(high[c], _key.place[size_t(own[at])][c]);
                    }
                }
                object.size = own.empty() ? 0.0f : (high - low).GetLength();
                if (!lengths.empty())
                {
                    std::nth_element(lengths.begin(), lengths.begin() + ptrdiff_t(lengths.size() / 2), lengths.end());
                    object.usual = lengths[lengths.size() / 2];
                }
                // One pixel says nothing of how large it is.
                if (!(object.usual > 0.0f))
                    object.usual = std::max(object.size, 1e-6f);
                _findOdd(&object);
                object.tree.build(_key, std::move(own));
            }
        });
    }

    // What is painted in one place only, as a flower in a meadow, must not turn up in others.
    void _findOdd(Object* object) const
    {
        const auto shown = [&](int pixel) {
            const GfVec4f paint = at(size_t(pixel));
            return GfVec3f(std::sqrt(std::max(paint[0], 0.0f)), std::sqrt(std::max(paint[1], 0.0f)), std::sqrt(std::max(paint[2], 0.0f)));
        };
        // The usual color of each light: in the middle of all, for each channel.
        constexpr int kLights = 4;
        const auto lightOf = [&](int pixel) { return std::lround(_key.lit[size_t(pixel)] * float(kLights - 1)); };
        GfVec3f usual[kLights];
        for (int light = 0; light < kLights; ++light)
            for (int c = 0; c < 3; ++c)
            {
                std::vector<float> values;
                for (const int pixel : object->choices)
                    if (lightOf(pixel) == light)
                        values.push_back(shown(pixel)[c]);
                if (values.empty())
                    continue;
                std::nth_element(values.begin(), values.begin() + ptrdiff_t(values.size() / 2), values.end());
                usual[light][c] = values[values.size() / 2];
            }
        for (const int pixel : object->choices)
        {
            float most = 0.0f;
            for (int i = 0; i < kLooks * kLooks; ++i)
            {
                // As far as a patch may reach, which has to stay where there is the same paint.
                const float step = 2.0f * std::min(kPatch, float(_room[size_t(pixel)])) / float(kLooks - 1);
                const int x = pixel % _key.width + int(std::lround((float(i % kLooks) - 0.5f * float(kLooks - 1)) * step));
                const int y = pixel / _key.width + int(std::lround((float(i / kLooks) - 0.5f * float(kLooks - 1)) * step));
                if (_isIn(x, y) && _key.object[size_t(_indexOf(x, y))] == _key.object[size_t(pixel)] && _usable[size_t(_indexOf(x, y))] &&
                    std::abs(_key.lit[size_t(_indexOf(x, y))] - _key.lit[size_t(pixel)]) <= kOtherLight)
                    most = std::max(most, (shown(_indexOf(x, y)) - usual[lightOf(pixel)]).GetLength());
            }
            object->odd.push_back(most);
        }
    }

    // For each pixel the nearest one that shows what is behind everything.
    void _findBackground()
    {
        std::vector<int> nearest(_key.size(), -1);
        bool isAny = false;
        for (size_t pixel = 0; pixel < _key.size(); ++pixel)
            if (_key.object[pixel] < 0 && _usable[pixel])
            {
                nearest[pixel] = int(pixel);
                isAny = true;
            }
        if (!isAny)
            return;
        const auto take = [&](int x, int y, int dx, int dy) {
            if (!_isIn(x + dx, y + dy))
                return;
            const int other = nearest[size_t(_indexOf(x + dx, y + dy))];
            int& own = nearest[size_t(_indexOf(x, y))];
            const auto wayTo = [&](int from) {
                const int ox = from % _key.width - x, oy = from / _key.width - y;
                return int64_t(ox) * ox + int64_t(oy) * oy;
            };
            if (other >= 0 && (own < 0 || wayTo(other) < wayTo(own)))
                own = other;
        };
        for (int y = 0; y < _key.height; ++y)
        {
            for (int x = 0; x < _key.width; ++x)
                for (const auto& [dx, dy] : {std::pair(-1, 0), std::pair(0, -1), std::pair(-1, -1), std::pair(1, -1)})
                    take(x, y, dx, dy);
            for (int x = _key.width - 1; x >= 0; --x)
                take(x, y, 1, 0);
        }
        for (int y = _key.height - 1; y >= 0; --y)
        {
            for (int x = _key.width - 1; x >= 0; --x)
                for (const auto& [dx, dy] : {std::pair(1, 0), std::pair(0, 1), std::pair(1, 1), std::pair(-1, 1)})
                    take(x, y, dx, dy);
            for (int x = 0; x < _key.width; ++x)
                take(x, y, -1, 0);
        }
        _behind = std::move(nearest);
    }

    Steps _stepsAt(int pixel) const
    {
        const int x = pixel % _key.width, y = pixel / _key.width;
        const GfVec3f& here = _key.place[size_t(pixel)];
        // The shorter one of both sides: the other may lead over an edge.
        const auto along = [&](int dx, int dy, GfVec3f* step) {
            bool isFound = false;
            for (const int side : {1, -1})
            {
                if (!_isIn(x + side * dx, y + side * dy))
                    continue;
                const size_t other = size_t(_indexOf(x + side * dx, y + side * dy));
                if (_key.object[other] != _key.object[size_t(pixel)])
                    continue;
                const GfVec3f way = (_key.place[other] - here) * float(side);
                if (!isFound || way.GetLengthSq() < step->GetLengthSq())
                    *step = way;
                isFound = true;
            }
            return isFound;
        };
        Steps steps;
        const bool hasRight = along(1, 0, &steps.right), hasUp = along(0, 1, &steps.up);
        steps.isSet = hasRight && hasUp;
        return steps;
    }

    // A pixel, or one close to it, that is in the same light as a place. -1 if there is none.
    int _inLight(int pixel, const Spot& spot) const
    {
        const auto isLike = [&](int other) { return std::abs(_key.lit[size_t(other)] - spot.lit) <= kOtherLight; };
        if (isLike(pixel))
            return pixel;
        const int x = pixel % _key.width, y = pixel / _key.width;
        int found = -1, least = std::numeric_limits<int>::max();
        for (int dy = -kLightReach; dy <= kLightReach; ++dy)
            for (int dx = -kLightReach; dx <= kLightReach; ++dx)
            {
                if (!_isIn(x + dx, y + dy) || dx * dx + dy * dy >= least)
                    continue;
                const int other = _indexOf(x + dx, y + dy);
                if (_usable[size_t(other)] && _key.object[size_t(other)] == _key.object[size_t(pixel)] && isLike(other))
                {
                    found = other;
                    least = dx * dx + dy * dy;
                }
            }
        return found;
    }

    // The paint some pixels off the middle of one, of the same object.
    GfVec4f _sample(int pixel, const GfVec2f& off, int object) const
    {
        const GfVec2f at(float(pixel % _key.width) + off[0], float(pixel / _key.width) + off[1]);
        const int left = int(std::floor(at[0])), low = int(std::floor(at[1]));
        GfVec4f sum(0.0f);
        float all = 0.0f;
        for (int y = low; y <= low + 1; ++y)
            for (int x = left; x <= left + 1; ++x)
            {
                const float weight = (1.0f - std::abs(float(x) - at[0])) * (1.0f - std::abs(float(y) - at[1]));
                if (!(weight > 0.0f) || !_isIn(x, y))
                    continue;
                const size_t other = size_t(_indexOf(x, y));
                if (_key.object[other] != object || !_usable[other])
                    continue;
                sum += this->at(other) * weight;
                all += weight;
            }
        return all > 1e-3f ? sum / all : this->at(size_t(pixel));
    }

    // Paint from elsewhere on the object, in patches that stay where they are on it.
    GfVec4f _patchAt(int object, const Spot& spot, Patches* patches) const
    {
        const Object& own = _objects[size_t(object)];
        const float cell = kPatch * own.usual;
        GfVec3d place = GfVec3d(spot.place) / double(cell);
        const GfVec3d rough = place * 3.0;
        for (int k = 0; k < 3; ++k)
            place[k] += double(kTorn) * noise(rough, 17u + uint32_t(k)) * 0.5;
        // The nearest of middles that lie about at random.
        int64_t base[3];
        for (int k = 0; k < 3; ++k)
            base[k] = int64_t(std::floor(place[k]));
        GfVec3d middle(0.0);
        uint32_t id = 0;
        double least = std::numeric_limits<double>::max();
        for (int i = 0; i < 27; ++i)
        {
            const int64_t at[3] = {base[0] + i % 3 - 1, base[1] + i / 3 % 3 - 1, base[2] + i / 9 - 1};
            uint32_t hash = 0x51ed270bu + uint32_t(object);
            for (const int64_t one : at)
                hash = scramble(hash ^ uint32_t(one)) + 0x9e3779b9u;
            const auto chance = [&](uint32_t what) { return double(scramble(hash + what) >> 8) / double(1 << 24); };
            const GfVec3d one(double(at[0]) + chance(1u), double(at[1]) + chance(2u), double(at[2]) + chance(3u));
            const double distance = (one - place).GetLengthSq();
            if (distance < least)
            {
                least = distance;
                middle = one;
                id = hash;
            }
        }
        // Over an edge and in another light it is another patch.
        const auto part = [](float value, int parts) { return uint64_t(std::lround((value * 0.5f + 0.5f) * float(parts))); };
        const int light = int(std::lround(spot.lit * 3.0f));
        const uint64_t name = uint64_t(id) << 32 | uint64_t(uint32_t(object) & 0x3fffffu) << 8 | part(spot.normal[0], 3) << 6 |
                              part(spot.normal[1], 3) << 4 | part(spot.normal[2], 3) << 2 | uint64_t(light);
        const auto [chosen, isNew] = patches->emplace(name, -1);
        if (isNew)
            chosen->second = _choose(own, GfVec3f(middle * double(cell)), spot.normal, float(light) / 3.0f, id);
        const int from = chosen->second;
        if (from < 0)
            return GfVec4f(0.0f);
        const Steps steps = _stepsAt(from);
        if (!steps.isSet)
            return at(size_t(from));
        GfVec3f first, second, thereFirst, thereSecond;
        basisOf(spot.normal, &first, &second);
        basisOf(_key.normal[size_t(from)], &thereFirst, &thereSecond);
        const GfVec3f way = spot.place - GfVec3f(middle * double(cell));
        GfVec2f off = steps.pixelsFor(thereFirst * GfDot(way, first) + thereSecond * GfDot(way, second));
        // No farther than the paint goes.
        const float room = std::max(float(_room[size_t(from)]) - 1.5f, 0.0f), most = std::max(std::abs(off[0]), std::abs(off[1]));
        if (most > room)
        {
            const float period = 2.0f * std::max(room, 0.5f);
            for (int k = 0; k < 2; ++k)
            {
                const float turned = std::abs(std::remainder(off[k] + 0.5f * period, 2.0f * period));
                off[k] = std::clamp(turned - 0.5f * period, -room, room);
            }
        }
        return _sample(from, off, _key.object[size_t(from)]);
    }

    int _choose(const Object& own, const GfVec3f& middle, const GfVec3f& normal, float light, uint32_t id) const
    {
        int found = -1;
        float least = std::numeric_limits<float>::max();
        for (size_t i = 0; i < own.choices.size(); ++i)
        {
            const int pixel = own.choices[i];
            const float room = float(_room[size_t(pixel)]) / (0.6f * kPatch);
            const float cost = 3.0f * own.odd[i] + 8.0f * std::abs(_key.lit[size_t(pixel)] - light) +
                               0.8f * (1.0f - GfDot(_key.normal[size_t(pixel)], normal)) + 1.2f * std::max(1.0f - room, 0.0f) +
                               0.8f * (_key.place[size_t(pixel)] - middle).GetLength() / std::max(own.size, 1e-20f) +
                               // So that patches beside each other are not the same.
                               0.35f * float(scramble(id ^ uint32_t(pixel) * 0x9e3779b9u) >> 8) / float(1 << 24);
            if (cost < least)
            {
                least = cost;
                found = pixel;
            }
        }
        return found;
    }

    PaintKey _key;
    std::vector<float> _color;
    std::map<std::pair<std::string, int>, int> _numbers;
    std::vector<char> _usable;
    std::vector<uint8_t> _room;
    std::vector<Object> _objects;
    std::vector<int> _behind, _shadows;
};

bool findPaintKey(const Scene& scene, const Frame& frame, const std::function<bool()>& cancelled, PaintKey* key)
{
    *key = {};
    key->width = frame.width;
    key->height = frame.height;
    key->window = frame.window;
    key->view = frame.view;
    key->projection = frame.projection;
    const std::optional<GfVec3d>& light = frame.settings.markLight;
    key->light = light && light->GetLength() > 0.0 ? light->GetNormalized()
                                                   : frame.view.GetInverse().TransformDir(GfVec3d(kLight)).GetNormalized();
    const size_t pixels = key->size();
    key->object.assign(pixels, -1);
    key->place.assign(pixels, GfVec3f(0.0f));
    key->normal.assign(pixels, GfVec3f(0.0f));
    key->lit.assign(pixels, 0.0f);
    key->away.assign(pixels, 0.0f);
    std::vector<GfVec3f> scales;
    for (const Instance& instance : scene.instances())
        scales.push_back(lengthsOf(instance.transform));
    const Eye eye(scene, frame, key->light);
    if (!forEach(frame.height, cancelled, [&](int y) {
            for (int x = 0; x < frame.width; ++x)
            {
                const Spot spot = eye.look(GfVec2d(x + 0.5, y + 0.5), [&](int instance) { return &scales[size_t(instance)]; });
                const size_t pixel = size_t(y) * size_t(frame.width) + size_t(x);
                key->object[pixel] = spot.instance;
                key->place[pixel] = spot.place;
                key->normal[pixel] = spot.normal;
                key->lit[pixel] = spot.lit;
                key->away[pixel] = spot.away;
            }
        }))
        return false;
    // Only those that are seen.
    std::map<int, int> numbers;
    for (int& object : key->object)
        if (object >= 0)
        {
            const auto [number, isNew] = numbers.emplace(object, int(key->objects.size()));
            if (isNew)
            {
                const Instance& instance = scene.instances()[size_t(object)];
                key->objects.push_back({instance.id ? instance.id->GetString() : std::string(), instance.index, scales[size_t(object)]});
            }
            object = number->second;
        }
    return true;
}

namespace {

// A file is kMark, kHead numbers as text in a line, the objects with a line for each, and then the pixels: how many bytes those
// are in the file, and all first bytes of all pixels, then all second ones and so on, compressed.
const std::string kMark = "usdcc NPR paint key 1\n";
constexpr size_t kBytes = 4 + 12 + 3 + 1 + 4;  // of a pixel
constexpr int kMostSide = 1 << 15;
constexpr size_t kMostPixels = size_t(1) << 28;

void putBytes(const void* from, size_t count, size_t pixel, size_t pixels, size_t first, std::string* planes)
{
    const char* const bytes = static_cast<const char*>(from);
    for (size_t i = 0; i < count; ++i)
        (*planes)[(first + i) * pixels + pixel] = bytes[i];
}

void takeBytes(const std::string& planes, size_t count, size_t pixel, size_t pixels, size_t first, void* to)
{
    char* const bytes = static_cast<char*>(to);
    for (size_t i = 0; i < count; ++i)
        bytes[i] = planes[(first + i) * pixels + pixel];
}

}  // namespace

std::string packPaintKey(const PaintKey& key)
{
    std::ostringstream head;
    head.precision(17);
    head << kMark << key.width << ' ' << key.height << ' ' << key.window.GetMinX() << ' ' << key.window.GetMinY() << ' '
         << key.window.GetWidth() << ' ' << key.window.GetHeight();
    for (const GfMatrix4d* const matrix : {&key.view, &key.projection})
        for (int i = 0; i < 16; ++i)
            head << ' ' << matrix->GetArray()[i];
    head << ' ' << key.light[0] << ' ' << key.light[1] << ' ' << key.light[2] << ' ' << key.objects.size() << '\n';
    for (const PaintKey::Object& object : key.objects)
        head << object.instance << ' ' << object.scale[0] << ' ' << object.scale[1] << ' ' << object.scale[2] << ' '
             << object.path << '\n';
    const size_t pixels = key.size();
    std::string planes(kBytes * pixels, '\0');
    for (size_t i = 0; i < pixels; ++i)
    {
        const int32_t object = key.object[i];
        int8_t normal[3];
        for (int k = 0; k < 3; ++k)
            normal[k] = int8_t(std::lround(std::clamp(key.normal[i][k], -1.0f, 1.0f) * 127.0f));
        const uint8_t lit = uint8_t(std::lround(std::clamp(key.lit[i], 0.0f, 1.0f) * 255.0f));
        putBytes(&object, 4, i, pixels, 0, &planes);
        putBytes(key.place[i].data(), 12, i, pixels, 4, &planes);
        putBytes(normal, 3, i, pixels, 16, &planes);
        putBytes(&lit, 1, i, pixels, 19, &planes);
        putBytes(&key.away[i], 4, i, pixels, 20, &planes);
    }
    std::string packed(TfFastCompression::GetCompressedBufferSize(planes.size()), '\0');
    packed.resize(TfFastCompression::CompressToBuffer(planes.data(), packed.data(), planes.size()));
    head << packed.size() << '\n';
    return head.str() + packed;
}

bool unpackPaintKey(const std::string& bytes, PaintKey* key)
{
    *key = {};
    if (bytes.compare(0, kMark.size(), kMark) != 0)
        return false;
    std::istringstream in(bytes);
    in.seekg(std::streamoff(kMark.size()));
    int left = 0, low = 0, wide = 0, high = 0;
    in >> key->width >> key->height >> left >> low >> wide >> high;
    for (GfMatrix4d* const matrix : {&key->view, &key->projection})
        for (int i = 0; i < 16; ++i)
            in >> matrix->GetArray()[i];
    size_t count = 0;
    in >> key->light[0] >> key->light[1] >> key->light[2] >> count;
    if (!in || key->width < 1 || key->height < 1 || wide < 1 || high < 1 || key->width > kMostSide || key->height > kMostSide ||
        key->size() > kMostPixels || count > key->size())
        return false;
    key->window = GfRect2i(GfVec2i(left, low), wide, high);
    for (size_t i = 0; i < count; ++i)
    {
        PaintKey::Object object;
        in >> object.instance >> object.scale[0] >> object.scale[1] >> object.scale[2];
        in.get();
        if (!std::getline(in, object.path))
            return false;
        key->objects.push_back(std::move(object));
    }
    size_t size = 0;
    in >> size;
    if (!in || in.get() != '\n')
        return false;
    const size_t from = size_t(in.tellg()), pixels = key->size();
    if (from > bytes.size() || size != bytes.size() - from || size == 0)
        return false;
    std::string planes(kBytes * pixels, '\0');
    TfErrorMark mark;  // whoever asks says what is wrong
    const bool isWhole = TfFastCompression::DecompressFromBuffer(bytes.data() + from, planes.data(), size, planes.size()) == planes.size();
    mark.Clear();
    if (!isWhole)
        return false;
    key->object.resize(pixels);
    key->place.resize(pixels);
    key->normal.resize(pixels);
    key->lit.resize(pixels);
    key->away.resize(pixels);
    for (size_t i = 0; i < pixels; ++i)
    {
        int32_t object = -1;
        int8_t normal[3];
        uint8_t lit = 0;
        takeBytes(planes, 4, i, pixels, 0, &object);
        takeBytes(planes, 12, i, pixels, 4, key->place[i].data());
        takeBytes(planes, 3, i, pixels, 16, normal);
        takeBytes(planes, 1, i, pixels, 19, &lit);
        takeBytes(planes, 4, i, pixels, 20, &key->away[i]);
        if (object < -1 || object >= int(count))
            return false;
        for (int k = 0; k < 3; ++k)
            if (!std::isfinite(key->place[i][k]))
                return false;
        key->object[i] = object;
        key->normal[i] = GfVec3f(float(normal[0]), float(normal[1]), float(normal[2])).GetNormalized();
        key->lit[i] = float(lit) / 255.0f;
    }
    return true;
}

bool writePaintKey(const std::string& path, const PaintKey& key, std::string* problem)
{
    if (const std::string folder = TfGetPathName(path); !folder.empty())
        TfMakeDirs(folder, -1, true);
    TfAtomicOfstreamWrapper file(path);
    std::string reason;
    if (file.Open(&reason))
    {
        const std::string bytes = packPaintKey(key);
        file.GetStream().write(bytes.data(), std::streamsize(bytes.size()));
        file.GetStream().flush();
        if (!file.GetStream())
            reason = "the disk may be full";
        else if (file.Commit(&reason))
            return true;
    }
    *problem = "can't write '" + path + "': " + reason;
    return false;
}

std::shared_ptr<const Painting> makePainting(PaintKey key, std::vector<float> color)
{
    return color.size() == 4 * key.size() && key.size() > 0 ? std::make_shared<const Painting>(std::move(key), std::move(color)) : nullptr;
}

std::shared_ptr<const Painting> PaintingCache::find(const std::string& image, const std::string& key, std::string* problem)
{
    double times[2] = {0.0, 0.0};
    ArchGetModificationTime(image.c_str(), &times[0]);
    ArchGetModificationTime(key.c_str(), &times[1]);
    if (image != _image || key != _key || times[0] != _times[0] || times[1] != _times[1])
    {
        _image = image;
        _key = key;
        std::copy(std::begin(times), std::end(times), _times);
        _painting = nullptr;
        _problem.clear();
        PaintKey read;
        std::ifstream file(key, std::ios::binary);
        std::ostringstream bytes;
        bytes << file.rdbuf();
        if (!file || !unpackPaintKey(bytes.str(), &read))
            _problem = "'" + key + "' is not the key of a painted frame";
        else if (std::vector<float> color = readImage(image, read.width, read.height, &_problem); !color.empty())
        {
            WorkParallelForN(color.size() / 4, [&](size_t begin, size_t end) {
                for (size_t i = 4 * begin; i < 4 * end; i += 4)
                    for (size_t k = i; k < i + 3; ++k)
                        color[k] = linearOfDisplay(color[k]) * color[i + 3];
            });
            _painting = makePainting(std::move(read), std::move(color));
        }
    }
    if (problem)
        *problem = _problem;
    return _painting;
}

bool layPainting(const Scene& scene, const Frame& frame, const Painting& painting, const std::function<bool()>& cancelled,
                 Image* image)
{
    const PaintKey& key = painting.key();
    const Eye eye(scene, frame, key.light);
    const std::vector<Instance>& instances = scene.instances();
    std::vector<int> numbers;
    for (const Instance& instance : instances)
        numbers.push_back(instance.id ? painting.numberOf(instance.id->GetString(), instance.index) : -1);
    const auto scaleOf = [&](int instance) {
        const int number = numbers[size_t(instance)];
        return number < 0 ? nullptr : &key.objects[size_t(number)].scale;
    };

    const int fine = frame.settings.preview || frame.isRough ? 1 : kFine;
    const auto isNearly = [](const GfMatrix4d& a, const GfMatrix4d& b) { return GfIsClose(a, b, 1e-9); };
    const bool isSameView = key.width == frame.width && key.height == frame.height && key.window == frame.window &&
                            isNearly(key.view, frame.view) && isNearly(key.projection, frame.projection);
    // Where the painted frame has what is behind everything: that is as far away as one likes.
    const GfMatrix4d toPainted = key.view * key.projection;
    const auto behindAt = [&](const GfVec2d& at) {
        if (isSameView)
            return GfVec2f(at);
        const GfVec3d from = eye.through(at, -1.0), way = (eye.through(at, 1.0) - from).GetNormalized();
        GfVec4d clip = GfVec4d(way[0], way[1], way[2], 0.0) * toPainted;
        // Without a perspective all ways are the same, and it stays in the picture.
        if (!(clip[3] > 1e-9))
        {
            const GfRect2i& own = frame.window;
            clip = GfVec4d(2.0 * (at[0] - own.GetMinX()) / own.GetWidth() - 1.0, 2.0 * (at[1] - own.GetMinY()) / own.GetHeight() - 1.0, 0.0, 1.0);
        }
        return GfVec2f(float(key.window.GetMinX() + (0.5 * clip[0] / clip[3] + 0.5) * key.window.GetWidth()),
                       float(key.window.GetMinY() + (0.5 * clip[1] / clip[3] + 0.5) * key.window.GetHeight()));
    };

    const int columns = (frame.width + kTile - 1) / kTile, rows = (frame.height + kTile - 1) / kTile;
    return forEach(columns * rows, cancelled, [&](int tile) {
        const int left = tile % columns * kTile, low = tile / columns * kTile;
        const int right = std::min(left + kTile, frame.width), top = std::min(low + kTile, frame.height);
        // With a pixel around it, for what is beside.
        const int wide = (right - left + 2) * fine, high = (top - low + 2) * fine;
        std::vector<Spot> spots(size_t(wide) * size_t(high));
        const auto placeOf = [&](int x, int y) {
            return GfVec2d(left - 1 + (x + 0.5) / fine, low - 1 + (y + 0.5) / fine);
        };
        for (int y = 0; y < high; ++y)
            for (int x = 0; x < wide; ++x)
                spots[size_t(y) * size_t(wide) + size_t(x)] = eye.look(placeOf(x, y), scaleOf);
        const auto spotAt = [&](int x, int y) -> const Spot& { return spots[size_t(y) * size_t(wide) + size_t(x)]; };
        const auto numberOf = [&](const Spot& spot) { return spot.instance < 0 ? -1 : numbers[size_t(spot.instance)]; };
        const auto isKnown = [&](const Spot& spot) { return spot.instance < 0 || numbers[size_t(spot.instance)] >= 0; };
        const auto litFrom = [&](const GfVec2d& place, const Spot& spot) {
            return [&, place](const GfVec3f& way) { return eye.litBeside(place, spot, way, *scaleOf(spot.instance)); };
        };
        // Of the pixels of the tile and those around it, whether they show what they did.
        const int across = right - left + 2;
        std::vector<char> isSame(size_t(across) * size_t(top - low + 2), 0);
        for (int y = low - 1; isSameView && y <= top; ++y)
            for (int x = left - 1; x <= right; ++x)
            {
                const Spot& spot = spotAt((x - left + 1) * fine + fine / 2, (y - low + 1) * fine + fine / 2);
                const bool isIn = x >= 0 && y >= 0 && x < frame.width && y < frame.height;
                const size_t pixel = isIn ? size_t(y) * size_t(frame.width) + size_t(x) : 0;
                isSame[size_t(y - low + 1) * size_t(across) + size_t(x - left + 1)] =
                    !isIn || (isKnown(spot) && painting.isSame(pixel, numberOf(spot), spot) &&
                              (spot.instance < 0 || !painting.isLeft(pixel, spot, litFrom(GfVec2d(x + 0.5, y + 0.5), spot))));
            }
        const auto isStill = [&](int x, int y) {
            for (int dy = 0; dy <= 2; ++dy)
                for (int dx = 0; dx <= 2; ++dx)
                    if (!isSame[size_t(y - low + dy) * size_t(across) + size_t(x - left + dx)])
                        return false;
            return true;
        };
        const auto stepsAt = [&](int x, int y) {
            const Spot& here = spotAt(x, y);
            const auto along = [&](int dx, int dy, GfVec3f* step) {
                bool isFound = false;
                for (const int side : {1, -1})
                {
                    const int ox = x + side * dx, oy = y + side * dy;
                    if (ox < 0 || oy < 0 || ox >= wide || oy >= high || spotAt(ox, oy).instance != here.instance)
                        continue;
                    const GfVec3f way = (spotAt(ox, oy).place - here.place) * float(side * fine);
                    if (!isFound || way.GetLengthSq() < step->GetLengthSq())
                        *step = way;
                    isFound = true;
                }
                return isFound;
            };
            Steps steps;
            const bool hasRight = along(1, 0, &steps.right), hasUp = along(0, 1, &steps.up);
            steps.isSet = hasRight && hasUp;
            return steps;
        };

        Painting::Patches patches;
        for (int y = low; y < top; ++y)
            for (int x = left; x < right; ++x)
            {
                const size_t pixel = size_t(y) * size_t(frame.width) + size_t(x);
                GfVec4f paint(0.0f);
                float much = 1.0f;  // how much of it is the painting's
                if (isStill(x, y))
                    paint = painting.at(pixel);
                else
                {
                    int known = 0;
                    for (int i = 0; i < fine * fine; ++i)
                    {
                        const int sx = (x - left + 1) * fine + i % fine, sy = (y - low + 1) * fine + i / fine;
                        const Spot& spot = spotAt(sx, sy);
                        if (!isKnown(spot))
                            continue;
                        ++known;
                        paint += spot.instance < 0 ? painting.backgroundAt(behindAt(placeOf(sx, sy)))
                                                   : painting.paintAt(numberOf(spot), spot, stepsAt(sx, sy), &patches,
                                                                       litFrom(placeOf(sx, sy), spot));
                    }
                    paint /= float(fine * fine);
                    much = float(known) / float(fine * fine);
                }
                if (!(much > 0.0f))
                    continue;
                for (std::vector<float>* const color : {&image->color, &image->direct})
                    if (!color->empty())
                        for (int k = 0; k < 4; ++k)
                            (*color)[4 * pixel + size_t(k)] = (*color)[4 * pixel + size_t(k)] * (1.0f - much) + paint[k];
                if (!image->reflected.empty())
                    for (size_t k = 0; k < 4; ++k)
                        image->reflected[4 * pixel + k] *= 1.0f - much;
                const Spot& middle = spotAt((x - left + 1) * fine + fine / 2, (y - low + 1) * fine + fine / 2);
                if (!isKnown(middle))
                    continue;
                const bool isThere = middle.instance >= 0;
                const Instance* const instance = isThere ? &instances[size_t(middle.instance)] : nullptr;
                image->depth[pixel] = isThere ? middle.depth : 1.0f;
                image->primId[pixel] = isThere ? instance->mesh->placement.primId : -1;
                image->instanceId[pixel] = isThere ? instance->index : -1;
                image->elementId[pixel] = isThere ? instance->mesh->triangleFaces()[size_t(middle.triangle)] : -1;
            }
    });
}

}  // namespace usdcc_npr
