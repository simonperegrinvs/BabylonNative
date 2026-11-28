#include <cmath>
#include <Babylon/Graphics/Platform.h>
#include <Babylon/Graphics/DeviceQueries.h>
#include "DeviceImpl.h"

#import <AppKit/AppKit.h>
#import <QuartzCore/QuartzCore.h>

namespace Babylon::Graphics
{
    void DeviceImpl::ConfigureBgfxSwapChain(bgfx::SwapChain& swapChain, WindowT window)
    {
        swapChain.nwh = window;
    }

    void DeviceImpl::ConfigureBgfxRenderType(bgfx::Init& /*init*/)
    {
    }

#if defined(VULKAN)
    void DeviceImpl::ResizeRenderSurface(WindowT window, uint32_t width, uint32_t height)
    {
        if (window != nullptr)
        {
            ((CAMetalLayer*)window).drawableSize = CGSizeMake(width, height);
        }
    }
#endif

    float GetDevicePixelRatio(WindowT window)
    {
        float scale = static_cast<float>(((CAMetalLayer*)window).contentsScale);
        if (std::isinf(scale) || scale <= 0)
        {
            scale = NSScreen.mainScreen.backingScaleFactor;
        }
        return scale;
    }
}
