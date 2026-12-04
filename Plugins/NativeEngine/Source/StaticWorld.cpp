#include "StaticWorld.h"
#include "Babylon/Graphics/DeviceContext.h"

#include <cstring>
#include <limits>
#include <stdexcept>
#include <string>

namespace Babylon
{
    namespace
    {
        // The bgfx attribute each stream is read as (Babylon Native's names: position, normal, tangent, uv, uv2,
        // color).
        constexpr std::array<bgfx::Attrib::Enum, StaticPack::StreamCount> StreamAttributes{
            bgfx::Attrib::Position,
            bgfx::Attrib::Normal,
            bgfx::Attrib::Tangent,
            bgfx::Attrib::TexCoord0,
            bgfx::Attrib::TexCoord1,
            bgfx::Attrib::Color0,
        };

        constexpr size_t InstanceFloats = StaticPack::InstanceBytes / sizeof(float);

        uint32_t Bytes(uint64_t count, uint64_t size, const char* what)
        {
            if (count * size > std::numeric_limits<uint32_t>::max())
            {
                throw std::runtime_error{std::string{"createStaticWorld: the "} + what + " do not fit one buffer"};
            }
            return static_cast<uint32_t>(count * size);
        }
    }

    StaticWorld::StaticWorld(Graphics::DeviceContext& deviceContext, gsl::span<const uint8_t> bytes)
        : m_deviceContext{deviceContext}
        , m_deviceID{deviceContext.GetDeviceId()}
    {
        m_streams.fill(BGFX_INVALID_HANDLE);

        StaticPack::View view;
        const StaticPack::Result result = StaticPack::Parse(reinterpret_cast<const std::byte*>(bytes.data()), bytes.size(), view);
        if (result.Code != StaticPack::Error::None)
        {
            throw std::runtime_error{std::string{"createStaticWorld: "} + StaticPack::Describe(result.Code) + " (item " + std::to_string(result.Item) + ")"};
        }

        // The choice reads the entries by reference, so they are set once, here.
        m_entries = std::move(view.Entries);
        m_instanceCount = view.InstanceCount;
        m_instances.resize(size_t{m_instanceCount} * InstanceFloats);
        if (!m_instances.empty())
        {
            std::memcpy(m_instances.data(), view.Instances, m_instances.size() * sizeof(float));
        }

        std::array<uint64_t, StaticPack::StreamCount> vertices{};
        uint64_t narrowIndices = 0;
        uint64_t wideIndices = 0;
        m_placements.reserve(view.Geometries.size());
        for (const StaticPack::Geometry& geometry : view.Geometries)
        {
            Placement placement{};
            placement.VertexCount = geometry.VertexCount;
            placement.IndexCount = geometry.IndexCount;
            placement.Wide = geometry.WideIndices;
            for (uint32_t stream = 0; stream < StaticPack::StreamCount; ++stream)
            {
                if (geometry.Streams[stream] != nullptr)
                {
                    placement.FirstVertex[stream] = static_cast<uint32_t>(vertices[stream]);
                    placement.StreamMask |= 1u << stream;
                    vertices[stream] += geometry.VertexCount;
                    Bytes(vertices[stream], StaticPack::StreamComponents[stream] * sizeof(float), "vertices");
                }
            }
            uint64_t& indices = geometry.WideIndices ? wideIndices : narrowIndices;
            placement.FirstIndex = static_cast<uint32_t>(indices);
            indices += geometry.IndexCount;
            Bytes(indices, geometry.WideIndices ? sizeof(uint32_t) : sizeof(uint16_t), "indices");
            m_placements.push_back(placement);
        }

        // Nothing below throws: the sizes were checked above.
        for (uint32_t stream = 0; stream < StaticPack::StreamCount; ++stream)
        {
            if (vertices[stream] == 0)
            {
                continue;
            }
            const uint32_t stride = StaticPack::StreamComponents[stream] * sizeof(float);
            const bgfx::Memory* memory = bgfx::alloc(static_cast<uint32_t>(vertices[stream] * stride));
            for (size_t index = 0; index < view.Geometries.size(); ++index)
            {
                const StaticPack::Geometry& geometry = view.Geometries[index];
                if (geometry.Streams[stream] != nullptr)
                {
                    std::memcpy(memory->data + size_t{m_placements[index].FirstVertex[stream]} * stride,
                        geometry.Streams[stream], size_t{geometry.VertexCount} * stride);
                }
            }
            bgfx::VertexLayout layout;
            layout.begin().add(StreamAttributes[stream], static_cast<uint8_t>(StaticPack::StreamComponents[stream]), bgfx::AttribType::Float).end();
            m_streams[stream] = bgfx::createVertexBuffer(memory, layout);
        }

        const auto indexBuffer = [&](bool wide, uint64_t count) {
            const uint32_t size = wide ? sizeof(uint32_t) : sizeof(uint16_t);
            const bgfx::Memory* memory = bgfx::alloc(static_cast<uint32_t>(count * size));
            for (size_t index = 0; index < view.Geometries.size(); ++index)
            {
                const StaticPack::Geometry& geometry = view.Geometries[index];
                if (geometry.WideIndices == wide)
                {
                    std::memcpy(memory->data + size_t{m_placements[index].FirstIndex} * size, geometry.Indices, size_t{geometry.IndexCount} * size);
                }
            }
            return bgfx::createIndexBuffer(memory, wide ? BGFX_BUFFER_INDEX32 : BGFX_BUFFER_NONE);
        };
        if (narrowIndices != 0)
        {
            m_indices16 = indexBuffer(false, narrowIndices);
        }
        if (wideIndices != 0)
        {
            m_indices32 = indexBuffer(true, wideIndices);
        }
    }

    StaticWorld::~StaticWorld()
    {
        Dispose();
    }

    void StaticWorld::Dispose()
    {
        if (m_disposed)
        {
            return;
        }
        if (m_deviceID == m_deviceContext.GetDeviceId())
        {
            Destroy();
        }
        m_instanceBuffers.clear();
        m_disposed = true;
    }

    void StaticWorld::Destroy()
    {
        for (const bgfx::VertexBufferHandle handle : m_streams)
        {
            if (bgfx::isValid(handle))
            {
                bgfx::destroy(handle);
            }
        }
        if (bgfx::isValid(m_indices16))
        {
            bgfx::destroy(m_indices16);
        }
        if (bgfx::isValid(m_indices32))
        {
            bgfx::destroy(m_indices32);
        }
        for (const auto& [key, handle] : m_instanceBuffers)
        {
            bgfx::destroy(handle);
        }
    }

    bool StaticWorld::Usable() const
    {
        return !m_disposed && m_deviceID == m_deviceContext.GetDeviceId();
    }

    bgfx::VertexBufferHandle StaticWorld::Instances(const StaticPack::Binding& binding)
    {
        const uint32_t key = binding.RowKey();
        const auto found = m_instanceBuffers.find(key);
        if (found != m_instanceBuffers.end())
        {
            return found->second;
        }
        if (m_instanceCount == 0)
        {
            return BGFX_INVALID_HANDLE;
        }
        const bgfx::Memory* memory = bgfx::alloc(static_cast<uint32_t>(m_instances.size() * sizeof(float)));
        StaticPack::PermuteRows(m_instances.data(), m_instanceCount, binding.RowAtSlot, reinterpret_cast<float*>(memory->data));
        // bgfx reads an instance buffer by its stride alone; the attributes only give the 64 bytes.
        bgfx::VertexLayout layout;
        layout.begin()
            .add(bgfx::Attrib::TexCoord4, 4, bgfx::AttribType::Float)
            .add(bgfx::Attrib::TexCoord5, 4, bgfx::AttribType::Float)
            .add(bgfx::Attrib::TexCoord6, 4, bgfx::AttribType::Float)
            .add(bgfx::Attrib::TexCoord7, 4, bgfx::AttribType::Float)
            .end();
        const bgfx::VertexBufferHandle handle = bgfx::createVertexBuffer(memory, layout);
        m_instanceBuffers.emplace(key, handle);
        return handle;
    }

    bool StaticWorld::Bind(bgfx::Encoder* encoder, uint32_t index, const StaticPack::Binding& binding, bgfx::VertexBufferHandle instances) const
    {
        const StaticPack::Entry& entry = m_entries[index];
        const Placement& placement = m_placements[entry.Geometry];
        for (uint32_t used = 0; used < binding.StreamsUsed; ++used)
        {
            if ((placement.StreamMask & (1u << binding.Streams[used])) == 0)
            {
                return false;
            }
        }
        for (uint32_t used = 0; used < binding.StreamsUsed; ++used)
        {
            const StaticPack::Stream stream = binding.Streams[used];
            encoder->setVertexBuffer(static_cast<uint8_t>(used), m_streams[stream], placement.FirstVertex[stream], placement.VertexCount);
        }
        encoder->setIndexBuffer(placement.Wide ? m_indices32 : m_indices16, placement.FirstIndex, placement.IndexCount);
        encoder->setInstanceDataBuffer(instances, entry.FirstInstance, entry.InstanceCount);
        return true;
    }
}
