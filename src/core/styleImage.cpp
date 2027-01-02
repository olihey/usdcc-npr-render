#include "core/styleImage.h"

#include <pxr/base/gf/half.h>
#include <pxr/base/work/loops.h>
#include <pxr/imaging/hio/image.h>
#include <pxr/imaging/hio/types.h>

#include <algorithm>
#include <cmath>
#include <cstdint>

using namespace pxr;

namespace usdcc_npr {

namespace {

// How much each pixel of a side counts for one of the new size.
struct Weights
{
    int first = 0;
    std::vector<float> of;
};

float lanczos(float x)
{
    constexpr float kPi = 3.14159265f;
    x = std::abs(x);
    if (x >= 3.0f)
        return 0.0f;
    if (x < 1e-4f)
        return 1.0f;
    return 3.0f * std::sin(kPi * x) * std::sin(kPi * x / 3.0f) / (kPi * kPi * x * x);
}

std::vector<Weights> findWeights(int from, int to)
{
    const float scale = float(from) / float(to);
    const float width = std::max(scale, 1.0f);
    std::vector<Weights> all(static_cast<size_t>(to));
    for (int i = 0; i < to; ++i)
    {
        const float middle = (float(i) + 0.5f) * scale - 0.5f;
        const int first = std::max(int(std::ceil(middle - 3.0f * width)), 0);
        const int last = std::min(int(std::floor(middle + 3.0f * width)), from - 1);
        Weights& weights = all[size_t(i)];
        weights.first = first;
        float sum = 0.0f;
        for (int at = first; at <= last; ++at)
        {
            weights.of.push_back(lanczos((float(at) - middle) / width));
            sum += weights.of.back();
        }
        for (float& weight : weights.of)
            weight /= sum;
    }
    return all;
}

float displayOfLinear(float linear)
{
    return linear <= 0.0031308f ? linear * 12.92f : 1.055f * std::pow(linear, 1.0f / 2.4f) - 0.055f;
}

}  // namespace

float linearOfDisplay(float display)
{
    return display <= 0.04045f ? display / 12.92f : std::pow((display + 0.055f) / 1.055f, 2.4f);
}

std::vector<float> resizeRgba(const std::vector<float>& rgba, int width, int height, int toWidth, int toHeight)
{
    if (width == toWidth && height == toHeight)
        return rgba;
    const std::vector<Weights> across = findWeights(width, toWidth), up = findWeights(height, toHeight);
    // First each row, premultiplied.
    std::vector<float> rows(size_t(toWidth) * size_t(height) * 4, 0.0f);
    WorkParallelForN(size_t(height), [&](size_t begin, size_t end) {
        for (size_t y = begin; y < end; ++y)
            for (size_t x = 0; x < size_t(toWidth); ++x)
            {
                const Weights& weights = across[x];
                float* const to = &rows[(y * size_t(toWidth) + x) * 4];
                for (size_t i = 0; i < weights.of.size(); ++i)
                {
                    const float* const from = &rgba[(y * size_t(width) + size_t(weights.first) + i) * 4];
                    const float weight = weights.of[i] * from[3];
                    for (size_t c = 0; c < 3; ++c)
                        to[c] += weight * from[c];
                    to[3] += weight;
                }
            }
    });
    std::vector<float> resized(size_t(toWidth) * size_t(toHeight) * 4, 0.0f);
    WorkParallelForN(size_t(toHeight), [&](size_t begin, size_t end) {
        for (size_t y = begin; y < end; ++y)
            for (size_t x = 0; x < size_t(toWidth); ++x)
            {
                const Weights& weights = up[y];
                float* const to = &resized[(y * size_t(toWidth) + x) * 4];
                for (size_t i = 0; i < weights.of.size(); ++i)
                    for (size_t c = 0; c < 4; ++c)
                        to[c] += weights.of[i] * rows[((size_t(weights.first) + i) * size_t(toWidth) + x) * 4 + c];
                // The filter goes a little beyond what was there next to an edge.
                const float alpha = std::clamp(to[3], 0.0f, 1.0f);
                for (size_t c = 0; c < 3; ++c)
                    to[c] = alpha > 1e-3f ? std::clamp(to[c] / alpha, 0.0f, 1.0f) : 0.0f;
                to[3] = alpha;
            }
    });
    return resized;
}

std::vector<float> readImage(const std::string& path, int width, int height, std::string* error)
{
    const auto fail = [&](const char* why) {
        if (error)
            *error = std::string("cannot ") + why + " the image '" + path + "'";
        return std::vector<float>();
    };
    const HioImageSharedPtr image = HioImage::OpenForReading(path, 0, 0, HioImage::Auto, true);
    if (!image || image->GetWidth() <= 0 || image->GetHeight() <= 0)
        return fail("open");
    HioImage::StorageSpec storage;
    storage.width = image->GetWidth();
    storage.height = image->GetHeight();
    storage.depth = 1;
    storage.format = image->GetFormat();
    storage.flipped = true;
    const HioType type = HioGetHioType(storage.format);
    const size_t channels = size_t(std::max(HioGetComponentCount(storage.format), 0));
    if (HioIsCompressed(storage.format) || channels < 1 || channels > 4)
        return fail("use");
    std::vector<unsigned char> data(size_t(storage.width) * size_t(storage.height) *
                                    size_t(image->GetBytesPerPixel()));
    storage.data = data.data();
    if (!image->Read(storage))
        return fail("read");

    // Files of whole numbers have colors as a screen shows them, and the others linear ones.
    std::vector<float> rgba(size_t(storage.width) * size_t(storage.height) * 4);
    const auto convert = [&](auto const* const values, auto const& toFloat) {
        for (size_t p = 0; p < rgba.size() / 4; ++p)
        {
            const auto channel = [&](size_t c) { return std::clamp(toFloat(values[p * channels + c], c), 0.0f, 1.0f); };
            const bool hasColor = channels >= 3, hasAlpha = channels == 2 || channels == 4;
            for (size_t c = 0; c < 3; ++c)
                rgba[p * 4 + c] = channel(hasColor ? c : 0);
            rgba[p * 4 + 3] = hasAlpha ? channel(channels - 1) : 1.0f;
        }
    };
    const auto fromLinear = [&](float value, size_t c) {
        const bool isAlpha = (channels == 2 || channels == 4) && c == channels - 1;
        return !(value > 0.0f) ? 0.0f : isAlpha ? value : displayOfLinear(value);
    };
    switch (type)
    {
    case HioTypeUnsignedByte:
    case HioTypeUnsignedByteSRGB:
        convert(data.data(), [](uint8_t value, size_t) { return float(value) / 255.0f; });
        break;
    case HioTypeUnsignedShort:
        convert(reinterpret_cast<const uint16_t*>(data.data()),
                [](uint16_t value, size_t) { return float(value) / 65535.0f; });
        break;
    case HioTypeHalfFloat:
        convert(reinterpret_cast<const GfHalf*>(data.data()),
                [&](GfHalf value, size_t c) { return fromLinear(float(value), c); });
        break;
    case HioTypeFloat:
        convert(reinterpret_cast<const float*>(data.data()), fromLinear);
        break;
    default:
        return fail("use");
    }
    return resizeRgba(rgba, storage.width, storage.height, width, height);
}

}  // namespace usdcc_npr
