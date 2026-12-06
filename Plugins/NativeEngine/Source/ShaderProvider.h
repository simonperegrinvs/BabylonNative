#pragma once

#include <Babylon/Graphics/BgfxShaderInfo.h>

#include <atomic>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

#ifdef SHADER_COMPILER
#include <Babylon/Plugins/ShaderCompiler.h>
#endif

#include <memory>

namespace Babylon
{
    class ShaderProvider
    {
    public:
        std::shared_ptr<Graphics::BgfxShaderInfo> Get(std::string_view vertexSource, std::string_view fragmentSource, const std::map<std::string, uint32_t>& instancedAttributes = {});

        std::shared_ptr<Graphics::BgfxShaderInfo> GetCompute(std::string_view computeSource);

        std::shared_ptr<Graphics::BgfxShaderInfo> GetTransformFeedback(std::string_view vertexSource, const std::vector<std::string>& varyings);

        // How many programs this provider compiled: what the shader cache did not hold (shaders made at stage time).
        uint32_t Compiles() const
        {
            return m_compiles.load(std::memory_order_relaxed);
        }

    private:
        std::atomic<uint32_t> m_compiles{0};

#ifdef SHADER_COMPILER
        Plugins::ShaderCompiler m_shaderCompiler{};
#endif
    };
}
