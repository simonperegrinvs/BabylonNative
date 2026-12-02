#pragma once

#include <bgfx/bgfx.h>
#include <optional>
#include <string>

namespace Babylon::Graphics
{
    class DeviceContext;

    struct Rect
    {
        float X{};
        float Y{};
        float Width{};
        float Height{};

        bool Equals(const Rect& other) const;
    };

    class FrameBuffer final
    {
    public:
        FrameBuffer(DeviceContext& context, bgfx::FrameBufferHandle handle, uint16_t width, uint16_t height, bool defaultBackBuffer, bool hasDepth, bool hasStencil, int8_t depthStencilAttachmentIndex = -1, bool isMultisampled = false, uint8_t depthOneVolumeAttachmentMask = 0);
        ~FrameBuffer();

        FrameBuffer(const FrameBuffer&) = delete;
        FrameBuffer& operator=(const FrameBuffer&) = delete;

        void Dispose();

        bgfx::FrameBufferHandle Handle() const;
        uint16_t Width() const;
        uint16_t Height() const;
        bool DefaultBackBuffer() const;
        bool IsMultisampled() const;

        void Bind();
        void Unbind();

        // Floating-point colors preserve HDR values through bgfx's clear palette.
        // More than 16 distinct palette colors in a physical frame throws rather than overwriting pending clears.
        // ignoreScissor clears the whole framebuffer regardless of the current scissor.
        void Clear(bgfx::Encoder& encoder, uint16_t flags, float r, float g, float b, float a, float depth, uint8_t stencil, uint8_t colorAttachmentMask = UINT8_MAX, bool ignoreScissor = false);
        void SetViewPort(float x, float y, float width, float height);
        void SetScissor(float x, float y, float width, float height);
        // Adopts a scissor without starting a view, for the next draw after Bind. WebGL scissor state is
        // global rather than per framebuffer, so a newly bound framebuffer inherits the current one.
        void InheritScissor(float x, float y, float width, float height);
        void Submit(bgfx::Encoder& encoder, bgfx::ProgramHandle programHandle, uint8_t flags);
        void Compute(bgfx::Encoder& encoder, bgfx::ProgramHandle programHandle, uint32_t numX, uint32_t numY, uint32_t numZ);
        void SetStencil(bgfx::Encoder& encoder, uint32_t stencilState);
        void Blit(bgfx::Encoder& encoder, bgfx::TextureHandle dst, uint16_t dstX, uint16_t dstY, bgfx::TextureHandle src, uint16_t srcX = 0, uint16_t srcY = 0, uint16_t width = UINT16_MAX, uint16_t height = UINT16_MAX);

        bool HasDepth() const { return m_hasDepth; }
        bool HasStencil() const { return m_hasStencil; }

        // Names the views this frame buffer draws into from now on, for bgfx's per-view statistics
        // and for graphics debuggers.
        void SetName(std::string name);

        // WebGL2's invalidateFramebuffer: the attachments named need not keep what was drawn into
        // them. The view that drew last does not store them, and a later draw takes a new view and
        // finds them undefined. Bits 0 to 7 name the color attachments.
        static constexpr uint16_t INVALIDATE_DEPTH{1 << 8};
        static constexpr uint16_t INVALIDATE_STENCIL{1 << 9};
        void Invalidate(uint16_t attachments);

        // Rendered upside down so rows are stored in GL order on a top-left-origin backend.
        // Viewport and scissor rects are mirrored to match (see RENDER_TARGET_TRANSFORM_UNIFORM_NAME).
        void SetGLRowOrder(bool glRowOrder) { m_glRowOrder = glRowOrder; }
        bool GLRowOrder() const { return m_glRowOrder; }

    private:
        Rect ToTargetRect(const Rect& rect, float height) const;
        Rect GetBgfxScissor(float x, float y, float width, float height) const;
        void SetBgfxViewPortAndScissor(const Rect& viewPort, const Rect& scissor);

        DeviceContext& m_deviceContext;
        const uintptr_t m_deviceID{};

        bgfx::FrameBufferHandle m_handle{};
        const uint16_t m_width{};
        const uint16_t m_height{};
        const bool m_defaultBackBuffer{};
        const bool m_useDeviceBackBuffer{};
        const bool m_hasDepth{};
        const bool m_hasStencil{};
        const bool m_isMultisampled{};
        const uint8_t m_depthOneVolumeAttachmentMask{};

        std::optional<bgfx::ViewId> m_viewId{};

        // What m_viewId's clear was set to, so Invalidate can set it again with discard flags.
        struct ViewClear
        {
            uint16_t Flags{};
            bool UsePalette{};
            uint32_t Color{};
            float Depth{1.0f};
            uint8_t Stencil{};
            uint8_t PaletteIndices[8]{};
        };
        ViewClear m_viewClear{};
        void SetViewClear(uint16_t flags) const;

        // Generation that m_viewId was acquired in. A mid-frame view flush resets the device's
        // view counter, which makes a retained id sort after freshly acquired ones; comparing
        // against DeviceContext::ViewIdGeneration() detects that and forces a re-acquire.
        uint32_t m_viewIdGeneration{0};

        Rect m_bgfxViewPort{0.0f, 0.0f, 1.0f, 1.0f};
        Rect m_desiredViewPort{0.0f, 0.0f, 1.0f, 1.0f};

        Rect m_bgfxScissor{};
        Rect m_desiredScissor{};

        std::string m_name{};
        // Takes the next view for this frame buffer, with its name.
        void AcquireView();

        bool m_disposed{};
        bool m_glRowOrder{};
        int8_t m_depthStencilAttachmentIndex{-1};
    };
}
