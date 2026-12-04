#include "StaticPack.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace Babylon::StaticPack
{
    namespace
    {
        constexpr size_t HeaderWords = 6;
        constexpr size_t GeometryWords = 10;
        constexpr size_t EntryWords = 25; // 5 u32, then 10 f64 at 4-byte alignment
        constexpr uint32_t WideIndices = 1;

        template<typename T>
        T Read(const std::byte* at)
        {
            T value;
            std::memcpy(&value, at, sizeof(value));
            return value;
        }

        bool InData(uint64_t offset, uint64_t bytes, uint64_t dataBytes)
        {
            return offset % 4 == 0 && offset + bytes <= dataBytes;
        }

        template<typename Index>
        bool IndicesBelow(const std::byte* indices, uint32_t count, uint32_t vertexCount)
        {
            for (uint32_t i = 0; i < count; ++i)
            {
                Index value;
                std::memcpy(&value, indices + size_t{i} * sizeof(Index), sizeof(Index));
                if (value >= vertexCount)
                {
                    return false;
                }
            }
            return true;
        }

        Result Fail(View& view, Error error, uint32_t item = 0)
        {
            view = {};
            return {error, item};
        }
    }

    Result Parse(const std::byte* bytes, size_t size, View& view)
    {
        view = {};
        if (bytes == nullptr || size < HeaderWords * 4)
        {
            return Fail(view, Error::Size);
        }
        if (Read<uint32_t>(bytes) != Magic)
        {
            return Fail(view, Error::Magic);
        }
        if (Read<uint32_t>(bytes + 4) != Version)
        {
            return Fail(view, Error::Version);
        }
        const uint32_t geometryCount = Read<uint32_t>(bytes + 8);
        const uint32_t entryCount = Read<uint32_t>(bytes + 12);
        const uint32_t instanceCount = Read<uint32_t>(bytes + 16);
        const uint32_t dataBytes = Read<uint32_t>(bytes + 20);
        const uint64_t head = (HeaderWords + GeometryWords * uint64_t{geometryCount} + EntryWords * uint64_t{entryCount}) * 4;
        const uint64_t dataStart = head + uint64_t{instanceCount} * InstanceBytes;
        if (dataStart + dataBytes != size)
        {
            return Fail(view, Error::Size);
        }
        const std::byte* data = bytes + dataStart;

        view.Geometries.reserve(geometryCount);
        const std::byte* at = bytes + HeaderWords * 4;
        for (uint32_t index = 0; index < geometryCount; ++index, at += GeometryWords * 4)
        {
            Geometry geometry{};
            geometry.VertexCount = Read<uint32_t>(at);
            geometry.IndexCount = Read<uint32_t>(at + 4);
            const uint32_t flags = Read<uint32_t>(at + 8);
            if ((flags >> (1 + StreamCount)) != 0 || (flags & (2u << Position)) == 0)
            {
                return Fail(view, Error::GeometryFlags, index);
            }
            if (geometry.VertexCount == 0 || geometry.IndexCount == 0 || geometry.IndexCount % 3 != 0)
            {
                return Fail(view, Error::GeometryCounts, index);
            }
            geometry.WideIndices = (flags & WideIndices) != 0;
            if (!geometry.WideIndices && geometry.VertexCount > 0x10000)
            {
                return Fail(view, Error::IndexWidth, index);
            }
            for (uint32_t stream = 0; stream < StreamCount; ++stream)
            {
                if ((flags & (2u << stream)) == 0)
                {
                    continue;
                }
                const uint32_t offset = Read<uint32_t>(at + 12 + stream * 4);
                if (!InData(offset, uint64_t{geometry.VertexCount} * StreamComponents[stream] * 4, dataBytes))
                {
                    return Fail(view, Error::StreamRange, index);
                }
                geometry.Streams[stream] = data + offset;
            }
            const uint32_t indexOffset = Read<uint32_t>(at + 36);
            if (!InData(indexOffset, uint64_t{geometry.IndexCount} * (geometry.WideIndices ? 4 : 2), dataBytes))
            {
                return Fail(view, Error::IndexRange, index);
            }
            geometry.Indices = data + indexOffset;
            const bool below = geometry.WideIndices
                ? IndicesBelow<uint32_t>(geometry.Indices, geometry.IndexCount, geometry.VertexCount)
                : IndicesBelow<uint16_t>(geometry.Indices, geometry.IndexCount, geometry.VertexCount);
            if (!below)
            {
                return Fail(view, Error::IndexValue, index);
            }
            view.Geometries.push_back(geometry);
        }

        view.Entries.reserve(entryCount);
        for (uint32_t index = 0; index < entryCount; ++index, at += EntryWords * 4)
        {
            Entry entry{};
            entry.Geometry = Read<uint32_t>(at);
            entry.FirstInstance = Read<uint32_t>(at + 4);
            entry.InstanceCount = Read<uint32_t>(at + 8);
            entry.Group = Read<uint32_t>(at + 12);
            entry.Flags = Read<uint32_t>(at + 16);
            if (entry.Geometry >= geometryCount)
            {
                return Fail(view, Error::EntryGeometry, index);
            }
            if (entry.InstanceCount == 0 || uint64_t{entry.FirstInstance} + entry.InstanceCount > instanceCount)
            {
                return Fail(view, Error::EntryInstances, index);
            }
            auto& bounds = entry.Bounds;
            for (size_t i = 0; i < BoundsCount; ++i)
            {
                bounds[i] = Read<double>(at + 20 + i * 8);
                if (!std::isfinite(bounds[i]))
                {
                    return Fail(view, Error::EntryBounds, index);
                }
            }
            if (bounds[3] < 0 || bounds[4] > bounds[7] || bounds[5] > bounds[8] || bounds[6] > bounds[9])
            {
                return Fail(view, Error::EntryBounds, index);
            }
            view.Entries.push_back(entry);
        }

        view.Instances = bytes + head;
        view.InstanceCount = instanceCount;
        for (uint64_t i = 0; i < uint64_t{instanceCount} * 16; ++i)
        {
            if (!std::isfinite(Read<float>(view.Instances + i * 4)))
            {
                return Fail(view, Error::InstanceValue, static_cast<uint32_t>(i));
            }
        }
        return {Error::None, 0};
    }

    const char* Describe(Error error)
    {
        switch (error)
        {
            case Error::None: return "none";
            case Error::Size: return "the size does not match the counts";
            case Error::Magic: return "not a static pack";
            case Error::Version: return "another version";
            case Error::GeometryFlags: return "a geometry's flags are unknown or it has no positions";
            case Error::GeometryCounts: return "a geometry has no vertices or no whole triangles";
            case Error::StreamRange: return "a stream lies outside the data";
            case Error::IndexWidth: return "16-bit indices for more than 65536 vertices";
            case Error::IndexRange: return "the indices lie outside the data";
            case Error::IndexValue: return "an index names a vertex the geometry lacks";
            case Error::EntryGeometry: return "an entry names a geometry the pack lacks";
            case Error::EntryInstances: return "an entry draws instances the pack lacks";
            case Error::EntryBounds: return "an entry's bounds are not finite or not ordered";
            case Error::InstanceValue: return "an instance matrix is not finite";
        }
        return "unknown";
    }

#if defined(_MSC_VER) && !defined(__clang__)
#pragma fp_contract(off)
#endif
#if defined(__GNUC__) && !defined(__clang__)
    __attribute__((optimize("fp-contract=off")))
#endif
    bool OutsidePlanes(const double* bounds, const double* planes)
    {
#if defined(__clang__)
#pragma clang fp contract(off)
#endif
        const double radius = bounds[3];
        if (radius < 0)
        {
            return false;
        }
        const double x = bounds[0], y = bounds[1], z = bounds[2];
        for (size_t plane = 0; plane < 24; plane += 4)
        {
            const double nx = planes[plane], ny = planes[plane + 1], nz = planes[plane + 2], d = planes[plane + 3];
            if (nx * x + ny * y + nz * z + d <= -radius ||
                nx * bounds[nx >= 0 ? 7 : 4] + ny * bounds[ny >= 0 ? 8 : 5] + nz * bounds[nz >= 0 ? 9 : 6] + d < 0)
            {
                return true;
            }
        }
        return false;
    }
#if defined(_MSC_VER) && !defined(__clang__)
#pragma fp_contract(on)
#endif

    Choice::Choice(const std::vector<Entry>& entries)
        : m_entries{entries}
    {
    }

    Choice::Lists Choice::ByKey(const uint32_t* entries, size_t count) const
    {
        Lists lists;
        lists.Offsets.assign(size_t{m_keyCount} + 1, 0);
        for (size_t i = 0; i < count; ++i)
        {
            ++lists.Offsets[m_keys[entries[i]] + 1];
        }
        for (size_t key = 0; key < m_keyCount; ++key)
        {
            lists.Offsets[key + 1] += lists.Offsets[key];
        }
        lists.Entries.resize(count);
        std::vector<uint32_t> next{lists.Offsets.begin(), lists.Offsets.end() - 1};
        for (size_t i = 0; i < count; ++i)
        {
            lists.Entries[next[m_keys[entries[i]]]++] = entries[i];
        }
        return lists;
    }

    Choice::Refusal Choice::SetKeys(const uint32_t* keys, size_t count)
    {
        if (count != m_entries.size())
        {
            return Refusal::KeyCount;
        }
        uint32_t keyCount = 0;
        for (size_t i = 0; i < count; ++i)
        {
            if (keys[i] >= count)
            {
                return Refusal::KeyValue;
            }
            keyCount = std::max(keyCount, keys[i] + 1);
        }
        m_keys.assign(keys, keys + count);
        m_keyCount = keyCount;
        m_selections.clear();
        std::vector<uint32_t> all(count);
        for (size_t i = 0; i < count; ++i)
        {
            all[i] = static_cast<uint32_t>(i);
        }
        m_selections.emplace(0, ByKey(all.data(), all.size()));
        return Refusal::None;
    }

    Choice::Refusal Choice::SetSelection(uint32_t id, const uint32_t* entries, size_t count)
    {
        if (m_keys.size() != m_entries.size() || m_selections.empty())
        {
            return Refusal::NoKeys;
        }
        if (id == 0)
        {
            return Refusal::SelectionId;
        }
        std::vector<uint32_t> sorted{entries, entries + count};
        std::sort(sorted.begin(), sorted.end());
        for (size_t i = 0; i < sorted.size(); ++i)
        {
            if (sorted[i] >= m_entries.size())
            {
                return Refusal::EntryValue;
            }
            if (i > 0 && sorted[i] == sorted[i - 1])
            {
                return Refusal::EntryTwice;
            }
        }
        if (sorted.empty())
        {
            m_selections.erase(id);
        }
        else
        {
            m_selections.insert_or_assign(id, ByKey(sorted.data(), sorted.size()));
        }
        return Refusal::None;
    }

    void Choice::SetShown(const uint32_t* shown, size_t count)
    {
        m_shown.resize(count);
        for (size_t i = 0; i < count; ++i)
        {
            m_shown[i] = shown[i] != 0 ? 1 : 0;
        }
    }

    bool Choice::HasSelection(uint32_t id) const
    {
        return m_selections.count(id) != 0;
    }

    Choice::Counts Choice::Collect(uint32_t key, uint32_t selection, const double* planes, std::vector<uint32_t>& drawn) const
    {
        drawn.clear();
        Counts counts{};
        const auto found = m_selections.find(selection);
        if (found == m_selections.end() || key >= m_keyCount)
        {
            return counts;
        }
        const Lists& lists = found->second;
        for (uint32_t at = lists.Offsets[key]; at < lists.Offsets[key + 1]; ++at)
        {
            const uint32_t index = lists.Entries[at];
            const Entry& entry = m_entries[index];
            if (entry.Group < m_shown.size() && m_shown[entry.Group] == 0)
            {
                ++counts.Hidden;
            }
            else if (planes != nullptr && OutsidePlanes(entry.Bounds.data(), planes))
            {
                ++counts.Outside;
            }
            else
            {
                drawn.push_back(index);
                ++counts.Drawn;
            }
        }
        return counts;
    }

    const char* Describe(Choice::Refusal refusal)
    {
        switch (refusal)
        {
            case Choice::Refusal::None: return "none";
            case Choice::Refusal::KeyCount: return "not one key per entry";
            case Choice::Refusal::KeyValue: return "a key at or past the entry count";
            case Choice::Refusal::NoKeys: return "a selection before the keys";
            case Choice::Refusal::SelectionId: return "selection 0 is every entry";
            case Choice::Refusal::EntryValue: return "a selection names an entry the pack lacks";
            case Choice::Refusal::EntryTwice: return "a selection names an entry twice";
        }
        return "unknown";
    }

    uint32_t Binding::RowKey() const
    {
        uint32_t key = 0;
        for (size_t slot = 0; slot < RowAtSlot.size(); ++slot)
        {
            key |= RowAtSlot[slot] << (2 * slot);
        }
        return key;
    }

    Binding::Refusal Bind(
        const std::map<std::string, uint32_t>& locations,
        const std::map<uint32_t, uint32_t>& builtIns,
        const std::array<uint32_t, StreamCount>& streamLocations,
        Binding& binding)
    {
        binding = {};
        std::array<bool, StreamCount> read{};
        std::array<bool, 4> slotTaken{};
        uint32_t worlds = 0;
        for (const auto& [name, location] : locations)
        {
            const auto world = std::find(WorldNames.begin(), WorldNames.end(), name);
            if (world != WorldNames.end())
            {
                const auto slot = builtIns.find(location);
                if (slot == builtIns.end())
                {
                    return Binding::Refusal::World;
                }
                if (slot->second >= slotTaken.size() || slotTaken[slot->second])
                {
                    return Binding::Refusal::Slots;
                }
                slotTaken[slot->second] = true;
                binding.RowAtSlot[slot->second] = static_cast<uint32_t>(world - WorldNames.begin());
                ++worlds;
                continue;
            }
            const auto stream = std::find(StreamNames.begin(), StreamNames.end(), name);
            if (stream == StreamNames.end())
            {
                return Binding::Refusal::Attribute;
            }
            const auto index = static_cast<size_t>(stream - StreamNames.begin());
            if (location != streamLocations[index])
            {
                return Binding::Refusal::Location;
            }
            read[index] = true;
        }
        if (worlds != WorldNames.size())
        {
            return Binding::Refusal::World;
        }
        if (builtIns.size() != WorldNames.size())
        {
            return Binding::Refusal::Slots;
        }
        for (uint32_t stream = 0; stream < StreamCount; ++stream)
        {
            if (read[stream])
            {
                binding.Streams[binding.StreamsUsed++] = static_cast<Stream>(stream);
            }
        }
        return Binding::Refusal::None;
    }

    const char* Describe(Binding::Refusal refusal)
    {
        switch (refusal)
        {
            case Binding::Refusal::None: return "none";
            case Binding::Refusal::Attribute: return "an attribute the pack lacks";
            case Binding::Refusal::Location: return "a stream at another location";
            case Binding::Refusal::World: return "world0 to world3 not read as instance attributes";
            case Binding::Refusal::Slots: return "instance slots other than world0 to world3";
        }
        return "unknown";
    }

    void PermuteRows(const float* instances, size_t count, const std::array<uint32_t, 4>& rowAtSlot, float* out)
    {
        for (size_t instance = 0; instance < count; ++instance)
        {
            for (size_t slot = 0; slot < rowAtSlot.size(); ++slot)
            {
                std::memcpy(out + instance * 16 + slot * 4, instances + instance * 16 + rowAtSlot[slot] * 4, 4 * sizeof(float));
            }
        }
    }
}
