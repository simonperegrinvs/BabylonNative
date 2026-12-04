#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

// A static world's pack: geometries, entries that draw a geometry's instances, and the instances' world matrices,
// as one block of bytes the script writes once per map. This file reads and checks it, and chooses which entries a
// draw submits; it knows nothing of bgfx, so it is tested on its own.
//
// Layout, version 1, little endian, every offset a multiple of 4:
// - header, 6 u32: magic "SF2S", version, geometry count, entry count, instance count, data bytes;
// - geometries, 10 u32 each: vertex count, index count, flags (bit 0: 32-bit indices; bit 1 + stream: the stream
//   is present), byte offset in the data block of each stream (Stream order; 0 when absent), byte offset of the
//   indices;
// - entries, 5 u32 then 10 f64 each (100 bytes): geometry, first instance, instance count, group, flags, then the
//   bounds in the order OutsidePlanes reads them;
// - instances, 16 f32 each: a world matrix, translation in 12 to 14;
// - the data block: float32 streams and 16- or 32-bit triangle indices.
// The pack ends with the data block.
namespace Babylon::StaticPack
{
    constexpr uint32_t Magic = 0x53324653; // the bytes "SF2S"
    constexpr uint32_t Version = 1;

    enum Stream : uint32_t
    {
        Position,
        Normal,
        Tangent,
        UV,
        UV2,
        Color,
        StreamCount,
    };
    constexpr std::array<uint32_t, StreamCount> StreamComponents{3, 3, 4, 2, 2, 4};

    constexpr uint32_t EntryCasts = 1;
    constexpr uint32_t EntryReceives = 2;

    // An entry's bounds: the bounding sphere's centre and radius, then the world box's least and greatest corner.
    constexpr size_t BoundsCount = 10;

    enum class Error
    {
        None,
        Size,
        Magic,
        Version,
        GeometryFlags,
        GeometryCounts,
        StreamRange,
        IndexWidth,
        IndexRange,
        IndexValue,
        EntryGeometry,
        EntryInstances,
        EntryBounds,
        InstanceValue,
    };

    struct Geometry
    {
        uint32_t VertexCount;
        uint32_t IndexCount;
        bool WideIndices;
        // Pointers into the pack's bytes; nullptr where a stream is absent.
        std::array<const std::byte*, StreamCount> Streams;
        const std::byte* Indices;
    };

    struct Entry
    {
        uint32_t Geometry;
        uint32_t FirstInstance;
        uint32_t InstanceCount;
        uint32_t Group;
        uint32_t Flags;
        std::array<double, BoundsCount> Bounds;
    };

    // Views into the bytes Parse read; valid while those bytes are (the entries are copies).
    struct View
    {
        std::vector<Geometry> Geometries;
        std::vector<Entry> Entries;
        const std::byte* Instances;
        uint32_t InstanceCount;
    };

    struct Result
    {
        Error Code;
        // The geometry, entry or float the error is about, where there is one.
        uint32_t Item;
    };

    constexpr size_t InstanceBytes = 64;

    // Reads and checks a whole pack. Every count, offset, index and float is checked, so a pack that parses can be
    // given to the GPU as it is. On failure the view is left empty.
    Result Parse(const std::byte* bytes, size_t size, View& view);

    const char* Describe(Error error);

    // True when the bounds (BoundsCount numbers) are outside one of six planes (24 numbers: normal and distance of
    // each): the sphere first, then the box corner furthest along the plane. The products and sums are rounded one
    // by one, in the order written, so the answer is the one the same expression gives in JavaScript. A negative
    // radius is never outside.
    bool OutsidePlanes(const double* bounds, const double* planes);

    // Which entries a draw submits. Every entry has a key (the stand-in whose program draws it) and a group (an area
    // the script shows or hides). A selection is a named set of entries, such as a light's casters; selection 0 is
    // every entry. The script changes these rarely; a draw reads them once.
    class Choice
    {
    public:
        enum class Refusal
        {
            None,
            KeyCount,      // not one key per entry
            KeyValue,      // a key at or past the entry count (keys are dense)
            NoKeys,        // a selection before the keys
            SelectionId,   // selection 0 is every entry and cannot be set
            EntryValue,    // a selection names an entry the pack lacks
            EntryTwice,    // a selection names an entry twice
        };

        struct Counts
        {
            uint32_t Drawn;
            uint32_t Hidden;  // in a hidden group
            uint32_t Outside; // outside the planes
        };

        explicit Choice(const std::vector<Entry>& entries);

        // One key per entry. Drops every selection but 0, which it rebuilds.
        Refusal SetKeys(const uint32_t* keys, size_t count);
        // Selection `id` (from 1) holds these entries, given in any order; a draw takes them in entry order. No
        // entries removes it.
        Refusal SetSelection(uint32_t id, const uint32_t* entries, size_t count);
        // One flag per group, nonzero when shown. Groups past the end are shown; no flags show every group.
        void SetShown(const uint32_t* shown, size_t count);

        bool HasSelection(uint32_t id) const;
        // Puts in `drawn`, in entry order, the entries of `key` in `selection` whose group is shown and that `planes`
        // (24 numbers, or nullptr) do not put outside. A key without entries, or an unknown selection, gives none.
        Counts Collect(uint32_t key, uint32_t selection, const double* planes, std::vector<uint32_t>& drawn) const;

    private:
        // Entries by key: those of key k are Entries[Offsets[k]] to Entries[Offsets[k + 1]], in entry order.
        struct Lists
        {
            std::vector<uint32_t> Offsets;
            std::vector<uint32_t> Entries;
        };
        Lists ByKey(const uint32_t* entries, size_t count) const;

        const std::vector<Entry>& m_entries;
        std::vector<uint32_t> m_keys;
        uint32_t m_keyCount{};
        std::vector<uint8_t> m_shown;
        std::map<uint32_t, Lists> m_selections;
    };

    const char* Describe(Choice::Refusal refusal);

    // The names a program gives the pack's streams (Stream order) and the four rows of an instance's world matrix.
    constexpr std::array<std::string_view, StreamCount> StreamNames{"position", "normal", "tangent", "uv", "uv2", "color"};
    constexpr std::array<std::string_view, 4> WorldNames{"world0", "world1", "world2", "world3"};

    // How a program reads a static world's entries: the streams it takes, bound one after another from stream 0,
    // and the world matrix row each of its four instance slots holds.
    struct Binding
    {
        enum class Refusal
        {
            None,
            Attribute, // an attribute that is neither one of the pack's streams nor world0 to world3
            Location,  // a stream's attribute at another location than the one the caller expects
            World,     // world0 to world3 are not all read as built-in instance attributes
            Slots,     // the built-in instance slots are not world0 to world3 in slots 0 to 3
        };

        std::array<Stream, StreamCount> Streams{};
        uint32_t StreamsUsed{};
        std::array<uint32_t, 4> RowAtSlot{};

        // One number per slot order, two bits a slot.
        uint32_t RowKey() const;
    };

    // `locations` maps the program's attribute names to their locations, `builtIns` the location of each built-in
    // instance attribute to its 16-byte instance slot, and `streamLocations` the location each stream must have.
    Binding::Refusal Bind(
        const std::map<std::string, uint32_t>& locations,
        const std::map<uint32_t, uint32_t>& builtIns,
        const std::array<uint32_t, StreamCount>& streamLocations,
        Binding& binding);

    const char* Describe(Binding::Refusal refusal);

    // Writes `count` instances (16 floats each) to `out` so that slot s holds row rowAtSlot[s] of each matrix.
    void PermuteRows(const float* instances, size_t count, const std::array<uint32_t, 4>& rowAtSlot, float* out);
}
