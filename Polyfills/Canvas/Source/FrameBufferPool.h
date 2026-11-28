#pragma once

#include <Babylon/Graphics/DeviceContext.h>
#include <Babylon/Graphics/FrameBuffer.h>

namespace Babylon::Polyfills
{
    inline bgfx::TextureFormat::Enum CanvasDepthStencilFormat()
    {
        return bgfx::isTextureValid(0, false, 1, bgfx::TextureFormat::D24S8, BGFX_TEXTURE_RT)
            ? bgfx::TextureFormat::D24S8 : bgfx::TextureFormat::D32FS8;
    }

    class FrameBufferPool final
    {
    public:
        struct PoolBuffer
        {
            Graphics::FrameBuffer* frameBuffer;
            bool isAvailable;
        };
        Graphics::FrameBuffer* Acquire();
        void Add(int nBuffers);
        void Clear();
        void Release(Graphics::FrameBuffer* frameBuffer);
        void SetDimensions(int width, int height);
        void SetGraphicsContext(Graphics::DeviceContext *graphicsContext);
        const std::vector<PoolBuffer>& GetPoolBuffers();

    private:
        static constexpr int DEFAULT_DIMENSION = 256;

        std::vector<PoolBuffer> mPoolBuffers{};
        Graphics::DeviceContext* m_graphicsContext;
        int m_available{0};
        int m_width{DEFAULT_DIMENSION};
        int m_height{DEFAULT_DIMENSION};
    };
}
