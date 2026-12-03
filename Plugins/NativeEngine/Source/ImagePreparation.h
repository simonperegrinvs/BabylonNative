#pragma once

#include <bimg/bimg.h>
#include <bx/allocator.h>

#include <cstdint>

// The steps between a decoded image and the bytes a texture is made from: widening to RGBA8 and the mip chain.
// bimg's own steps are general: its conversion goes through a float per channel, and its sRGB mip chain raises
// five vectors to a power for every pixel it writes. For the two cases an image file almost always is (RGB8
// out of a JPEG, an sRGB RGBA8 mip chain) the same bytes come from shorter steps, kept here.
namespace Babylon::ImagePreparation
{
    enum class Steps : uint32_t
    {
        // bimg's steps, as before. The default.
        Library = 0,
        // The shorter steps where one is known, bimg's elsewhere.
        Short = 1,
        // Both, compared byte by byte and counted (GetCounts). The library's result is the one used.
        Compared = 2,
    };

    void SetSteps(Steps steps);

    struct Counts
    {
        // Results the shorter steps made (Short and Compared).
        uint32_t Short;
        // Results compared with the library's (Compared).
        uint32_t Compared;
        // Compared results that were not the library's bytes.
        uint32_t Different;
    };

    Counts GetCounts();

    // What bimg::imageConvert(&allocator, bimg::TextureFormat::RGBA8, image, false) returns.
    bimg::ImageContainer* ConvertToRgba8(bx::AllocatorI& allocator, const bimg::ImageContainer& image);

    // What bimg::imageGenerateMips(&allocator, image, srgb) returns.
    bimg::ImageContainer* GenerateMips(bx::AllocatorI& allocator, const bimg::ImageContainer& image, bool srgb);
}
