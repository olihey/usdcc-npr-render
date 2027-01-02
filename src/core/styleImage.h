// Pictures from files, for the styles that follow an example.
#pragma once

#include <string>
#include <vector>

namespace usdcc_npr {

// A picture in another size: 4 floats a pixel, not premultiplied. Sharp, as what gets smaller is filtered with a
// Lanczos kernel. Clear pixels give no color to those next to them.
std::vector<float> resizeRgba(const std::vector<float>& rgba, int width, int height, int toWidth, int toHeight);

// A color of a screen, from 0 to 1, as a linear one.
float linearOfDisplay(float display);

// The picture of a file, stretched to a size: 4 floats a pixel, as a screen shows them and not premultiplied, from 0 to
// 1, rows from the bottom. Nothing and an error if it can't be read.
std::vector<float> readImage(const std::string& path, int width, int height, std::string* error);

}  // namespace usdcc_npr
