#include "ImagePreparation.h"

#include <bimg/encode.h>
#include <bx/simd_t.h>

#include <atomic>
#include <cstring>

namespace Babylon::ImagePreparation
{
    namespace
    {
        std::atomic<uint32_t> s_steps{static_cast<uint32_t>(Steps::Library)};
        std::atomic<uint32_t> s_short{0};
        std::atomic<uint32_t> s_compared{0};
        std::atomic<uint32_t> s_different{0};

        Steps CurrentSteps()
        {
            return static_cast<Steps>(s_steps.load(std::memory_order_relaxed));
        }

        bool IsPlain2D(const bimg::ImageContainer& image)
        {
            return !bimg::isVolume(image) && image.m_numLayers == 1 && !image.m_cubeMap && image.m_numMips == 1 && image.m_offset == 0;
        }

        bool SameBytes(const bimg::ImageContainer* a, const bimg::ImageContainer* b)
        {
            return a != nullptr && b != nullptr &&
                   a->m_format == b->m_format && a->m_width == b->m_width && a->m_height == b->m_height &&
                   a->m_numMips == b->m_numMips && a->m_size == b->m_size &&
                   std::memcmp(a->m_data, b->m_data, a->m_size) == 0;
        }

        // Runs the step the mode asks for. `library` and `shorter` each return a new image or null.
        template<typename LibraryT, typename ShorterT>
        bimg::ImageContainer* Run(bool known, LibraryT&& library, ShorterT&& shorter)
        {
            const Steps steps{known ? CurrentSteps() : Steps::Library};
            if (steps == Steps::Library)
            {
                return library();
            }

            bimg::ImageContainer* made{shorter()};
            s_short.fetch_add(1, std::memory_order_relaxed);
            if (steps == Steps::Short)
            {
                return made;
            }

            bimg::ImageContainer* expected{library()};
            s_compared.fetch_add(1, std::memory_order_relaxed);
            if (!SameBytes(expected, made))
            {
                s_different.fetch_add(1, std::memory_order_relaxed);
            }
            if (made != nullptr)
            {
                bimg::imageFree(made);
            }
            return expected;
        }

        // RGB8 to RGBA8. bimg unpacks each channel to byte / 255.0f and packs it back as
        // uint8(byte / 255.0f * 255.0f + 0.5f), which is the byte it started from for all 256 of them, and
        // gives the alpha it has no source for 1.0f, which packs to 255.
        bimg::ImageContainer* WidenRgb8(bx::AllocatorI& allocator, const bimg::ImageContainer& image)
        {
            bimg::ImageContainer* output{bimg::imageAlloc(&allocator, bimg::TextureFormat::RGBA8,
                static_cast<uint16_t>(image.m_width), static_cast<uint16_t>(image.m_height), static_cast<uint16_t>(image.m_depth),
                image.m_numLayers, image.m_cubeMap, false)};
            if (output == nullptr)
            {
                return nullptr;
            }

            output->m_orientation = image.m_orientation;
            output->m_parser = image.m_parser;

            const uint8_t* src{static_cast<const uint8_t*>(image.m_data)};
            uint8_t* dst{static_cast<uint8_t*>(output->m_data)};
            const size_t pixels{static_cast<size_t>(image.m_width) * image.m_height};
            for (size_t index = 0; index < pixels; ++index, src += 3, dst += 4)
            {
                dst[0] = src[0];
                dst[1] = src[1];
                dst[2] = src[2];
                dst[3] = 255;
            }

            return output;
        }

        // The next two functions are bimg's (src/image.cpp, Copyright 2011-2025 Branimir Karadzic, BSD 2-clause,
        // https://github.com/bkaradzic/bimg/blob/master/LICENSE), which keeps them private. They are repeated as
        // written there so the same operations run on the same values.
        BX_SIMD_INLINE bx::simd128_t SimdToLinear(bx::simd128_t _a)
        {
            using namespace bx;
            const simd128_t f12_92   = simd128_ld(12.92f, 12.92f, 12.92f, 1.0f);
            const simd128_t f0_055   = simd128_ld(0.055f, 0.055f, 0.055f, 0.0f);
            const simd128_t f1_055   = simd128_ld(1.055f, 1.055f, 1.055f, 1.0f);
            const simd128_t f2_4     = simd128_ld(2.4f, 2.4f, 2.4f, 1.0f);
            const simd128_t f0_04045 = simd128_ld(0.04045f, 0.04045f, 0.04045f, 0.0f);
            const simd128_t lo       = simd_f32_div(_a, f12_92);
            const simd128_t tmp0     = simd_f32_add(_a, f0_055);
            const simd128_t tmp1     = simd_f32_div(tmp0, f1_055);
            const simd128_t hi       = simd_f32_pow(tmp1, f2_4);
            const simd128_t mask     = simd_f32_cmple(_a, f0_04045);
            const simd128_t result   = simd_selb(mask, lo, hi);

            return result;
        }

        BX_SIMD_INLINE bx::simd128_t SimdToGamma(bx::simd128_t _a)
        {
            using namespace bx;
            const simd128_t f12_92     = simd128_ld(12.92f, 12.92f, 12.92f, 1.0f);
            const simd128_t f0_055     = simd128_ld(0.055f, 0.055f, 0.055f, 0.0f);
            const simd128_t f1_055     = simd128_ld(1.055f, 1.055f, 1.055f, 1.0f);
            const simd128_t f1o2_4     = simd128_ld(1.0f / 2.4f, 1.0f / 2.4f, 1.0f / 2.4f, 1.0f);
            const simd128_t f0_0031308 = simd128_ld(0.0031308f, 0.0031308f, 0.0031308f, 0.0f);
            const simd128_t lo         = simd_f32_mul(_a, f12_92);
            const simd128_t absa       = simd_f32_abs(_a);
            const simd128_t tmp0       = simd_f32_pow(absa, f1o2_4);
            const simd128_t tmp1       = simd_f32_mul(tmp0, f1_055);
            const simd128_t hi         = simd_f32_sub(tmp1, f0_055);
            const simd128_t mask       = simd_f32_cmple(_a, f0_0031308);
            const simd128_t result     = simd_selb(mask, lo, hi);

            return result;
        }

        // What bimg's sRGB downsample makes of a byte before it adds four pixels up: the byte as a fraction, then
        // linear. It depends on the byte and its channel alone, so it is worked out once for each of the 256 bytes
        // of each channel, by bimg's own operations on a pixel that holds the byte in all four channels.
        // Lanes[channel][byte] holds the value in the channel's lane and zero bits in the others, so the four
        // channels of a pixel are put together with a bitwise or.
        struct LinearTable
        {
            BX_ALIGN_DECL_16(float Lanes[4][256][4]);

            LinearTable()
            {
                using namespace bx;
                const simd128_t unpack = simd128_ld(1.0f / 255.0f, 1.0f / (256.0f * 255.0f), 1.0f / (65536.0f * 255.0f), 1.0f / (16777216.0f * 255.0f));
                const simd128_t umask  = simd128_ld(0xffu, 0xff00u, 0xff0000u, 0xff000000u);
                const simd128_t wflip  = simd128_ld(0u, 0u, 0u, 0x80000000u);
                const simd128_t wadd   = simd128_ld(0.0f, 0.0f, 0.0f, 32768.0f * 65536.0f);

                for (uint32_t byte = 0; byte < 256; ++byte)
                {
                    const uint32_t pixel{byte * 0x01010101u};
                    const simd128_t abgr  = simd128_splat(pixel);
                    const simd128_t abgrm = simd_and(abgr, umask);
                    const simd128_t abgrx = simd_xor(abgrm, wflip);
                    const simd128_t abgrf = simd_i32_itof(abgrx);
                    const simd128_t abgrc = simd_f32_add(abgrf, wadd);
                    const simd128_t abgrn = simd_f32_mul(abgrc, unpack);
                    const simd128_t abgrl = SimdToLinear(abgrn);

                    BX_ALIGN_DECL_16(float linear[4]);
                    simd_st(linear, abgrl);
                    for (uint32_t channel = 0; channel < 4; ++channel)
                    {
                        for (uint32_t lane = 0; lane < 4; ++lane)
                        {
                            Lanes[channel][byte][lane] = lane == channel ? linear[channel] : 0.0f;
                        }
                    }
                }
            }
        };

        // bimg::imageRgba8Downsample2x2 with _srgb true, for a 2D image: the same sum, the same power and the
        // same packing, with the four linear values of each pixel read from the table.
        void DownsampleSrgb(void* _dst, uint32_t _width, uint32_t _height, uint32_t _srcPitch, uint32_t _dstPitch, const void* _src)
        {
            const uint32_t dstWidth  = _width / 2;
            const uint32_t dstHeight = _height / 2;

            if (0 == dstWidth || 0 == dstHeight)
            {
                return;
            }

            static const LinearTable table;
            const uint8_t* src = static_cast<const uint8_t*>(_src);

            using namespace bx;
            const simd128_t pack   = simd128_ld(1.0f, 256.0f * 0.5f, 65536.0f, 16777216.0f * 0.5f);
            const simd128_t pmask  = simd128_ld(0xffu, 0x7f80u, 0xff0000u, 0x7f800000u);
            const simd128_t quater = simd128_splat(0.25f);
            const simd128_t scale  = simd128_splat(255.0f);
            const simd128_t half   = simd128_splat(0.5f);

            const auto linear = [](const uint8_t* pixel) {
                return simd_or(
                    simd_or(simd128_ld(table.Lanes[0][pixel[0]]), simd128_ld(table.Lanes[1][pixel[1]])),
                    simd_or(simd128_ld(table.Lanes[2][pixel[2]]), simd128_ld(table.Lanes[3][pixel[3]])));
            };

            for (uint32_t yy = 0, ystep = _srcPitch * 2; yy < dstHeight; ++yy, src += ystep)
            {
                uint8_t* dst = static_cast<uint8_t*>(_dst) + _dstPitch * yy;
                const uint8_t* rgba = src;
                for (uint32_t xx = 0; xx < dstWidth; ++xx, rgba += 8, dst += 4)
                {
                    const simd128_t abgr0l = linear(rgba);
                    const simd128_t abgr1l = linear(rgba + 4);
                    const simd128_t abgr2l = linear(rgba + _srcPitch);
                    const simd128_t abgr3l = linear(rgba + _srcPitch + 4);

                    const simd128_t sum0   = simd_f32_add(abgr0l, abgr1l);
                    const simd128_t sum1   = simd_f32_add(abgr2l, abgr3l);
                    const simd128_t sum2   = simd_f32_add(sum0, sum1);
                    const simd128_t avg0   = simd_f32_mul(sum2, quater);
                    const simd128_t avg1   = SimdToGamma(avg0);

                    const simd128_t bytes  = simd_f32_min(scale, simd_f32_add(simd_f32_mul(avg1, scale), half));
                    const simd128_t avg2   = simd_f32_mul(bytes, pack);
                    const simd128_t ftoi0  = simd_f32_ftoi_trunc(avg2);
                    const simd128_t ftoi1  = simd_and(ftoi0, pmask);
                    const simd128_t zwxy   = simd128_x32_swiz_zwxy(ftoi1);
                    const simd128_t tmp0   = simd_or(ftoi1, zwxy);
                    const simd128_t yyyy   = simd128_x32_swiz_yyyy(tmp0);
                    const simd128_t tmp1   = simd_i32_add(yyyy, yyyy);
                    const simd128_t result = simd_or(tmp0, tmp1);

                    simd_x32_st1(dst, result);
                }
            }
        }

        // bimg::imageGenerateMips for one sRGB RGBA8 2D image: the same container and the same level order,
        // each level made from the one before it.
        bimg::ImageContainer* GenerateSrgbMips(bx::AllocatorI& allocator, const bimg::ImageContainer& image)
        {
            bimg::ImageContainer* output{bimg::imageAlloc(&allocator, image.m_format,
                static_cast<uint16_t>(image.m_width), static_cast<uint16_t>(image.m_height), static_cast<uint16_t>(image.m_depth),
                image.m_numLayers, image.m_cubeMap, true)};
            if (output == nullptr)
            {
                return nullptr;
            }

            bimg::ImageMip mip;
            if (bimg::imageGetRawData(image, 0, 0, image.m_data, image.m_size, mip))
            {
                for (uint8_t lod = 0; lod < output->m_numMips; ++lod)
                {
                    bimg::ImageMip srcMip;
                    bimg::imageGetRawData(*output, 0, lod == 0 ? 0 : static_cast<uint8_t>(lod - 1), output->m_data, output->m_size, srcMip);

                    bimg::ImageMip dstMip;
                    bimg::imageGetRawData(*output, 0, lod, output->m_data, output->m_size, dstMip);

                    uint8_t* dstData{const_cast<uint8_t*>(dstMip.m_data)};
                    if (lod == 0)
                    {
                        std::memcpy(dstData, mip.m_data, mip.m_size);
                    }
                    else
                    {
                        DownsampleSrgb(dstData, srcMip.m_width, srcMip.m_height, srcMip.m_width * 4, dstMip.m_width * 4, srcMip.m_data);
                    }
                }
            }

            return output;
        }
    }

    void SetSteps(Steps steps)
    {
        s_steps.store(static_cast<uint32_t>(steps), std::memory_order_relaxed);
    }

    Counts GetCounts()
    {
        return {s_short.load(std::memory_order_relaxed), s_compared.load(std::memory_order_relaxed), s_different.load(std::memory_order_relaxed)};
    }

    bimg::ImageContainer* ConvertToRgba8(bx::AllocatorI& allocator, const bimg::ImageContainer& image)
    {
        return Run(
            image.m_format == bimg::TextureFormat::RGB8 && IsPlain2D(image),
            [&]() { return bimg::imageConvert(&allocator, bimg::TextureFormat::RGBA8, image, false); },
            [&]() { return WidenRgb8(allocator, image); });
    }

    bimg::ImageContainer* GenerateMips(bx::AllocatorI& allocator, const bimg::ImageContainer& image, bool srgb)
    {
        // A level with no width or no height is left as it was allocated by both, so its bytes are nobody's:
        // such an image stays with the library, and a comparison never reads them.
        const bool everyLevelWritten{image.m_width == image.m_height};
        return Run(
            srgb && BX_SIMD_SUPPORTED && image.m_format == bimg::TextureFormat::RGBA8 && IsPlain2D(image) && everyLevelWritten,
            [&]() { return bimg::imageGenerateMips(&allocator, image, srgb); },
            [&]() { return GenerateSrgbMips(allocator, image); });
    }
}
