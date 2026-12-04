#include "Program.h"

#include <arcana/tracing/trace_region.h>

#include <cassert>
#include <cstring>
#include <stdexcept>

namespace
{
    void InitUniformInfos(
        bgfx::ShaderHandle shader,
        const std::map<std::string, uint8_t>& uniformStages,
        const std::map<std::string, std::string>& uniformNames,
        std::map<uint16_t, Babylon::UniformInfo>& uniformInfos,
        std::map<std::string, uint16_t>& uniformNameToIndex,
        std::map<uint8_t, bgfx::UniformHandle>& samplerStates,
        std::map<uint8_t, bgfx::UniformHandle>& samplers)
    {
        const uint16_t numUniforms = bgfx::getShaderUniforms(shader);
        std::vector<bgfx::UniformHandle> uniforms{numUniforms};
        bgfx::getShaderUniforms(shader, uniforms.data(), gsl::narrow_cast<uint16_t>(uniforms.size()));

        for (uint16_t index = 0; index < numUniforms; index++)
        {
            bgfx::UniformInfo info{};
            const bgfx::UniformHandle handle = uniforms[index];
            bgfx::getUniformInfo(handle, info);
            const auto itStage = uniformStages.find(info.name);
            uniformInfos.emplace(std::make_pair(handle.idx, Babylon::UniformInfo{itStage == uniformStages.end() ? uint8_t{} : itStage->second, handle, info.type, info.num}));
            if (info.type == bgfx::UniformType::Sampler)
            {
                samplers.emplace(itStage == uniformStages.end() ? uint8_t{} : itStage->second, handle);
            }
            const auto originalName = uniformNames.find(info.name);
            const std::string_view compiledName{info.name};
            const std::string_view statePrefix{Babylon::Graphics::SAMPLER_STATE_UNIFORM_PREFIX};
            if (originalName == uniformNames.end() && compiledName.starts_with(statePrefix))
            {
                const auto sampler = uniformStages.find(std::string{compiledName.substr(statePrefix.size())});
                if (sampler != uniformStages.end())
                {
                    samplerStates.emplace(sampler->second, handle);
                    continue;
                }
            }
            uniformNameToIndex[originalName == uniformNames.end() ? info.name : originalName->second] = handle.idx;
        }
    }

    class ScopedShader
    {
    public:
        explicit ScopedShader(bgfx::ShaderHandle handle) : Handle{handle} {}
        ScopedShader(const ScopedShader&) = delete;
        ScopedShader& operator=(const ScopedShader&) = delete;
        ~ScopedShader() { bgfx::destroy(Handle); }
        const bgfx::ShaderHandle Handle;
    };

    bgfx::ProgramHandle CreateProgram(const ScopedShader& vertex, const ScopedShader& fragment)
    {
        const auto handle = bgfx::createProgram(vertex.Handle, fragment.Handle, false);
        if (!bgfx::isValid(handle))
        {
            throw std::runtime_error{"Failed to allocate graphics program: bgfx programs "
                + std::to_string(bgfx::getStats()->numPrograms) + "/" + std::to_string(bgfx::getCaps()->limits.maxPrograms)};
        }
        return handle;
    }

    bgfx::ProgramHandle CreateProgram(const ScopedShader& compute)
    {
        const auto handle = bgfx::createProgram(compute.Handle, false);
        if (!bgfx::isValid(handle))
        {
            throw std::runtime_error{"Failed to allocate compute program: bgfx programs "
                + std::to_string(bgfx::getStats()->numPrograms) + "/" + std::to_string(bgfx::getCaps()->limits.maxPrograms)};
        }
        return handle;
    }

    ScopedShader CreateShader(const std::shared_ptr<Babylon::Graphics::BgfxShaderInfo>& shaderInfo, gsl::span<const uint8_t> bytes, const char* stage)
    {
        const auto limit = bgfx::getCaps()->limits.maxTextureSamplers;
        for (const auto& [name, stage] : shaderInfo->UniformStages)
        {
            if (stage >= limit)
            {
                throw std::runtime_error{"Shader sampler '" + name + "' uses slot " + std::to_string(stage)
                    + "; device sampler limit is " + std::to_string(limit)};
            }
        }
        using ShaderInfoPtr = std::shared_ptr<Babylon::Graphics::BgfxShaderInfo>;
        static auto ShaderInfoReleaseFn = [](void*, void* userData) {
            delete reinterpret_cast<ShaderInfoPtr*>(userData);
        };
        const auto handle = bgfx::createShader(bgfx::makeRef(
            bytes.data(), static_cast<uint32_t>(bytes.size()),
            ShaderInfoReleaseFn, new ShaderInfoPtr{shaderInfo}));
        if (!bgfx::isValid(handle))
        {
            throw std::runtime_error{"Failed to allocate " + std::string{stage} + " shader: bgfx shaders "
                + std::to_string(bgfx::getStats()->numShaders) + "/" + std::to_string(bgfx::getCaps()->limits.maxShaders)};
        }
        return ScopedShader{handle};
    }
}

namespace Babylon
{
    Program::Program(Graphics::DeviceContext& deviceContext)
        : m_deviceContext{deviceContext}
        , m_deviceID{deviceContext.GetDeviceId()}
        , m_handle{bgfx::kInvalidHandle}
    {
    }

    Program::~Program()
    {
        Dispose();
    }

    void Program::Initialize(std::shared_ptr<Graphics::BgfxShaderInfo> shaderInfo)
    {
        std::scoped_lock lock{m_lifetimeMutex};
        if (!m_disposed)
        {
            InitializeGraphics(std::move(shaderInfo));
        }
    }

    void Program::InitializeCompute(std::shared_ptr<Graphics::BgfxShaderInfo> shaderInfo)
    {
        std::scoped_lock lock{m_lifetimeMutex};
        if (!m_disposed)
        {
            InitializeComputeShader(std::move(shaderInfo));
        }
    }

    void Program::InitializeGraphics(std::shared_ptr<Graphics::BgfxShaderInfo> shaderInfo)
    {
        arcana::trace_region region{"Program::Initialize"};

        auto vertexShader = CreateShader(shaderInfo, shaderInfo->VertexBytes, "vertex");
        InitUniformInfos(vertexShader.Handle, shaderInfo->UniformStages, shaderInfo->UniformNames, m_uniformInfos, m_uniformNameToIndex, m_samplerStateUniforms, m_samplerUniforms);

        auto fragmentShader = CreateShader(shaderInfo, shaderInfo->FragmentBytes, "fragment");
        InitUniformInfos(fragmentShader.Handle, shaderInfo->UniformStages, shaderInfo->UniformNames, m_uniformInfos, m_uniformNameToIndex, m_samplerStateUniforms, m_samplerUniforms);

        m_handle = CreateProgram(vertexShader, fragmentShader);
        m_vertexAttributeLocations = shaderInfo->VertexAttributeLocations;

        std::map<std::string, uint32_t> builtInSlots = shaderInfo->BuiltInInstanceDataSlots;
        if (builtInSlots.empty())
        {
            uint32_t builtInCount{};
            for (const auto& [name, location] : m_vertexAttributeLocations)
            {
                builtInCount += Graphics::IsBuiltInInstanceAttributeName(name) ? 1 : 0;
            }
            uint32_t slot{builtInCount};
            for (const auto& [name, location] : m_vertexAttributeLocations)
            {
                if (Graphics::IsBuiltInInstanceAttributeName(name))
                {
                    builtInSlots.emplace(name, --slot);
                }
            }
        }

        m_builtInInstanceDataSlots.clear();
        for (const auto& [name, slot] : builtInSlots)
        {
            const auto location = m_vertexAttributeLocations.find(name);
            if (location == m_vertexAttributeLocations.end())
            {
                throw std::runtime_error{"Built-in instance attribute '" + name + "' has no shader location."};
            }
            if (slot >= Graphics::MAX_INSTANCE_DATA_SLOT_COUNT)
            {
                throw std::runtime_error{"Built-in instance attribute '" + name + "' has an invalid i_data slot."};
            }
            if (!m_builtInInstanceDataSlots.emplace(location->second, slot).second)
            {
                throw std::runtime_error{"Multiple built-in instance attributes use the same shader location."};
            }
        }

        // Cached rather than looked up per draw: DrawInternal consults this on every single draw,
        // and m_uniformInfos is stable for the lifetime of the program.
        m_renderTargetTransformUniform = GetUniformInfo(Graphics::RENDER_TARGET_TRANSFORM_UNIFORM_NAME);
    }

    void Program::InitializeComputeShader(std::shared_ptr<Graphics::BgfxShaderInfo> shaderInfo)
    {
        arcana::trace_region region{"Program::InitializeCompute"};

        auto computeShader = CreateShader(shaderInfo, shaderInfo->ComputeBytes, "compute");
        InitUniformInfos(computeShader.Handle, shaderInfo->UniformStages, shaderInfo->UniformNames, m_uniformInfos, m_uniformNameToIndex, m_samplerStateUniforms, m_samplerUniforms);

        m_handle = CreateProgram(computeShader);
    }

    void Program::InitializeTransformFeedback(std::shared_ptr<Graphics::BgfxShaderInfo> shaderInfo)
    {
        std::scoped_lock lock{m_lifetimeMutex};
        if (m_disposed)
        {
            return;
        }
        InitializeComputeShader(shaderInfo);
        m_vertexAttributeLocations = shaderInfo->VertexAttributeLocations;
        m_transformFeedbackParams = GetUniformInfo(Graphics::TRANSFORM_FEEDBACK_PARAMS_UNIFORM);
        m_transformFeedbackInputLayout = GetUniformInfo(Graphics::TRANSFORM_FEEDBACK_INPUT_LAYOUT_UNIFORM);
        if (m_transformFeedbackParams == nullptr)
        {
            throw std::runtime_error{"Transform feedback program is missing its parameter uniform."};
        }
        m_transformFeedbackInputCount = static_cast<uint32_t>(m_vertexAttributeLocations.size());
    }

    void Program::SetSources(std::string vertexSource, std::string fragmentSource)
    {
        m_vertexSource = std::move(vertexSource);
        m_fragmentSource = std::move(fragmentSource);
    }

    bgfx::ProgramHandle Program::GetOrCreateInstancedVariant(const std::map<std::string, uint32_t>& instancedAttributes, ShaderProvider& shaderProvider)
    {
        if (instancedAttributes.empty())
        {
            return m_handle;
        }

        const auto it = m_instancedVariants.find(instancedAttributes);
        if (it != m_instancedVariants.end())
        {
            return it->second;
        }

        auto shaderInfo = shaderProvider.Get(m_vertexSource, m_fragmentSource, instancedAttributes);

        auto vertexShader = CreateShader(shaderInfo, shaderInfo->VertexBytes, "vertex");
        auto fragmentShader = CreateShader(shaderInfo, shaderInfo->FragmentBytes, "fragment");
        bgfx::ProgramHandle handle = CreateProgram(vertexShader, fragmentShader);

        m_instancedVariants.emplace(instancedAttributes, handle);
        return handle;
    }

    bool Program::Disposed() const
    {
        std::scoped_lock lock{m_lifetimeMutex};
        return m_disposed;
    }

    void Program::Dispose()
    {
        std::scoped_lock lock{m_lifetimeMutex};
        m_disposed = true;
        const bool sameDevice = m_deviceID == m_deviceContext.GetDeviceId();

        if (bgfx::isValid(m_handle))
        {
            if (sameDevice)
            {
                bgfx::destroy(m_handle);
            }

            m_handle = BGFX_INVALID_HANDLE;
        }

        for (auto& [key, handle] : m_instancedVariants)
        {
            if (sameDevice && bgfx::isValid(handle))
            {
                bgfx::destroy(handle);
            }
        }
        m_instancedVariants.clear();

        m_changedUniforms.clear();
        m_uniforms.clear();
        m_uniformNameToIndex.clear();
        m_uniformInfos.clear();
        m_samplerUniforms.clear();
        m_samplerStateUniforms.clear();
        m_vertexAttributeLocations.clear();
        m_builtInInstanceDataSlots.clear();
        m_transformFeedbackParams = nullptr;
        m_transformFeedbackInputLayout = nullptr;
        m_transformFeedbackInputCount = 0;
    }

    void Program::SetUniform(bgfx::UniformHandle handle, gsl::span<const float> data, size_t elementLength)
    {
        const auto [itValue, added] = m_uniforms.try_emplace(handle.idx);
        UniformValue& value = itValue->second;

        const auto itUniformInfo{m_uniformInfos.find(handle.idx)};

        if (itUniformInfo != m_uniformInfos.end())
        {
            elementLength = std::min(itUniformInfo->second.MaxElementLength, elementLength);
        }

        // The same bytes again leave the uniform as the last draw sent it.
        if (!added && value.ElementLength == elementLength && value.Data.size() == data.size() &&
            (data.empty() || std::memcmp(value.Data.data(), data.data(), data.size_bytes()) == 0))
        {
            return;
        }

        if (!value.Changed)
        {
            value.Changed = true;
            m_changedUniforms.emplace_back(handle.idx, &value);
        }

        value.Data.assign(data.begin(), data.end());

        // bgfx reads a type-dependent number of floats per array element from uniform data.
        assert((itUniformInfo == m_uniformInfos.end() || [&]() {
            constexpr size_t VECTOR_COMPONENT_COUNT = 4;
            constexpr size_t MATRIX3_DIMENSION = 3;
            constexpr size_t MATRIX4_DIMENSION = 4;
            size_t floatsPerElement{};
            switch (itUniformInfo->second.Type)
            {
                case bgfx::UniformType::Vec4:
                    floatsPerElement = VECTOR_COMPONENT_COUNT;
                    break;
                case bgfx::UniformType::Mat3:
                    floatsPerElement = MATRIX3_DIMENSION * MATRIX3_DIMENSION;
                    break;
                case bgfx::UniformType::Mat4:
                    floatsPerElement = MATRIX4_DIMENSION * MATRIX4_DIMENSION;
                    break;
                default:
                    return false;
            }
            return value.Data.size() == floatsPerElement * elementLength;
        }()));

        value.ElementLength = static_cast<uint16_t>(elementLength);
    }

    void Program::ClearChangedUniforms()
    {
        for (const auto& changed : m_changedUniforms)
        {
            changed.second->Changed = false;
        }
        m_changedUniforms.clear();
    }

    const UniformInfo* Program::GetUniformInfo(const std::string& name) const
    {
        const auto itUniformIndex = m_uniformNameToIndex.find(name);
        if (itUniformIndex == m_uniformNameToIndex.end())
        {
            return nullptr;
        }

        const auto itUniformInfo = m_uniformInfos.find(itUniformIndex->second);
        if (itUniformInfo == m_uniformInfos.end())
        {
            return nullptr;
        }

        return &itUniformInfo->second;
    }
}
