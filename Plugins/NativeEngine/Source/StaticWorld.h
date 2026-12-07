#pragma once

#include <sf2_static.h>

#include <bgfx/bgfx.h>
#include <gsl/gsl>

#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <vector>

namespace Babylon
{
    namespace Graphics
    {
        class DeviceContext;
    }

    // The GPU side of a static pack. The host's sf2-static crate (sf2_static.h) reads and checks the pack and
    // owns the choice of what a draw submits: the keys, selections, shown groups and the cull. This class holds
    // one vertex buffer per stream and one index buffer per index width, each holding every geometry one after
    // another, and the instances' world matrices. The script makes one world per map. A draw keeps the program,
    // uniforms, state and textures a stand-in mesh bound, and submits the entries of that stand-in's key with
    // these buffers.
    class StaticWorld final
    {
    public:
        // Throws when the bytes are not a whole pack of this version.
        StaticWorld(Graphics::DeviceContext& deviceContext, gsl::span<const uint8_t> bytes);
        ~StaticWorld();

        StaticWorld(const StaticWorld&) = delete;
        StaticWorld& operator=(const StaticWorld&) = delete;

        void Dispose();
        // False once disposed, or after the device that made the buffers was lost.
        bool Usable() const;

        // The crate's world, for its choice (sf2_static_set_keys, sf2_static_collect and the rest).
        Sf2StaticWorld* Choice() const { return m_choice.get(); }
        uint32_t EntryCount() const { return static_cast<uint32_t>(m_entries.size()); }
        uint32_t InstanceCountOf(uint32_t index) const { return m_entries[index].InstanceCount; }
        // Every instance's world matrix (16 floats each, pack order), for sf2_static_gather_rows.
        const float* InstanceMatrices() const { return m_instances.data(); }
        uint32_t InstanceCount() const { return m_instanceCount; }

        // The instance buffer whose slots hold the world rows `binding` reads there, made on first use.
        bgfx::VertexBufferHandle Instances(const Sf2StaticBinding& binding);
        // Whether entry `index`'s geometry has every stream `binding` reads.
        bool Reads(uint32_t index, const Sf2StaticBinding& binding) const;
        // Binds entry `index`'s streams (those `binding` reads, from stream 0), indices and instances. Binds
        // nothing and returns false when the entry's geometry lacks one of the streams.
        bool Bind(bgfx::Encoder* encoder, uint32_t index, const Sf2StaticBinding& binding, bgfx::VertexBufferHandle instances) const;
        // The same with some of its instances, gathered in a transient buffer (sf2_static_gather_rows).
        bool Bind(bgfx::Encoder* encoder, uint32_t index, const Sf2StaticBinding& binding, const bgfx::InstanceDataBuffer& gathered) const;

    private:
        // Where a geometry sits in the shared buffers.
        struct Placement
        {
            std::array<uint32_t, SF2_STATIC_STREAM_COUNT> FirstVertex{};
            uint32_t VertexCount{};
            uint32_t FirstIndex{};
            uint32_t IndexCount{};
            bool Wide{};
            uint32_t StreamMask{};
        };

        // What a draw of an entry binds.
        struct Entry
        {
            uint32_t Geometry;
            uint32_t FirstInstance;
            uint32_t InstanceCount;
        };

        struct ChoiceDeleter
        {
            void operator()(Sf2StaticWorld* world) const { sf2_static_free(world); }
        };

        void Destroy();
        // Binds entry `index`'s streams and indices once Reads holds.
        void BindGeometry(bgfx::Encoder* encoder, uint32_t index, const Sf2StaticBinding& binding) const;

        Graphics::DeviceContext& m_deviceContext;
        const uintptr_t m_deviceID{};

        std::unique_ptr<Sf2StaticWorld, ChoiceDeleter> m_choice;
        std::vector<Entry> m_entries;
        std::vector<Placement> m_placements;
        std::vector<float> m_instances;
        uint32_t m_instanceCount{};

        std::array<bgfx::VertexBufferHandle, SF2_STATIC_STREAM_COUNT> m_streams{};
        bgfx::IndexBufferHandle m_indices16{bgfx::kInvalidHandle};
        bgfx::IndexBufferHandle m_indices32{bgfx::kInvalidHandle};
        std::map<uint32_t, bgfx::VertexBufferHandle> m_instanceBuffers;

        bool m_disposed{};
    };
}
