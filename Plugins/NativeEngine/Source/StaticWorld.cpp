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
        constexpr std::array<bgfx::Attrib::Enum, SF2_STATIC_STREAM_COUNT> StreamAttributes{
            bgfx::Attrib::Position,
            bgfx::Attrib::Normal,
            bgfx::Attrib::Tangent,
            bgfx::Attrib::TexCoord0,
            bgfx::Attrib::TexCoord1,
            bgfx::Attrib::Color0,
        };

        constexpr size_t InstanceFloats = 16;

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

        Sf2StaticFailure failure{};
        m_choice.reset(sf2_static_parse(bytes.data(), bytes.size(), &failure));
        if (m_choice == nullptr)
        {
            throw std::runtime_error{std::string{"createStaticWorld: "} + sf2_static_describe_error(failure.error) + " (item " + std::to_string(failure.item) + ")"};
        }
        Sf2StaticWorld* world = m_choice.get();

        // The crate checked every offset, count and index against the bytes, which stay alive until this returns.
        const uint32_t entryCount = sf2_static_entry_count(world);
        m_entries.reserve(entryCount);
        for (uint32_t index = 0; index < entryCount; ++index)
        {
            Sf2StaticEntry entry{};
            sf2_static_entry(world, index, &entry);
            m_entries.push_back({entry.geometry, entry.first_instance, entry.instance_count});
        }
        m_instanceCount = sf2_static_instance_count(world);
        m_instances.resize(size_t{m_instanceCount} * InstanceFloats);
        if (!m_instances.empty())
        {
            std::memcpy(m_instances.data(), bytes.data() + sf2_static_instance_offset(world), m_instances.size() * sizeof(float));
        }

        std::vector<Sf2StaticGeometry> geometries(sf2_static_geometry_count(world));
        std::array<uint64_t, SF2_STATIC_STREAM_COUNT> vertices{};
        uint64_t narrowIndices = 0;
        uint64_t wideIndices = 0;
        m_placements.reserve(geometries.size());
        for (uint32_t index = 0; index < geometries.size(); ++index)
        {
            Sf2StaticGeometry& geometry = geometries[index];
            sf2_static_geometry(world, index, &geometry);
            Placement placement{};
            placement.VertexCount = geometry.vertex_count;
            placement.IndexCount = geometry.index_count;
            placement.Wide = geometry.wide_indices != 0;
            placement.StreamMask = geometry.stream_mask;
            for (uint32_t stream = 0; stream < SF2_STATIC_STREAM_COUNT; ++stream)
            {
                if ((geometry.stream_mask & (1u << stream)) != 0)
                {
                    placement.FirstVertex[stream] = static_cast<uint32_t>(vertices[stream]);
                    vertices[stream] += geometry.vertex_count;
                    Bytes(vertices[stream], sf2_static_stream_components(stream) * sizeof(float), "vertices");
                }
            }
            uint64_t& indices = placement.Wide ? wideIndices : narrowIndices;
            placement.FirstIndex = static_cast<uint32_t>(indices);
            indices += geometry.index_count;
            Bytes(indices, placement.Wide ? sizeof(uint32_t) : sizeof(uint16_t), "indices");
            m_placements.push_back(placement);
        }

        // Nothing below throws: the sizes were checked above.
        for (uint32_t stream = 0; stream < SF2_STATIC_STREAM_COUNT; ++stream)
        {
            if (vertices[stream] == 0)
            {
                continue;
            }
            const uint32_t components = sf2_static_stream_components(stream);
            const uint32_t stride = components * sizeof(float);
            const bgfx::Memory* memory = bgfx::alloc(static_cast<uint32_t>(vertices[stream] * stride));
            for (size_t index = 0; index < geometries.size(); ++index)
            {
                const Sf2StaticGeometry& geometry = geometries[index];
                if ((geometry.stream_mask & (1u << stream)) != 0)
                {
                    std::memcpy(memory->data + size_t{m_placements[index].FirstVertex[stream]} * stride,
                        bytes.data() + geometry.stream_offsets[stream], size_t{geometry.vertex_count} * stride);
                }
            }
            bgfx::VertexLayout layout;
            layout.begin().add(StreamAttributes[stream], static_cast<uint8_t>(components), bgfx::AttribType::Float).end();
            m_streams[stream] = bgfx::createVertexBuffer(memory, layout);
        }

        const auto indexBuffer = [&](bool wide, uint64_t count) {
            const uint32_t size = wide ? sizeof(uint32_t) : sizeof(uint16_t);
            const bgfx::Memory* memory = bgfx::alloc(static_cast<uint32_t>(count * size));
            for (size_t index = 0; index < geometries.size(); ++index)
            {
                const Sf2StaticGeometry& geometry = geometries[index];
                if ((geometry.wide_indices != 0) == wide)
                {
                    std::memcpy(memory->data + size_t{m_placements[index].FirstIndex} * size,
                        bytes.data() + geometry.index_offset, size_t{geometry.index_count} * size);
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

    bgfx::VertexBufferHandle StaticWorld::Instances(const Sf2StaticBinding& binding)
    {
        const uint32_t key = sf2_static_row_key(&binding);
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
        // The rows are a binding's, each below 4, so the permutation is made.
        sf2_static_permute_rows(m_instances.data(), m_instanceCount, binding.row_at_slot, reinterpret_cast<float*>(memory->data));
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

    bool StaticWorld::Reads(uint32_t index, const Sf2StaticBinding& binding) const
    {
        const Placement& placement = m_placements[m_entries[index].Geometry];
        for (uint32_t used = 0; used < binding.streams_used; ++used)
        {
            if ((placement.StreamMask & (1u << binding.streams[used])) == 0)
            {
                return false;
            }
        }
        return true;
    }

    void StaticWorld::BindGeometry(bgfx::Encoder* encoder, uint32_t index, const Sf2StaticBinding& binding) const
    {
        const Placement& placement = m_placements[m_entries[index].Geometry];
        for (uint32_t used = 0; used < binding.streams_used; ++used)
        {
            const uint32_t stream = binding.streams[used];
            encoder->setVertexBuffer(static_cast<uint8_t>(used), m_streams[stream], placement.FirstVertex[stream], placement.VertexCount);
        }
        encoder->setIndexBuffer(placement.Wide ? m_indices32 : m_indices16, placement.FirstIndex, placement.IndexCount);
    }

    bool StaticWorld::Bind(bgfx::Encoder* encoder, uint32_t index, const Sf2StaticBinding& binding, bgfx::VertexBufferHandle instances) const
    {
        if (!Reads(index, binding))
        {
            return false;
        }
        BindGeometry(encoder, index, binding);
        const Entry& entry = m_entries[index];
        encoder->setInstanceDataBuffer(instances, entry.FirstInstance, entry.InstanceCount);
        return true;
    }

    bool StaticWorld::Bind(bgfx::Encoder* encoder, uint32_t index, const Sf2StaticBinding& binding, const bgfx::InstanceDataBuffer& gathered) const
    {
        if (!Reads(index, binding))
        {
            return false;
        }
        BindGeometry(encoder, index, binding);
        encoder->setInstanceDataBuffer(&gathered, 0, gathered.num);
        return true;
    }
}
