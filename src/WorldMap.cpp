#include "pch.h"

#include "WorldMap.h"

#include "third_party/miniz/miniz.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <limits>
#include <optional>
#include <unordered_map>
#include <unordered_set>
#include <utility>

// Two halves:
//
// 1. Reading. Each plugin in load order is read from Data/ and walked by its group
//    structure (the TES5 format as documented on UESP). Only WRLD, exterior CELL + LAND,
//    placed water planes (rivers and most lakes are these, not cell water) and ground
//    texture names (LTEX/TXST, text only) are read; everything else is skipped by size.
//    Later plugins win per record, as in the game.
//
// 2. Drawing. Heights go onto a grid of up to 2048 px a side as carved relief: lit from
//    the north-west, snow up high, slate water deepening offshore, transparent where there
//    is no land. Stone is tinted by ground type, guessed from texture names, which also
//    brings out the roads.
//
// No game memory or locks are touched here.
namespace WorldMap
{
    namespace
    {
        constexpr int kRendererVersion = 3;  // 2: ground colours; 3: sea water
        constexpr float kCellSize = 4096.0f;  // world units per cell side
        constexpr int kVertices = 33;         // LAND height grid per side
        constexpr int kMaxImageSide = 2048;
        constexpr std::uint32_t kCompressed = 0x00040000;
        constexpr std::uint32_t kDeleted = 0x00000020;
        constexpr float kNoWater = -std::numeric_limits<float>::infinity();

        constexpr std::uint32_t Tag(const char (&name)[5])
        {
            return static_cast<std::uint32_t>(static_cast<unsigned char>(name[0])) |
                   static_cast<std::uint32_t>(static_cast<unsigned char>(name[1])) << 8 |
                   static_cast<std::uint32_t>(static_cast<unsigned char>(name[2])) << 16 |
                   static_cast<std::uint32_t>(static_cast<unsigned char>(name[3])) << 24;
        }

        template <class T>
        T ReadAt(const std::uint8_t* data)
        {
            T value{};
            std::memcpy(&value, data, sizeof(T));
            return value;
        }

        std::string Lower(std::string text)
        {
            std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) {
                return static_cast<char>(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
            });
            return text;
        }

        // A form's identity across plugins: its defining plugin's position
        // in the load order, and its FormID without the load-order index.
        using Identity = std::uint64_t;
        constexpr std::uint32_t kUnknownPlugin = 0xFFFFFFFF;

        Identity MakeIdentity(std::uint32_t pluginIndex, std::uint32_t localId)
        {
            return static_cast<Identity>(pluginIndex) << 32 | (localId & 0x00FFFFFF);
        }

        std::uint64_t CellKey(std::int32_t x, std::int32_t y)
        {
            return static_cast<std::uint64_t>(static_cast<std::uint32_t>(x)) << 32 | static_cast<std::uint32_t>(y);
        }

        // --- Ground colours. Each LTEX is sorted into one of these by the words in its editor ID
        // and texture path (e.g. "LTundra01", "landscape\\grass\\grass01.dds"). Muted tints,
        // blended into the stone. ---
        enum class Ground : std::uint8_t
        {
            kUnknown,
            kRoad,
            kSnow,
            kAsh,
            kAutumn,
            kTundra,
            kMarsh,
            kSand,
            kForest,
            kGrass,
            kDirt,
            kRock,
            kCount
        };

        struct GroundRule
        {
            Ground ground;
            std::initializer_list<const char*> words;
        };

        // First match wins, so the more specific words come first (a road
        // through snow, autumn forest before forest, tundra moss before moss).
        const GroundRule kGroundRules[] = {
            { Ground::kRoad, { "road", "path", "cobble", "street", "paving" } },
            { Ground::kSnow, { "snow", "glacier", "frost" } },
            { Ground::kAsh, { "ash", "volcanic", "lava", "cinder" } },
            { Ground::kAutumn, { "fall", "autumn", "rift" } },
            { Ground::kTundra, { "tundra", "wheat", "dryg", "reach" } },
            { Ground::kMarsh, { "marsh", "swamp", "bog", "mud" } },
            { Ground::kSand, { "sand", "beach", "shore" } },
            { Ground::kForest, { "forest", "pine", "needle", "fern", "moss", "leaves", "floor" } },
            { Ground::kGrass, { "grass", "meadow", "field", "clover", "lawn" } },
            { Ground::kDirt, { "dirt", "soil", "farm", "ground" } },
            { Ground::kRock, { "rock", "cliff", "mountain", "stone", "gravel", "scree", "ice" } },
        };

        struct Tint
        {
            std::uint8_t r, g, b;
        };

        // Muted tints, indexed by Ground. kUnknown is never drawn as a tint:
        // those areas keep the plain stone.
        constexpr Tint kGroundTints[] = {
            { 104, 106, 106 },  // unknown
            { 158, 140, 108 },  // road: pale earth, so it reads as a line
            { 222, 226, 230 },  // snow
            { 94, 92, 90 },     // ash
            { 124, 98, 60 },    // autumn
            { 126, 114, 80 },   // tundra
            { 74, 78, 60 },     // marsh
            { 142, 134, 108 },  // sand
            { 60, 78, 58 },     // forest
            { 84, 100, 68 },    // grass
            { 104, 92, 72 },    // dirt
            { 108, 110, 110 },  // rock
        };

        Ground ClassifyGround(const std::string& name)
        {
            for (const auto& rule : kGroundRules) {
                for (const char* word : rule.words) {
                    if (name.find(word) != std::string::npos) {
                        return rule.ground;
                    }
                }
            }
            return Ground::kUnknown;
        }

        struct Cell
        {
            std::optional<float> water;  // XCLW; nullopt = the world's default; kNoWater when the cell has none
            bool hasLand = false;
            std::vector<float> heights;  // 33x33, row 0 = south edge; empty = flat
            // 33x33 ground tint: RGB plus how much of the vertex is recognised ground (0-255).
            // Empty means no ground textures.
            std::vector<std::uint8_t> ground;
        };

        struct WaterPlane
        {
            Identity world = 0;
            float x = 0, y = 0, z = 0, angle = 0;
            float x1 = 0, y1 = 0, x2 = 0, y2 = 0;  // local bounds, already scaled
        };

        struct WorldData
        {
            const World* world = nullptr;
            Identity identity = 0;
            float defaultLand = -2048.0f;
            float defaultWater = 0.0f;
            std::unordered_map<std::uint64_t, Cell> cells;
        };

        struct Bounds
        {
            std::int16_t x1 = 0, y1 = 0, z1 = 0, x2 = 0, y2 = 0, z2 = 0;
        };

        // Everything gathered across the whole load order.
        struct Gathered
        {
            std::unordered_map<Identity, WorldData> worlds;
            std::unordered_map<Identity, Bounds> waterActivators;  // ACTI with a water type
            std::unordered_map<Identity, WaterPlane> waterPlanes;  // by the placing REFR
            std::unordered_map<Identity, std::string> textureSetPaths;  // TXST -> diffuse path, lower case
            std::unordered_map<Identity, Ground> landTextures;          // LTEX -> ground
            std::size_t groundCounts[static_cast<int>(Ground::kCount)]{};
            std::vector<std::string> unrecognisedGrounds;               // a few, for the log
        };

        struct Header
        {
            std::uint32_t tag = 0;
            std::uint32_t size = 0;   // record: data size; group: whole group size
            std::uint32_t flags = 0;  // record: flags; group: label
            std::uint32_t id = 0;     // record: FormID; group: group type
        };

        class Reader
        {
        public:
            explicit Reader(const std::filesystem::path& path) :
                buffer_(1 << 20)
            {
                stream_.rdbuf()->pubsetbuf(buffer_.data(), static_cast<std::streamsize>(buffer_.size()));
                stream_.open(path, std::ios::binary);
                if (stream_) {
                    stream_.seekg(0, std::ios::end);
                    size_ = static_cast<std::uint64_t>(stream_.tellg());
                    stream_.seekg(0, std::ios::beg);
                }
            }

            bool IsOpen() const { return static_cast<bool>(stream_) && size_ >= 24; }
            std::uint64_t Size() const { return size_; }
            std::uint64_t Tell() { return static_cast<std::uint64_t>(stream_.tellg()); }
            void Seek(std::uint64_t offset) { stream_.seekg(static_cast<std::streamoff>(offset), std::ios::beg); }

            bool Read(void* destination, std::size_t count)
            {
                stream_.read(static_cast<char*>(destination), static_cast<std::streamsize>(count));
                return static_cast<std::size_t>(stream_.gcount()) == count;
            }

            bool ReadHeader(Header& header)
            {
                std::uint8_t raw[24];
                if (!Read(raw, sizeof(raw))) {
                    return false;
                }
                header.tag = ReadAt<std::uint32_t>(raw);
                header.size = ReadAt<std::uint32_t>(raw + 4);
                header.flags = ReadAt<std::uint32_t>(raw + 8);
                header.id = ReadAt<std::uint32_t>(raw + 12);
                return true;
            }

            // A record's field data, inflated if the record is compressed.
            bool ReadRecordData(const Header& header, std::vector<std::uint8_t>& out)
            {
                std::vector<std::uint8_t> raw(header.size);
                if (header.size && !Read(raw.data(), raw.size())) {
                    return false;
                }
                if (!(header.flags & kCompressed)) {
                    out = std::move(raw);
                    return true;
                }
                if (raw.size() < 4) {
                    return false;
                }
                const auto inflated = ReadAt<std::uint32_t>(raw.data());
                if (inflated > (64u << 20)) {
                    return false;
                }
                out.resize(inflated);
                mz_ulong length = inflated;
                if (mz_uncompress(out.data(), &length, raw.data() + 4, static_cast<mz_ulong>(raw.size() - 4)) != MZ_OK) {
                    return false;
                }
                out.resize(length);
                return true;
            }

        private:
            std::vector<char> buffer_;
            std::ifstream stream_;
            std::uint64_t size_ = 0;
        };

        // Calls field(tag, data, size) for each subrecord, following XXXX
        // (the size of the next field when it doesn't fit in 16 bits).
        template <class F>
        void ForEachField(const std::vector<std::uint8_t>& data, F&& field)
        {
            std::size_t pos = 0;
            std::uint32_t nextSize = 0;
            while (pos + 6 <= data.size()) {
                const auto tag = ReadAt<std::uint32_t>(data.data() + pos);
                std::uint32_t size = ReadAt<std::uint16_t>(data.data() + pos + 4);
                pos += 6;
                if (nextSize) {
                    size = nextSize;
                    nextSize = 0;
                }
                if (pos + size > data.size()) {
                    return;
                }
                if (tag == Tag("XXXX") && size == 4) {
                    nextSize = ReadAt<std::uint32_t>(data.data() + pos);
                } else {
                    field(tag, data.data() + pos, size);
                }
                pos += size;
            }
        }

        // One plugin file being read: its masters mapped to load-order
        // positions, so in-file FormIDs resolve to identities.
        struct PluginContext
        {
            std::uint32_t selfIndex = 0;
            std::vector<std::uint32_t> masters;
            Gathered* gathered = nullptr;
            std::unordered_map<std::uint32_t, std::pair<std::uint64_t, WorldData*>> cellsById;  // in-file CELL id
            std::size_t landCount = 0;

            Identity Resolve(std::uint32_t formId) const
            {
                const auto index = formId >> 24;
                const auto plugin = index < masters.size() ? masters[index] : selfIndex;
                return MakeIdentity(plugin, formId);
            }
        };

        std::string ZString(const std::uint8_t* field, std::size_t size)
        {
            const auto* text = reinterpret_cast<const char*>(field);
            return std::string(text, std::find(text, text + size, '\0'));
        }

        // A texture set's diffuse path (TX00), kept as text to name the ground. Never opened.
        void ReadTextureSet(const std::vector<std::uint8_t>& data, Identity identity, PluginContext& context)
        {
            ForEachField(data, [&](std::uint32_t tag, const std::uint8_t* field, std::size_t size) {
                if (tag == Tag("TX00")) {
                    context.gathered->textureSetPaths[identity] = Lower(ZString(field, size));
                }
            });
        }

        // Ground texture, sorted by editor ID and texture set path. TXST comes before LTEX in every
        // plugin, and a plugin can only use its own or its masters' sets, so the path is known here.
        void ReadLandTexture(const std::vector<std::uint8_t>& data, Identity identity, PluginContext& context)
        {
            std::string name;
            ForEachField(data, [&](std::uint32_t tag, const std::uint8_t* field, std::size_t size) {
                if (tag == Tag("EDID")) {
                    name = Lower(ZString(field, size)) + name;
                } else if (tag == Tag("TNAM") && size >= 4) {
                    const auto path = context.gathered->textureSetPaths.find(context.Resolve(ReadAt<std::uint32_t>(field)));
                    if (path != context.gathered->textureSetPaths.end()) {
                        name += "|" + path->second;
                    }
                }
            });
            auto& gathered = *context.gathered;
            const auto ground = ClassifyGround(name);
            gathered.landTextures[identity] = ground;
            ++gathered.groundCounts[static_cast<int>(ground)];
            if (ground == Ground::kUnknown && gathered.unrecognisedGrounds.size() < 12) {
                gathered.unrecognisedGrounds.push_back(name);
            }
        }

        void ReadActivator(const std::vector<std::uint8_t>& data, Identity identity, PluginContext& context)
        {
            Bounds bounds{};
            bool water = false;
            ForEachField(data, [&](std::uint32_t tag, const std::uint8_t* field, std::size_t size) {
                if (tag == Tag("OBND") && size >= 12) {
                    std::memcpy(&bounds, field, sizeof(bounds));
                } else if (tag == Tag("WNAM") && size >= 4 && ReadAt<std::uint32_t>(field) != 0) {
                    water = true;
                }
            });
            if (water && bounds.x2 > bounds.x1 && bounds.y2 > bounds.y1) {
                context.gathered->waterActivators[identity] = bounds;
            } else {
                context.gathered->waterActivators.erase(identity);
            }
        }

        // a_deleted: the record deletes the reference (DHUB-179): a water plane an earlier plugin placed goes, as it does
        // for an override that isn't water. A deleted record often carries no fields, so it never got that far.
        void ReadReference(const std::vector<std::uint8_t>& data, Identity identity, WorldData& world, PluginContext& context, bool a_deleted)
        {
            if (a_deleted) {
                context.gathered->waterPlanes.erase(identity);
                return;
            }
            std::optional<Identity> base;
            std::optional<std::array<float, 6>> placement;
            float scale = 1.0f;
            ForEachField(data, [&](std::uint32_t tag, const std::uint8_t* field, std::size_t size) {
                if (tag == Tag("NAME") && size >= 4) {
                    base = context.Resolve(ReadAt<std::uint32_t>(field));
                } else if (tag == Tag("DATA") && size >= 24) {
                    std::array<float, 6> values{};
                    std::memcpy(values.data(), field, sizeof(values));
                    placement = values;
                } else if (tag == Tag("XSCL") && size >= 4) {
                    scale = ReadAt<float>(field);
                }
            });
            if (!base || !placement) {
                return;
            }
            const auto activator = context.gathered->waterActivators.find(*base);
            if (activator == context.gathered->waterActivators.end()) {
                context.gathered->waterPlanes.erase(identity);
                return;
            }
            if (!std::isfinite(scale) || scale <= 0.0f) {
                scale = 1.0f;
            }
            const auto& b = activator->second;
            WaterPlane plane{};
            plane.world = world.identity;
            plane.x = (*placement)[0];
            plane.y = (*placement)[1];
            plane.z = (*placement)[2];
            plane.angle = (*placement)[5];
            plane.x1 = b.x1 * scale;
            plane.y1 = b.y1 * scale;
            plane.x2 = b.x2 * scale;
            plane.y2 = b.y2 * scale;
            if (std::isfinite(plane.x) && std::isfinite(plane.y) && std::isfinite(plane.z) && std::isfinite(plane.angle)) {
                context.gathered->waterPlanes[identity] = plane;
            }
        }

        void ReadCell(const std::vector<std::uint8_t>& data, std::uint32_t formId, WorldData& world, PluginContext& context)
        {
            std::optional<std::pair<std::int32_t, std::int32_t>> grid;
            std::optional<float> water;
            std::optional<bool> hasWater;
            ForEachField(data, [&](std::uint32_t tag, const std::uint8_t* field, std::size_t size) {
                if (tag == Tag("XCLC") && size >= 8) {
                    grid = std::make_pair(ReadAt<std::int32_t>(field), ReadAt<std::int32_t>(field + 4));
                } else if (tag == Tag("XCLW") && size >= 4) {
                    const float height = ReadAt<float>(field);
                    // 0x7F7FFFFF (max float) means "use the world's default water height", not "no water".
                    // The Sea of Ghosts is thousands of cells like that, with Tamriel's default of -14000.
                    if (std::isfinite(height) && height < 1.0e30f) {
                        water = height;
                    }
                } else if (tag == Tag("DATA") && size >= 1) {
                    hasWater = (field[0] & 0x02) != 0;  // CELL flag "Has Water"
                }
            });
            if (hasWater && !*hasWater) {
                water = kNoWater;
            }
            if (!grid) {
                return;  // the world's persistent cell: no position, no landscape
            }
            const auto key = CellKey(grid->first, grid->second);
            auto& cell = world.cells[key];
            cell.water = water;
            context.cellsById[formId] = { key, &world };
        }

        void ReadLand(const std::vector<std::uint8_t>& data, bool deleted, std::uint32_t cellId, PluginContext& context)
        {
            const auto it = context.cellsById.find(cellId);
            if (it == context.cellsById.end()) {
                return;
            }
            auto& cell = it->second.second->cells[it->second.first];
            cell.ground.clear();
            if (deleted) {
                cell.hasLand = false;
                cell.heights.clear();
                return;
            }
            cell.hasLand = true;
            cell.heights.clear();

            // Ground textures per quadrant (0 SW, 1 SE, 2 NW, 3 NE; 17x17 vertices each, sharing the
            // middle edges). BTXT is the base texture; each ATXT is a layer over it, followed by VTXT
            // (vertex 0-288 from the SW corner, opacity) pairs.
            struct Layer
            {
                std::uint16_t order = 0;
                Ground ground = Ground::kUnknown;
                std::vector<std::pair<std::uint16_t, float>> points;
            };
            std::optional<Ground> base[4];
            std::vector<Layer> layers[4];
            Layer* current = nullptr;
            const auto groundOf = [&](std::uint32_t formId) {
                const auto it = context.gathered->landTextures.find(context.Resolve(formId));
                return it != context.gathered->landTextures.end() ? it->second : Ground::kUnknown;
            };

            ForEachField(data, [&](std::uint32_t tag, const std::uint8_t* field, std::size_t size) {
                if (tag == Tag("BTXT") && size >= 8) {
                    const auto quadrant = field[4];
                    if (quadrant < 4) {
                        base[quadrant] = groundOf(ReadAt<std::uint32_t>(field));
                    }
                    current = nullptr;
                    return;
                }
                if (tag == Tag("ATXT") && size >= 8) {
                    const auto quadrant = field[4];
                    current = nullptr;
                    if (quadrant < 4) {
                        layers[quadrant].push_back({ ReadAt<std::uint16_t>(field + 6), groundOf(ReadAt<std::uint32_t>(field)), {} });
                        current = &layers[quadrant].back();
                    }
                    return;
                }
                if (tag == Tag("VTXT")) {
                    if (current) {
                        for (std::size_t at = 0; at + 8 <= size; at += 8) {
                            current->points.emplace_back(ReadAt<std::uint16_t>(field + at), ReadAt<float>(field + at + 4));
                        }
                    }
                    current = nullptr;
                    return;
                }
                if (tag != Tag("VHGT") || size < 4 + kVertices * kVertices) {
                    return;
                }
                // A float offset, then 33x33 signed steps: each row's first
                // step is from the previous row's first vertex, the rest
                // from the vertex to the west. Units of 8.
                cell.heights.resize(kVertices * kVertices);
                const auto* steps = reinterpret_cast<const std::int8_t*>(field + 4);
                float rowStart = ReadAt<float>(field);
                for (int row = 0; row < kVertices; ++row) {
                    rowStart += steps[row * kVertices];
                    float height = rowStart;
                    cell.heights[row * kVertices] = height * 8.0f;
                    for (int column = 1; column < kVertices; ++column) {
                        height += steps[row * kVertices + column];
                        cell.heights[row * kVertices + column] = height * 8.0f;
                    }
                }
            });

            bool anyGround = false;
            for (int quadrant = 0; quadrant < 4; ++quadrant) {
                anyGround = anyGround || base[quadrant] || !layers[quadrant].empty();
            }
            if (anyGround) {
                constexpr int kSide = 17;
                cell.ground.assign(kVertices * kVertices * 4, 0);
                for (int quadrant = 0; quadrant < 4; ++quadrant) {
                    // Blend in floats: RGB, and how much is a recognised
                    // ground (unrecognised textures pull back to the stone).
                    float blend[kSide * kSide][4];
                    const Ground start = base[quadrant].value_or(Ground::kUnknown);
                    const Tint startTint = kGroundTints[static_cast<int>(start)];
                    for (auto& vertex : blend) {
                        vertex[0] = startTint.r;
                        vertex[1] = startTint.g;
                        vertex[2] = startTint.b;
                        vertex[3] = start == Ground::kUnknown ? 0.0f : 1.0f;
                    }
                    auto& quadrantLayers = layers[quadrant];
                    std::stable_sort(quadrantLayers.begin(), quadrantLayers.end(), [](const Layer& a, const Layer& b) { return a.order < b.order; });
                    for (const auto& layer : quadrantLayers) {
                        const bool known = layer.ground != Ground::kUnknown;
                        const Tint tint = kGroundTints[static_cast<int>(layer.ground)];
                        for (const auto& [position, opacity] : layer.points) {
                            if (position >= kSide * kSide || !std::isfinite(opacity)) {
                                continue;
                            }
                            const float a = std::clamp(opacity, 0.0f, 1.0f);
                            auto& vertex = blend[position];
                            if (known) {
                                vertex[0] += (tint.r - vertex[0]) * a;
                                vertex[1] += (tint.g - vertex[1]) * a;
                                vertex[2] += (tint.b - vertex[2]) * a;
                            }
                            vertex[3] += ((known ? 1.0f : 0.0f) - vertex[3]) * a;
                        }
                    }
                    const int rowOffset = quadrant >= 2 ? kSide - 1 : 0;
                    const int columnOffset = (quadrant & 1) ? kSide - 1 : 0;
                    for (int row = 0; row < kSide; ++row) {
                        for (int column = 0; column < kSide; ++column) {
                            const auto& vertex = blend[row * kSide + column];
                            auto* out = &cell.ground[((rowOffset + row) * kVertices + columnOffset + column) * 4];
                            for (int channel = 0; channel < 3; ++channel) {
                                out[channel] = static_cast<std::uint8_t>(std::clamp(vertex[channel], 0.0f, 255.0f));
                            }
                            out[3] = static_cast<std::uint8_t>(std::clamp(vertex[3] * 255.0f, 0.0f, 255.0f));
                        }
                    }
                }
            }
            ++context.landCount;
        }

        // Inside one world's children group: exterior blocks, sub-blocks,
        // cells, and each cell's persistent/temporary children.
        bool WalkWorldChildren(Reader& reader, std::uint64_t end, WorldData& world, PluginContext& context, std::uint32_t cellId)
        {
            std::vector<std::uint8_t> data;
            while (reader.Tell() + 24 <= end) {
                const auto start = reader.Tell();
                Header header;
                if (!reader.ReadHeader(header)) {
                    return false;
                }
                if (header.tag == Tag("GRUP")) {
                    const auto groupEnd = start + header.size;
                    if (header.size < 24 || groupEnd > end) {
                        return false;
                    }
                    switch (header.id) {
                    case 4:  // exterior cell block
                    case 5:  // exterior cell sub-block
                        if (!WalkWorldChildren(reader, groupEnd, world, context, 0)) {
                            return false;
                        }
                        break;
                    case 6:  // cell children
                    case 8:  // cell persistent children
                    case 9:  // cell temporary children
                        if (!WalkWorldChildren(reader, groupEnd, world, context, header.flags)) {
                            return false;
                        }
                        break;
                    default:  // visible distant children and anything unknown
                        break;
                    }
                    reader.Seek(groupEnd);
                    continue;
                }

                const auto recordEnd = start + 24 + header.size;
                if (recordEnd > end) {
                    return false;
                }
                if (header.tag == Tag("CELL") || header.tag == Tag("LAND") || header.tag == Tag("REFR")) {
                    if (!reader.ReadRecordData(header, data)) {
                        return false;
                    }
                    if (header.tag == Tag("CELL")) {
                        ReadCell(data, header.id, world, context);
                    } else if (header.tag == Tag("LAND")) {
                        ReadLand(data, (header.flags & kDeleted) != 0, cellId, context);
                    } else {
                        ReadReference(data, context.Resolve(header.id), world, context, (header.flags & kDeleted) != 0);
                    }
                }
                reader.Seek(recordEnd);
            }
            return true;
        }

        bool WalkWorlds(Reader& reader, std::uint64_t end, PluginContext& context)
        {
            std::vector<std::uint8_t> data;
            while (reader.Tell() + 24 <= end) {
                const auto start = reader.Tell();
                Header header;
                if (!reader.ReadHeader(header)) {
                    return false;
                }
                if (header.tag == Tag("GRUP")) {
                    const auto groupEnd = start + header.size;
                    if (header.size < 24 || groupEnd > end) {
                        return false;
                    }
                    if (header.id == 1) {  // world children, labelled with the WRLD's FormID
                        const auto world = context.gathered->worlds.find(context.Resolve(header.flags));
                        if (world != context.gathered->worlds.end() &&
                            !WalkWorldChildren(reader, groupEnd, world->second, context, 0)) {
                            return false;
                        }
                    }
                    reader.Seek(groupEnd);
                    continue;
                }

                const auto recordEnd = start + 24 + header.size;
                if (recordEnd > end) {
                    return false;
                }
                if (header.tag == Tag("WRLD")) {
                    const auto world = context.gathered->worlds.find(context.Resolve(header.id));
                    if (world != context.gathered->worlds.end()) {
                        if (!reader.ReadRecordData(header, data)) {
                            return false;
                        }
                        ForEachField(data, [&](std::uint32_t tag, const std::uint8_t* field, std::size_t size) {
                            if (tag == Tag("DNAM") && size >= 8) {
                                world->second.defaultLand = ReadAt<float>(field);
                                world->second.defaultWater = ReadAt<float>(field + 4);
                            }
                        });
                    }
                }
                reader.Seek(recordEnd);
            }
            return true;
        }

        // One top-level group of plain records (ACTI, TXST, LTEX): hands
        // each record of that type to read(data, identity, context).
        template <class F>
        bool WalkRecords(Reader& reader, std::uint64_t end, std::uint32_t type, PluginContext& context, F&& read)
        {
            std::vector<std::uint8_t> data;
            while (reader.Tell() + 24 <= end) {
                const auto start = reader.Tell();
                Header header;
                if (!reader.ReadHeader(header)) {
                    return false;
                }
                const auto next = start + (header.tag == Tag("GRUP") ? header.size : 24 + header.size);
                if (next > end || (header.tag == Tag("GRUP") && header.size < 24)) {
                    return false;
                }
                if (header.tag == type) {
                    if (!reader.ReadRecordData(header, data)) {
                        return false;
                    }
                    read(data, context.Resolve(header.id), context);
                }
                reader.Seek(next);
            }
            return true;
        }

        // Reads one plugin. Returns false (and logs) if it can't be read;
        // whatever it had gathered before the problem is kept.
        bool ReadPlugin(const std::filesystem::path& path, const std::string& name, std::uint32_t selfIndex,
                        const std::unordered_map<std::string, std::uint32_t>& loadIndex, Gathered& gathered,
                        std::size_t& landCount, const Log& log)
        {
            Reader reader(path);
            if (!reader.IsOpen()) {
                log("DovahHub: map terrain could not open " + name);
                return false;
            }

            PluginContext context;
            context.selfIndex = selfIndex;
            context.gathered = &gathered;

            Header header;
            std::vector<std::uint8_t> data;
            if (!reader.ReadHeader(header) || header.tag != Tag("TES4") || !reader.ReadRecordData(header, data)) {
                log("DovahHub: map terrain skipped " + name + " (not a plugin file)");
                return false;
            }
            ForEachField(data, [&](std::uint32_t tag, const std::uint8_t* field, std::size_t size) {
                if (tag == Tag("MAST")) {
                    const auto* text = reinterpret_cast<const char*>(field);
                    std::string master(text, std::find(text, text + size, '\0'));
                    const auto it = loadIndex.find(Lower(master));
                    context.masters.push_back(it != loadIndex.end() ? it->second : kUnknownPlugin);
                }
            });

            bool ok = true;
            while (ok && reader.Tell() + 24 <= reader.Size()) {
                const auto start = reader.Tell();
                if (!reader.ReadHeader(header) || header.tag != Tag("GRUP") || header.size < 24 ||
                    start + header.size > reader.Size()) {
                    ok = false;
                    break;
                }
                const auto groupEnd = start + header.size;
                if (header.flags == Tag("ACTI")) {
                    ok = WalkRecords(reader, groupEnd, Tag("ACTI"), context, ReadActivator);
                } else if (header.flags == Tag("TXST")) {
                    ok = WalkRecords(reader, groupEnd, Tag("TXST"), context, ReadTextureSet);
                } else if (header.flags == Tag("LTEX")) {
                    ok = WalkRecords(reader, groupEnd, Tag("LTEX"), context, ReadLandTexture);
                } else if (header.flags == Tag("WRLD")) {
                    ok = WalkWorlds(reader, groupEnd, context);
                }
                reader.Seek(groupEnd);
            }
            landCount += context.landCount;
            if (!ok) {
                log("DovahHub: map terrain stopped reading " + name + " early (unexpected file structure)");
            }
            return ok;
        }

        // --- Drawing ---

        struct Colour
        {
            float r, g, b;
        };

        Colour Mix(const Colour& a, const Colour& b, float t)
        {
            return { a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t };
        }

        float SmoothStep(float edge0, float edge1, float x)
        {
            const float t = std::clamp((x - edge0) / (edge1 - edge0), 0.0f, 1.0f);
            return t * t * (3.0f - 2.0f * t);
        }

        // Relief palette: stone from the lowlands up, snow on the heights, slate water.
        Colour LandColour(float elevation)
        {
            static const std::pair<float, Colour> kRamp[] = {
                { 0.00f, { 47, 54, 56 } },
                { 0.30f, { 66, 73, 74 } },
                { 0.55f, { 92, 97, 99 } },
                { 0.72f, { 124, 128, 130 } },
                { 1.00f, { 150, 154, 157 } },
            };
            for (std::size_t i = 1; i < std::size(kRamp); ++i) {
                if (elevation <= kRamp[i].first) {
                    const auto& a = kRamp[i - 1];
                    const auto& b = kRamp[i];
                    return Mix(a.second, b.second, (elevation - a.first) / (b.first - a.first));
                }
            }
            return kRamp[std::size(kRamp) - 1].second;
        }

        constexpr Colour kSnow{ 226, 230, 233 };
        constexpr float kGroundStrength = 0.62f;  // how far the ground tint colours the stone
        constexpr Colour kShallowWater{ 48, 62, 72 };
        constexpr Colour kDeepWater{ 15, 22, 28 };
        constexpr Colour kCoastline{ 138, 152, 160 };

        float SampleCell(const Cell& cell, float u, float v, float flat)
        {
            if (cell.heights.empty()) {
                return flat;
            }
            const int i = (std::min)(static_cast<int>(u), kVertices - 2);
            const int j = (std::min)(static_cast<int>(v), kVertices - 2);
            const float fu = u - i;
            const float fv = v - j;
            const float* h = cell.heights.data();
            const float south = h[j * kVertices + i] + (h[j * kVertices + i + 1] - h[j * kVertices + i]) * fu;
            const float north = h[(j + 1) * kVertices + i] + (h[(j + 1) * kVertices + i + 1] - h[(j + 1) * kVertices + i]) * fu;
            return south + (north - south) * fv;
        }

        // Ground tint (RGB and recognised share) at a point in the cell, bilinear like the heights.
        void SampleGround(const Cell& cell, float u, float v, std::uint8_t* out)
        {
            if (cell.ground.empty()) {
                out[0] = out[1] = out[2] = out[3] = 0;
                return;
            }
            const int i = (std::min)(static_cast<int>(u), kVertices - 2);
            const int j = (std::min)(static_cast<int>(v), kVertices - 2);
            const float fu = u - i;
            const float fv = v - j;
            const auto* g = cell.ground.data();
            for (int channel = 0; channel < 4; ++channel) {
                const float sw = g[(j * kVertices + i) * 4 + channel];
                const float se = g[(j * kVertices + i + 1) * 4 + channel];
                const float nw = g[((j + 1) * kVertices + i) * 4 + channel];
                const float ne = g[((j + 1) * kVertices + i + 1) * 4 + channel];
                const float south = sw + (se - sw) * fu;
                const float north = nw + (ne - nw) * fu;
                out[channel] = static_cast<std::uint8_t>(std::clamp(south + (north - south) * fv + 0.5f, 0.0f, 255.0f));
            }
        }

        struct Rendered
        {
            std::vector<std::uint8_t> rgba;
            int width = 0;
            int height = 0;
            float left = 0, right = 0, top = 0, bottom = 0;
        };

        std::optional<Rendered> Render(const WorldData& world, const std::vector<const WaterPlane*>& planes, const Log& log)
        {
            std::int32_t minX = (std::numeric_limits<std::int32_t>::max)();
            std::int32_t minY = minX;
            std::int32_t maxX = (std::numeric_limits<std::int32_t>::min)();
            std::int32_t maxY = maxX;
            std::size_t landCells = 0;
            for (const auto& [key, cell] : world.cells) {
                if (!cell.hasLand) {
                    continue;
                }
                const auto x = static_cast<std::int32_t>(key >> 32);
                const auto y = static_cast<std::int32_t>(key & 0xFFFFFFFF);
                minX = (std::min)(minX, x);
                maxX = (std::max)(maxX, x);
                minY = (std::min)(minY, y);
                maxY = (std::max)(maxY, y);
                ++landCells;
            }
            if (!landCells) {
                log("DovahHub: map terrain found no landscape for " + world.world->key);
                return std::nullopt;
            }
            // DHUB-179: in 64 bits: a malformed cell grid (XCLC) far out overflowed an int here.
            const auto wide64 = static_cast<std::int64_t>(maxX) - minX + 1;
            const auto high64 = static_cast<std::int64_t>(maxY) - minY + 1;
            if ((std::max)(wide64, high64) > kMaxImageSide) {
                log("DovahHub: map terrain skipped " + world.world->key + " (too large to draw)");
                return std::nullopt;
            }
            const int cellsWide = static_cast<int>(wide64);
            const int cellsHigh = static_cast<int>(high64);
            const int perCell = std::clamp(kMaxImageSide / (std::max)(cellsWide, cellsHigh), 1, 32);
            const int width = cellsWide * perCell;
            const int height = cellsHigh * perCell;
            const float pixel = kCellSize / perCell;  // world units per pixel
            const float left = minX * kCellSize;
            const float top = (maxY + 1) * kCellSize;

            // Height, water level and "has terrain" per pixel.
            const std::size_t count = static_cast<std::size_t>(width) * height;
            std::vector<float> ground(count);
            std::vector<float> water(count);
            std::vector<std::uint8_t> terrain(count);
            std::vector<std::uint8_t> groundTint(count * 4);
            for (int py = 0; py < height; ++py) {
                const auto cellY = maxY - py / perCell;
                const float v = (1.0f - ((py % perCell) + 0.5f) / perCell) * (kVertices - 1);
                for (int px = 0; px < width; ++px) {
                    const auto cellX = minX + px / perCell;
                    const float u = ((px % perCell) + 0.5f) / perCell * (kVertices - 1);
                    const auto index = static_cast<std::size_t>(py) * width + px;
                    const auto it = world.cells.find(CellKey(cellX, cellY));
                    if (it == world.cells.end()) {
                        ground[index] = world.defaultLand;
                        water[index] = world.defaultWater;
                        continue;
                    }
                    const auto& cell = it->second;
                    ground[index] = cell.hasLand ? SampleCell(cell, u, v, world.defaultLand) : world.defaultLand;
                    water[index] = cell.water.value_or(world.defaultWater);
                    terrain[index] = cell.hasLand ? 1 : 0;
                    if (cell.hasLand) {
                        SampleGround(cell, u, v, &groundTint[index * 4]);
                    }
                }
            }

            // Placed water planes (rivers, most lakes), rotated clockwise
            // like every Skyrim heading.
            for (const auto* plane : planes) {
                const float c = std::cos(plane->angle);
                const float s = std::sin(plane->angle);
                float lo[2] = { (std::numeric_limits<float>::max)(), (std::numeric_limits<float>::max)() };
                float hi[2] = { std::numeric_limits<float>::lowest(), std::numeric_limits<float>::lowest() };
                for (const float lx : { plane->x1, plane->x2 }) {
                    for (const float ly : { plane->y1, plane->y2 }) {
                        const float wx = plane->x + lx * c + ly * s;
                        const float wy = plane->y - lx * s + ly * c;
                        lo[0] = (std::min)(lo[0], wx);
                        hi[0] = (std::max)(hi[0], wx);
                        lo[1] = (std::min)(lo[1], wy);
                        hi[1] = (std::max)(hi[1], wy);
                    }
                }
                const int px0 = (std::max)(0, static_cast<int>(std::floor((lo[0] - left) / pixel)));
                const int px1 = (std::min)(width - 1, static_cast<int>(std::ceil((hi[0] - left) / pixel)));
                const int py0 = (std::max)(0, static_cast<int>(std::floor((top - hi[1]) / pixel)));
                const int py1 = (std::min)(height - 1, static_cast<int>(std::ceil((top - lo[1]) / pixel)));
                for (int py = py0; py <= py1; ++py) {
                    const float dy = top - (py + 0.5f) * pixel - plane->y;
                    for (int px = px0; px <= px1; ++px) {
                        const float dx = left + (px + 0.5f) * pixel - plane->x;
                        const float lx = dx * c - dy * s;
                        const float ly = dx * s + dy * c;
                        if (lx >= plane->x1 && lx <= plane->x2 && ly >= plane->y1 && ly <= plane->y2) {
                            auto& level = water[static_cast<std::size_t>(py) * width + px];
                            level = (std::max)(level, plane->z);
                        }
                    }
                }
            }

            // 0 = nothing, 1 = land, 2 = water.
            std::vector<std::uint8_t> kind(count);
            std::vector<float> landHeights;
            landHeights.reserve(count / 16 + 1);
            for (std::size_t i = 0; i < count; ++i) {
                if (water[i] > ground[i]) {
                    kind[i] = 2;
                } else if (terrain[i]) {
                    kind[i] = 1;
                    if (i % 16 == 0) {
                        landHeights.push_back(ground[i]);
                    }
                }
            }
            if (landHeights.empty()) {
                landHeights.push_back(0.0f);
            }
            // Elevation is normalised to the world's own spread of heights,
            // so the ramp and snowline fit any worldspace.
            const auto percentile = [&](float p) {
                auto nth = landHeights.begin() + static_cast<std::ptrdiff_t>(p * (landHeights.size() - 1));
                std::nth_element(landHeights.begin(), nth, landHeights.end());
                return *nth;
            };
            const float low = percentile(0.05f);
            const float high = (std::max)(percentile(0.99f), low + 1.0f);

            // Light from the north-west, 35 degrees up; vertical exaggerated
            // a little so ridges read at map scale.
            constexpr float kExaggeration = 1.6f;
            const float light[3] = { -0.579f, 0.579f, 0.574f };

            Rendered out;
            out.width = width;
            out.height = height;
            out.left = left;
            out.right = (maxX + 1) * kCellSize;
            out.top = top;
            out.bottom = minY * kCellSize;
            out.rgba.assign(count * 4, 0);

            const auto at = [&](int px, int py) {
                px = std::clamp(px, 0, width - 1);
                py = std::clamp(py, 0, height - 1);
                return ground[static_cast<std::size_t>(py) * width + px];
            };
            const auto kindAt = [&](int px, int py) {
                if (px < 0 || py < 0 || px >= width || py >= height) {
                    return std::uint8_t{ 0 };
                }
                return kind[static_cast<std::size_t>(py) * width + px];
            };

            for (int py = 0; py < height; ++py) {
                for (int px = 0; px < width; ++px) {
                    const auto index = static_cast<std::size_t>(py) * width + px;
                    if (!kind[index]) {
                        continue;
                    }
                    const float dzdx = (at(px + 1, py) - at(px - 1, py)) / (2.0f * pixel);
                    const float dzdy = (at(px, py - 1) - at(px, py + 1)) / (2.0f * pixel);  // north minus south
                    float nx = -kExaggeration * dzdx;
                    float ny = -kExaggeration * dzdy;
                    const float length = std::sqrt(nx * nx + ny * ny + 1.0f);
                    const float lambert = (std::max)(0.0f, (nx * light[0] + ny * light[1] + light[2]) / length);
                    const float shade = std::clamp(0.35f + 0.65f * lambert / light[2], 0.2f, 1.6f);

                    Colour colour;
                    if (kind[index] == 1) {
                        const float elevation = std::clamp((ground[index] - low) / (high - low), 0.0f, 1.0f);
                        const float slope = std::sqrt(dzdx * dzdx + dzdy * dzdy);
                        // Mute the ground tint into the stone. Where the ground is known the textures decide about
                        // snow; elsewhere the snowline does.
                        const auto* tint = &groundTint[index * 4];
                        const float known = tint[3] / 255.0f * kGroundStrength;
                        const float snow = SmoothStep(0.62f, 0.74f, elevation) * (1.0f - SmoothStep(0.9f, 1.6f, slope)) * (1.0f - known);
                        colour = Mix(LandColour(elevation), { static_cast<float>(tint[0]), static_cast<float>(tint[1]), static_cast<float>(tint[2]) }, known);
                        colour = Mix(colour, kSnow, snow);
                        colour = { colour.r * shade, colour.g * shade, colour.b * shade };
                    } else {
                        const float depth = std::clamp((water[index] - ground[index]) / 3000.0f, 0.0f, 1.0f);
                        colour = Mix(kShallowWater, kDeepWater, std::sqrt(depth));
                        const float seabed = 0.85f + 0.15f * (std::min)(shade, 1.2f);
                        colour = { colour.r * seabed, colour.g * seabed, colour.b * seabed };
                        if (kindAt(px - 1, py) == 1 || kindAt(px + 1, py) == 1 || kindAt(px, py - 1) == 1 || kindAt(px, py + 1) == 1) {
                            colour = Mix(colour, kCoastline, 0.55f);
                        }
                    }
                    auto* p = &out.rgba[index * 4];
                    p[0] = static_cast<std::uint8_t>(std::clamp(colour.r, 0.0f, 255.0f));
                    p[1] = static_cast<std::uint8_t>(std::clamp(colour.g, 0.0f, 255.0f));
                    p[2] = static_cast<std::uint8_t>(std::clamp(colour.b, 0.0f, 255.0f));
                    p[3] = 255;
                }
            }
            return out;
        }

        // --- Cache ---

        std::string FileStem(const std::string& key)
        {
            std::string stem;
            for (const unsigned char c : key) {
                stem.push_back(std::isalnum(c) ? static_cast<char>(c) : '_');
            }
            return stem;
        }

        std::string Hex64(std::uint64_t value)
        {
            char buffer[17]{};
            std::snprintf(buffer, sizeof(buffer), "%016llX", static_cast<unsigned long long>(value));
            return buffer;
        }

        // FNV-1a over the renderer version, the world and every plugin's
        // name, size and modified time: any change to the load order (or a
        // plugin file) redraws.
        std::string Signature(const Request& request, const World& world)
        {
            std::uint64_t hash = 1469598103934665603ull;
            const auto add = [&](const std::string& text) {
                for (const unsigned char c : text) {
                    hash ^= c;
                    hash *= 1099511628211ull;
                }
                hash ^= 0xFF;
                hash *= 1099511628211ull;
            };
            add(std::to_string(kRendererVersion));
            add(world.key);
            for (const auto& name : request.loadOrder) {
                std::error_code error;
                const auto path = request.dataDirectory / name;
                const auto size = std::filesystem::file_size(path, error);
                const auto time = std::filesystem::last_write_time(path, error);
                add(Lower(name) + "|" + std::to_string(error ? 0 : size) + "|" +
                    std::to_string(error ? 0 : time.time_since_epoch().count()));
            }
            return Hex64(hash);
        }

        std::optional<Image> ReadCached(const Request& request, const World& world, const std::string& signature)
        {
            const auto stem = FileStem(world.key);
            std::error_code error;
            if (!std::filesystem::exists(request.outputDirectory / (stem + ".png"), error)) {
                return std::nullopt;
            }
            std::ifstream in(request.outputDirectory / (stem + ".txt"));
            if (!in) {
                return std::nullopt;
            }
            Image image;
            image.key = world.key;
            image.file = stem + ".png";
            image.fromCache = true;
            std::string line;
            int fields = 0;
            while (std::getline(in, line)) {
                const auto equals = line.find('=');
                if (equals == std::string::npos) {
                    continue;
                }
                const auto name = line.substr(0, equals);
                const auto value = line.substr(equals + 1);
                try {
                    if (name == "signature") {
                        image.signature = value;
                        ++fields;
                    } else if (name == "width") {
                        image.width = std::stoi(value);
                        ++fields;
                    } else if (name == "height") {
                        image.height = std::stoi(value);
                        ++fields;
                    } else if (name == "left") {
                        image.left = std::stof(value);
                        ++fields;
                    } else if (name == "right") {
                        image.right = std::stof(value);
                        ++fields;
                    } else if (name == "top") {
                        image.top = std::stof(value);
                        ++fields;
                    } else if (name == "bottom") {
                        image.bottom = std::stof(value);
                        ++fields;
                    }
                } catch (...) {
                    return std::nullopt;
                }
            }
            if (fields != 7 || image.signature != signature) {
                return std::nullopt;
            }
            return image;
        }

        bool WriteImage(const Request& request, const Rendered& rendered, Image& image, const Log& log)
        {
            std::error_code error;
            std::filesystem::create_directories(request.outputDirectory, error);

            std::size_t length = 0;
            void* png = tdefl_write_image_to_png_file_in_memory_ex(rendered.rgba.data(), rendered.width, rendered.height, 4, &length,
                                                                   MZ_DEFAULT_LEVEL, MZ_FALSE);
            if (!png) {
                log("DovahHub: map terrain could not encode " + image.file);
                return false;
            }
            const auto pngPath = request.outputDirectory / image.file;
            const auto temporary = request.outputDirectory / (image.file + ".tmp");
            bool written = false;
            {
                std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
                if (out) {
                    out.write(static_cast<const char*>(png), static_cast<std::streamsize>(length));
                    written = static_cast<bool>(out);
                }
            }
            mz_free(png);
            if (written) {
                std::filesystem::rename(temporary, pngPath, error);
                written = !error;
            }
            if (!written) {
                std::filesystem::remove(temporary, error);
                log("DovahHub: map terrain could not write " + pngPath.string());
                return false;
            }

            // The description goes last: a picture only counts as cached
            // once its description (with the signature) is complete.
            std::ofstream text(request.outputDirectory / (FileStem(image.key) + ".txt"), std::ios::trunc);
            text << "signature=" << image.signature << '\n'
                 << "width=" << rendered.width << '\n'
                 << "height=" << rendered.height << '\n'
                 << "left=" << rendered.left << '\n'
                 << "right=" << rendered.right << '\n'
                 << "top=" << rendered.top << '\n'
                 << "bottom=" << rendered.bottom << '\n';
            if (!text) {
                log("DovahHub: map terrain could not write the description for " + image.file);
                return false;
            }
            image.width = rendered.width;
            image.height = rendered.height;
            image.left = rendered.left;
            image.right = rendered.right;
            image.top = rendered.top;
            image.bottom = rendered.bottom;
            return true;
        }

        std::string Milliseconds(std::chrono::steady_clock::time_point since)
        {
            return std::to_string(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - since).count()) + " ms";
        }

        void BuildUnchecked(const Request& request, const Log& log, const Ready& ready)
        {
            std::unordered_map<std::string, std::uint32_t> loadIndex;
            for (std::uint32_t i = 0; i < request.loadOrder.size(); ++i) {
                loadIndex.emplace(Lower(request.loadOrder[i]), i);
            }

            // Worlds whose picture is already up to date need no reading.
            Gathered gathered;
            std::unordered_map<Identity, std::string> signatures;
            for (const auto& world : request.worlds) {
                const auto signature = Signature(request, world);
                if (auto cached = ReadCached(request, world, signature)) {
                    log("DovahHub: map terrain for " + world.key + " is up to date (cached)");
                    ready(*cached);
                    continue;
                }
                const auto plugin = loadIndex.find(Lower(world.plugin));
                if (plugin == loadIndex.end()) {
                    log("DovahHub: map terrain skipped " + world.key + " (its plugin isn't in the load order)");
                    continue;
                }
                const auto identity = MakeIdentity(plugin->second, world.localId);
                auto& data = gathered.worlds[identity];
                data.world = &world;
                data.identity = identity;
                signatures[identity] = signature;
            }
            if (gathered.worlds.empty()) {
                return;
            }

            const auto readStart = std::chrono::steady_clock::now();
            std::size_t landCount = 0;
            std::size_t pluginsRead = 0;
            for (std::uint32_t i = 0; i < request.loadOrder.size(); ++i) {
                const auto& name = request.loadOrder[i];
                if (ReadPlugin(request.dataDirectory / name, name, i, loadIndex, gathered, landCount, log)) {
                    ++pluginsRead;
                }
            }
            log("DovahHub: map terrain read " + std::to_string(pluginsRead) + " of " + std::to_string(request.loadOrder.size()) +
                " plugins in " + Milliseconds(readStart) + " (" + std::to_string(landCount) + " landscape records, " +
                std::to_string(gathered.waterPlanes.size()) + " water planes)");

            // How the ground textures were sorted, and a few that matched nothing, for tuning.
            static const char* const kGroundNames[] = { "unrecognised", "road", "snow", "ash", "autumn", "tundra", "marsh",
                                                        "sand", "forest", "grass", "dirt", "rock" };
            std::string grounds;
            for (int i = 0; i < static_cast<int>(Ground::kCount); ++i) {
                if (gathered.groundCounts[i]) {
                    grounds += (grounds.empty() ? "" : ", ") + std::to_string(gathered.groundCounts[i]) + " " + kGroundNames[i];
                }
            }
            log("DovahHub: map terrain ground textures: " + (grounds.empty() ? std::string("none") : grounds));
            if (!gathered.unrecognisedGrounds.empty()) {
                std::string names;
                for (const auto& name : gathered.unrecognisedGrounds) {
                    names += (names.empty() ? "" : ", ") + name;
                }
                log("DovahHub: map terrain unrecognised ground textures (plain stone): " + names);
            }

            for (auto& [identity, world] : gathered.worlds) {
                const auto drawStart = std::chrono::steady_clock::now();
                std::vector<const WaterPlane*> planes;
                for (const auto& [ref, plane] : gathered.waterPlanes) {
                    if (plane.world == identity) {
                        planes.push_back(&plane);
                    }
                }
                auto rendered = Render(world, planes, log);
                if (!rendered) {
                    continue;
                }
                Image image;
                image.key = world.world->key;
                image.file = FileStem(image.key) + ".png";
                image.signature = signatures[identity];
                if (WriteImage(request, *rendered, image, log)) {
                    log("DovahHub: map terrain drew " + image.key + " (" + std::to_string(rendered->width) + "x" +
                        std::to_string(rendered->height) + ", " + std::to_string(world.cells.size()) + " cells, " +
                        std::to_string(planes.size()) + " water planes) in " + Milliseconds(drawStart));
                    ready(image);
                }
            }
        }
    }

    void Build(const Request& request, const Log& log, const Ready& ready)
    {
        try {
            BuildUnchecked(request, log, ready);
        } catch (const std::exception& error) {
            log(std::string("DovahHub: map terrain failed: ") + error.what());
        } catch (...) {
            log("DovahHub: map terrain failed with an unknown error");
        }
    }
}
