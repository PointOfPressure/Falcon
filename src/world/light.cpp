#include "falcon/util/scratch_pool.hpp"
#include "falcon/world/light.hpp"

#include <algorithm>
#include <bit>
#include <cstring>
#include <utility>
#include <vector>

namespace falcon {
namespace {

// The working volume: the middle chunk and the 8 around it, 48 x 48 columns of 512 cells (384 used), column-major so a
// column is contiguous (sky light is filled and searched down columns).
constexpr int kSpan = 48;
constexpr int kColumns = kSpan * kSpan;
constexpr int kStride = 512;
constexpr std::size_t kCells = static_cast<std::size_t>(kColumns) * kStride;

struct ColumnTables {
    std::array<std::uint8_t, kColumns> x{}, z{};
    ColumnTables() {
        for (int c = 0; c < kColumns; ++c) {
            x[static_cast<std::size_t>(c)] = static_cast<std::uint8_t>(c % kSpan);
            z[static_cast<std::size_t>(c)] = static_cast<std::uint8_t>(c / kSpan);
        }
    }
};
const ColumnTables kTables;

struct Scratch {
    std::vector<std::uint8_t> opacity, sky, block;
    std::vector<std::int16_t> top;  // per column: y index of the highest cell that blocks any light, -1 if none
    std::vector<std::uint32_t> queue;
    std::vector<std::uint32_t> emitters;
    std::vector<Block> decoded;
    Scratch() : opacity(kCells), sky(kCells), block(kCells), top(kColumns), decoded(kSectionVolume) { queue.reserve(1 << 16); }
};

// Spreads light from the cells in `queue` (already holding their level in `level`). `skyMode`: the sky rule that full
// light goes straight down through clear blocks without losing a level.
void flood(std::vector<std::uint8_t>& level, const std::vector<std::uint8_t>& opacity, std::vector<std::uint32_t>& queue, bool skyMode) {
    for (std::size_t head = 0; head < queue.size(); ++head) {
        const std::uint32_t idx = queue[head];
        const int l = level[idx];
        if (l <= 1) continue;
        const int y = static_cast<int>(idx & (kStride - 1));
        const std::uint32_t col = idx >> 9;
        const int cx = kTables.x[col], cz = kTables.z[col];
        const auto visit = [&](std::uint32_t n, bool down) {
            const int o = opacity[n];
            if (o >= 15) return;
            const int next = (skyMode && down && l == 15) ? 15 - o : l - std::max(1, o);
            if (next > level[n]) {
                level[n] = static_cast<std::uint8_t>(next);
                queue.push_back(n);
            }
        };
        if (y > 0) visit(idx - 1, true);
        if (y < kSectionCount * 16 - 1) visit(idx + 1, false);
        if (cx > 0) visit(idx - kStride, false);
        if (cx < kSpan - 1) visit(idx + kStride, false);
        if (cz > 0) visit(idx - kSpan * kStride, false);
        if (cz < kSpan - 1) visit(idx + kSpan * kStride, false);
    }
    queue.clear();
}

std::shared_ptr<const NibbleArray> pack(const std::vector<std::uint8_t>& level, int chunkX0, int chunkZ0, int sy, std::uint8_t& fill) {
    int lo = 15, hi = 0;
    for (int z = 0; z < 16; ++z) {
        for (int x = 0; x < 16; ++x) {
            const std::size_t base = (static_cast<std::size_t>(chunkZ0 + z) * kSpan + static_cast<std::size_t>(chunkX0 + x)) * kStride + static_cast<std::size_t>(sy) * 16;
            for (int y = 0; y < 16; ++y) {
                const int v = level[base + static_cast<std::size_t>(y)];
                lo = std::min(lo, v);
                hi = std::max(hi, v);
            }
        }
    }
    if (lo == hi) {
        fill = static_cast<std::uint8_t>(lo);
        return nullptr;
    }
    auto a = std::make_shared<NibbleArray>();
    for (int z = 0; z < 16; ++z) {
        for (int x = 0; x < 16; ++x) {
            const std::size_t base = (static_cast<std::size_t>(chunkZ0 + z) * kSpan + static_cast<std::size_t>(chunkX0 + x)) * kStride + static_cast<std::size_t>(sy) * 16;
            for (int y = 0; y < 16; ++y) a->set(SectionData::index(x, y, z), level[base + static_cast<std::size_t>(y)]);
        }
    }
    return a;
}

// ---- bit-parallel flood ----
// One bit a cell: a word is the 48 cells along x of one (y, z), so a step in x is a shift and a step in y or z a neighbouring
// word. A whole level is spread at once. Rows have one empty guard word on every side.
constexpr int kRowZ = kSpan + 2;
constexpr int kHeight = kSectionCount * 16;
constexpr std::size_t kWords = static_cast<std::size_t>(kHeight + 2) * kRowZ;
constexpr std::size_t rowAt(int y, int z) { return static_cast<std::size_t>(y + 1) * kRowZ + static_cast<std::size_t>(z + 1); }

struct Bits {
    std::vector<std::uint64_t> pass, filled, unlit, front, next;
    std::array<std::vector<std::uint64_t>, 4> sky, block;  // the light level, one bit plane each
    std::vector<std::pair<std::uint32_t, std::uint8_t>> emitters;  // (row word, x) packed, level
    std::vector<Block> decoded;
    Bits() : pass(kWords), filled(kWords), unlit(kWords), front(kWords), next(kWords), decoded(kSectionVolume) {
        for (auto* planes : {&sky, &block}) {
            for (auto& p : *planes) p.resize(kWords);
        }
    }
};

// Spreads from level `from` down. `front` holds the cells of that level (within rows [lo, hi] of y); `seed(level, lo, hi)`
// adds the sources of a level.
template <class Seed>
void floodBits(Bits& b, std::array<std::vector<std::uint64_t>, 4>& planes, int from, int lo, int hi, const Seed& seed) {
    for (int level = from; level >= 1; --level) {
        seed(level, lo, hi);
        if (lo > hi) continue;
        for (int plane = 0; plane < 4; ++plane) {
            if ((level >> plane & 1) == 0) continue;
            for (std::size_t i = rowAt(lo, 0); i <= rowAt(hi, kSpan - 1); ++i) planes[static_cast<std::size_t>(plane)][i] |= b.front[i];
        }
        if (level == 1) break;
        const int nlo = std::max(0, lo - 1), nhi = std::min(kHeight - 1, hi + 1);
        const std::uint64_t* f = b.front.data();
        int alo = kHeight, ahi = -1;
        for (int y = nlo; y <= nhi; ++y) {
            std::uint64_t any = 0;
            const std::size_t row = rowAt(y, 0);
            for (std::size_t i = row; i < row + kSpan; ++i) {
                const std::uint64_t n = ((f[i] << 1) | (f[i] >> 1) | f[i - 1] | f[i + 1] | f[i - kRowZ] | f[i + kRowZ]) & b.pass[i] & b.unlit[i];
                b.next[i] = n;
                b.unlit[i] ^= n;
                any |= n;
            }
            if (any != 0) {
                alo = std::min(alo, y);
                ahi = y;
            }
        }
        for (int y = lo; y <= hi; ++y) std::fill_n(b.front.begin() + static_cast<std::ptrdiff_t>(rowAt(y, 0)), kSpan, 0ull);
        for (int y = alo; y <= ahi; ++y) std::copy_n(b.next.begin() + static_cast<std::ptrdiff_t>(rowAt(y, 0)), kSpan, b.front.begin() + static_cast<std::ptrdiff_t>(rowAt(y, 0)));
        lo = alo;
        hi = ahi;
    }
    if (lo <= hi) std::fill(b.front.begin(), b.front.end(), 0ull);
}

// Bit i of a 16-bit value to bit 4i.
constexpr std::uint64_t spread4(std::uint64_t v) {
    v = (v | (v << 24)) & 0x000000FF000000FFull;
    v = (v | (v << 12)) & 0x000F000F000F000Full;
    v = (v | (v << 6)) & 0x0303030303030303ull;
    v = (v | (v << 3)) & 0x1111111111111111ull;
    return v;
}

std::shared_ptr<const NibbleArray> packBits(const std::array<std::vector<std::uint64_t>, 4>& planes, int sy, std::uint8_t& fill) {
    static_assert(std::endian::native == std::endian::little);
    {  // most sections are one level all through (open sky, unlit rock): found before spreading any bits
        int level = 0;
        bool uniform = true;
        for (int plane = 0; plane < 4 && uniform; ++plane) {
            std::uint64_t lo = ~0ull, hi = 0;
            for (int y = 0; y < 16; ++y) {
                for (int z = 0; z < 16; ++z) {
                    const std::uint64_t w = (planes[static_cast<std::size_t>(plane)][rowAt(sy * 16 + y, 16 + z)] >> 16) & 0xFFFF;
                    lo &= w;
                    hi |= w;
                }
            }
            if (hi == 0) continue;
            if (lo == 0xFFFF) level |= 1 << plane;
            else uniform = false;
        }
        if (uniform) {
            fill = static_cast<std::uint8_t>(level);
            return nullptr;
        }
    }
    std::array<std::uint64_t, 256> words;
    std::size_t out = 0;
    for (int y = 0; y < 16; ++y) {
        for (int z = 0; z < 16; ++z) {
            const std::size_t i = rowAt(sy * 16 + y, 16 + z);
            std::uint64_t w = 0;
            for (int plane = 0; plane < 4; ++plane) w |= spread4((planes[static_cast<std::size_t>(plane)][i] >> 16) & 0xFFFF) << plane;
            words[out++] = w;
        }
    }
    auto a = std::make_shared<NibbleArray>();
    static_assert(sizeof(words) == 2048);
    std::memcpy(a->data.data(), words.data(), a->data.size());
    return a;
}

// The same light as the cell-by-cell flood. False when a block dims light by 2..14 levels, which one bit a cell cannot say.
bool computeBits(const LightInput& input, ChunkLight& light) {
    static ScratchPool<Bits> pool;
    const ScratchPool<Bits>::Lease lease = pool.take();
    Bits& b = *lease;
    const BlockRegistry& registry = blockRegistry();
    std::fill(b.pass.begin(), b.pass.end(), 0ull);
    for (int y = 0; y < kHeight; ++y) std::fill_n(b.pass.begin() + static_cast<std::ptrdiff_t>(rowAt(y, 0)), kSpan, 0x0000FFFFFFFFFFFFull);
    std::fill(b.filled.begin(), b.filled.end(), 0ull);
    std::fill(b.front.begin(), b.front.end(), 0ull);
    for (auto* planes : {&b.sky, &b.block}) {
        for (auto& p : *planes) std::fill(p.begin(), p.end(), 0ull);
    }
    b.emitters.clear();
    int emitTop = 0;

    for (int cz = 0; cz < 3; ++cz) {
        for (int cx = 0; cx < 3; ++cx) {
            const auto& sections = input.chunks[static_cast<std::size_t>(cx + 3 * cz)];
            for (int sy = 0; sy < kSectionCount; ++sy) {
                const SectionPtr& sec = sections[static_cast<std::size_t>(sy)];
                if (!sec) continue;
                const auto emitter = [&](std::size_t row, int x, int level) {
                    b.emitters.emplace_back(static_cast<std::uint32_t>(row << 6 | static_cast<std::size_t>(cx * 16 + x)), static_cast<std::uint8_t>(level));
                    emitTop = std::max(emitTop, level);
                };
                if (sec->isUniform()) {
                    const StateInfo& info = registry.state(sec->uniform);
                    if (info.dampening > 1 && info.dampening < 15) return false;
                    if (info.dampening == 0 && info.emission == 0) continue;
                    for (int y = 0; y < 16; ++y) {
                        for (int z = 0; z < 16; ++z) {
                            const std::size_t row = rowAt(sy * 16 + y, cz * 16 + z);
                            const std::uint64_t bits = 0xFFFFull << (cx * 16);
                            if (info.dampening != 0) b.filled[row] |= bits;
                            if (info.dampening >= 15) b.pass[row] &= ~bits;
                            if (info.emission > 0) {
                                for (int x = 0; x < 16; ++x) emitter(row, x, info.emission);
                            }
                        }
                    }
                    continue;
                }
                const std::size_t base = rowAt(sy * 16, cz * 16);
                const auto rowOf = [&](int r) { return base + static_cast<std::size_t>(r >> 4) * kRowZ + static_cast<std::size_t>(r & 15); };  // r = y * 16 + z
                if (sec->packing == Packing::Nibble || sec->packing == Packing::Byte) {
                    // What each palette entry does: bit 0 dims, bit 1 stops light.
                    std::array<std::uint8_t, 256> kind{}, level{};
                    bool anyKind = false, anyEmit = false;
                    for (std::size_t k = 0; k < sec->palette.size(); ++k) {
                        const StateInfo& info = registry.state(sec->palette[k]);
                        if (info.dampening > 1 && info.dampening < 15) return false;
                        kind[k] = static_cast<std::uint8_t>((info.dampening != 0 ? 1 : 0) | (info.dampening >= 15 ? 2 : 0));
                        level[k] = info.emission;
                        anyKind = anyKind || kind[k] != 0;
                        anyEmit = anyEmit || info.emission != 0;
                    }
                    if (!anyKind && !anyEmit) continue;
                    const std::uint8_t* data = sec->data.get();
                    const bool nibble = sec->packing == Packing::Nibble;
                    const auto entry = [&](int i) -> int { return nibble ? (data[i >> 1] >> ((i & 1) * 4)) & 15 : data[i]; };
                    for (int r = 0; r < 256; ++r) {
                        const std::size_t row = rowOf(r);
                        std::uint32_t filled = 0, blocked = 0;
                        for (int x = 0; x < 16; ++x) {
                            const std::uint32_t k = kind[static_cast<std::size_t>(entry(r * 16 + x))];
                            filled |= (k & 1) << x;
                            blocked |= (k >> 1) << x;
                        }
                        b.filled[row] |= static_cast<std::uint64_t>(filled) << (cx * 16);
                        b.pass[row] &= ~(static_cast<std::uint64_t>(blocked) << (cx * 16));
                    }
                    if (anyEmit) {
                        for (int i = 0; i < kSectionVolume; ++i) {
                            if (const int e = level[static_cast<std::size_t>(entry(i))]; e > 0) emitter(rowOf(i >> 4), i & 15, e);
                        }
                    }
                    continue;
                }
                sec->decode(b.decoded.data());  // more than 256 kinds of block: rare
                for (int i = 0; i < kSectionVolume; ++i) {
                    const StateInfo& info = registry.state(b.decoded[static_cast<std::size_t>(i)]);
                    if (info.dampening > 1 && info.dampening < 15) return false;
                    const std::size_t row = rowOf(i >> 4);
                    const std::uint64_t bit = 1ull << (cx * 16 + (i & 15));
                    if (info.dampening != 0) b.filled[row] |= bit;
                    if (info.dampening >= 15) b.pass[row] &= ~bit;
                    if (info.emission > 0) emitter(row, i & 15, info.emission);
                }
            }
        }
    }

    if (input.skylight) {
        // Full above the highest light-blocking cell of each column.
        std::array<std::uint64_t, kSpan> seen{};
        std::copy(b.pass.begin(), b.pass.end(), b.unlit.begin());
        int lowest = kHeight, highest = 0;  // the rows that have open sky; the highest light-blocking row
        for (int y = kHeight - 1; y >= 0; --y) {
            std::uint64_t open = 0;
            for (int z = 0; z < kSpan; ++z) {
                const std::size_t i = rowAt(y, z);
                seen[static_cast<std::size_t>(z)] |= b.filled[i];
                if (b.filled[i] != 0) highest = std::max(highest, y);
                const std::uint64_t lit = 0x0000FFFFFFFFFFFFull & ~seen[static_cast<std::size_t>(z)];
                b.front[i] = lit;
                b.unlit[i] &= ~lit;
                open |= lit;
            }
            if (open == 0) break;
            lowest = y;
        }
        // Above the highest block everything is 15 and has nothing to give: one such row is enough to spread from.
        const int top = std::min(kHeight - 1, highest + 1);
        for (int y = top + 1; y < kHeight; ++y) {
            const auto at = static_cast<std::ptrdiff_t>(rowAt(y, 0));
            for (auto& p : b.sky) std::fill_n(p.begin() + at, kSpan, 0x0000FFFFFFFFFFFFull);
            std::fill_n(b.front.begin() + at, kSpan, 0ull);
        }
        floodBits(b, b.sky, 15, lowest, top, [](int, int&, int&) {});
    }

    if (!b.emitters.empty()) {
        std::copy(b.pass.begin(), b.pass.end(), b.unlit.begin());
        // Emitters light their own cell even when it blocks light.
        std::vector<std::pair<std::uint32_t, std::uint8_t>>& e = b.emitters;
        for (const auto& [at, level] : e) b.unlit[at >> 6] |= 1ull << (at & 63);
        std::sort(e.begin(), e.end(), [](const auto& a, const auto& c) { return a.second > c.second; });
        std::size_t head = 0;
        floodBits(b, b.block, emitTop, kHeight, -1, [&](int level, int& lo, int& hi) {
            for (; head < e.size() && e[head].second >= level; ++head) {
                const std::size_t row = e[head].first >> 6;
                const std::uint64_t bit = 1ull << (e[head].first & 63);
                if ((b.unlit[row] & bit) == 0) continue;
                b.unlit[row] ^= bit;
                b.front[row] |= bit;
                const int y = static_cast<int>(row / kRowZ) - 1;
                lo = std::min(lo, y);
                hi = std::max(hi, y);
            }
        });
    }

    for (int sy = 0; sy < kSectionCount; ++sy) {
        const std::size_t i = static_cast<std::size_t>(sy);
        light.sky[i] = packBits(b.sky, sy, light.skyFill[i]);
        light.block[i] = packBits(b.block, sy, light.blockFill[i]);
    }
    return true;
}

}  // namespace

std::size_t ChunkLight::memoryBytes() const {
    std::size_t bytes = sizeof(ChunkLight);
    for (int s = 0; s < kSectionCount; ++s) {
        if (sky[static_cast<std::size_t>(s)]) bytes += sizeof(NibbleArray);
        if (block[static_cast<std::size_t>(s)]) bytes += sizeof(NibbleArray);
    }
    return bytes;
}

LightInput snapshotLightInput(const Level& level, int chunkX, int chunkZ) {
    LightInput in;
    for (int dz = -1; dz <= 1; ++dz) {
        for (int dx = -1; dx <= 1; ++dx) {
            const Chunk* c = level.chunkForSnapshot({chunkX + dx, chunkZ + dz});
            if (!c) continue;
            auto& sections = in.chunks[static_cast<std::size_t>((dx + 1) + 3 * (dz + 1))];
            for (std::size_t i = 0; i < sections.size(); ++i) sections[i] = c->snapshotSection(i);
        }
    }
    return in;
}

std::shared_ptr<const ChunkLight> computeChunkLight(const LightInput& input) {
    if (auto fast = std::make_shared<ChunkLight>(); computeBits(input, *fast)) return fast;
    static ScratchPool<Scratch> pool;  // (3.5 MB each: shared, not one a worker)
    const ScratchPool<Scratch>::Lease lease = pool.take();
    Scratch& s = *lease;
    const BlockRegistry& registry = blockRegistry();
    std::fill(s.opacity.begin(), s.opacity.end(), std::uint8_t{0});
    std::fill(s.sky.begin(), s.sky.end(), std::uint8_t{0});
    std::fill(s.block.begin(), s.block.end(), std::uint8_t{0});
    s.emitters.clear();

    // 1. What blocks light, and what gives it off.
    for (int cz = 0; cz < 3; ++cz) {
        for (int cx = 0; cx < 3; ++cx) {
            const auto& sections = input.chunks[static_cast<std::size_t>(cx + 3 * cz)];
            for (int sy = 0; sy < kSectionCount; ++sy) {
                const SectionPtr& sec = sections[static_cast<std::size_t>(sy)];
                if (!sec) continue;  // air: no opacity, no emission
                const auto cellIndex = [&](int x, int y, int z) {
                    return (static_cast<std::size_t>(cz * 16 + z) * kSpan + static_cast<std::size_t>(cx * 16 + x)) * kStride + static_cast<std::size_t>(sy) * 16 + static_cast<std::size_t>(y);
                };
                if (sec->isUniform()) {
                    const StateInfo& info = registry.state(sec->uniform);
                    if (info.dampening == 0 && info.emission == 0) continue;
                    for (int z = 0; z < 16; ++z) {
                        for (int x = 0; x < 16; ++x) {
                            for (int y = 0; y < 16; ++y) {
                                const std::size_t i = cellIndex(x, y, z);
                                s.opacity[i] = info.dampening;
                                if (info.emission > 0) {
                                    s.block[i] = info.emission;
                                    s.emitters.push_back(static_cast<std::uint32_t>(i));
                                }
                            }
                        }
                    }
                    continue;
                }
                sec->decode(s.decoded.data());
                Block last = Block::Air;
                std::uint8_t damp = 0, emit = 0;
                bool haveLast = false;
                for (int i = 0; i < kSectionVolume; ++i) {
                    const Block b = s.decoded[static_cast<std::size_t>(i)];
                    if (!haveLast || b != last) {
                        const StateInfo& info = registry.state(b);
                        damp = info.dampening;
                        emit = info.emission;
                        last = b;
                        haveLast = true;
                    }
                    if (damp == 0 && emit == 0) continue;
                    const std::size_t at = cellIndex(i & 15, i >> 8, (i >> 4) & 15);
                    s.opacity[at] = damp;
                    if (emit > 0) {
                        s.block[at] = emit;
                        s.emitters.push_back(static_cast<std::uint32_t>(at));
                    }
                }
            }
        }
    }

    // 2. Sky light: full above the highest light-blocking cell of each column, then flooded into the shadows.
    for (int col = 0; col < kColumns && input.skylight; ++col) {
        const std::size_t base = static_cast<std::size_t>(col) * kStride;
        int top = kSectionCount * 16 - 1;
        while (top >= 0 && s.opacity[base + static_cast<std::size_t>(top)] == 0) --top;
        s.top[static_cast<std::size_t>(col)] = static_cast<std::int16_t>(top);
        std::memset(&s.sky[base + static_cast<std::size_t>(top + 1)], 15, static_cast<std::size_t>(kSectionCount * 16 - 1 - top));
    }
    s.queue.clear();
    for (int col = 0; col < kColumns && input.skylight; ++col) {
        const int cx = kTables.x[static_cast<std::size_t>(col)], cz = kTables.z[static_cast<std::size_t>(col)];
        const int top = s.top[static_cast<std::size_t>(col)];
        const std::uint32_t base = static_cast<std::uint32_t>(col) * kStride;
        if (top >= 0 && top + 1 < kSectionCount * 16 && s.opacity[base + static_cast<std::size_t>(top)] < 15) s.queue.push_back(base + static_cast<std::uint32_t>(top + 1));
        // Light spills sideways into the columns whose top is higher: from this column's lit cells next to them.
        int highest = top;
        if (cx > 0) highest = std::max<int>(highest, s.top[static_cast<std::size_t>(col - 1)]);
        if (cx < kSpan - 1) highest = std::max<int>(highest, s.top[static_cast<std::size_t>(col + 1)]);
        if (cz > 0) highest = std::max<int>(highest, s.top[static_cast<std::size_t>(col - kSpan)]);
        if (cz < kSpan - 1) highest = std::max<int>(highest, s.top[static_cast<std::size_t>(col + kSpan)]);
        for (int y = top + 1; y <= highest && y < kSectionCount * 16; ++y) s.queue.push_back(base + static_cast<std::uint32_t>(y));
    }
    if (input.skylight) flood(s.sky, s.opacity, s.queue, true);

    // 3. Block light from the emitters.
    s.queue.assign(s.emitters.begin(), s.emitters.end());
    flood(s.block, s.opacity, s.queue, false);

    // 4. The middle chunk's part.
    auto light = std::make_shared<ChunkLight>();
    for (int sy = 0; sy < kSectionCount; ++sy) {
        const std::size_t i = static_cast<std::size_t>(sy);
        light->sky[i] = pack(s.sky, 16, 16, sy, light->skyFill[i]);
        light->block[i] = pack(s.block, 16, 16, sy, light->blockFill[i]);
    }
    return light;
}

void computeCarriedLight(const Level& level, int x, int y, int z, int lightLevel, int size, std::vector<std::uint8_t>& volume) {
    const auto total = static_cast<std::size_t>(size) * static_cast<std::size_t>(size) * static_cast<std::size_t>(size);
    volume.assign(total, 0);
    lightLevel = std::clamp(lightLevel, 0, 15);
    if (lightLevel == 0 || size < 1) return;
    const int half = size / 2;
    const int originX = x - half, originY = y - half, originZ = z - half;
    const auto indexOf = [size](int cx, int cy, int cz) { return static_cast<std::size_t>(cx + size * (cy + size * cz)); };
    // Flood out from the middle: a block loses one level (or more where the block it enters dims light). Highest level first, so
    // every block ends with the best level any path gives it.
    std::array<std::vector<std::size_t>, 16> byLevel;
    const std::size_t start = indexOf(half, half, half);
    volume[start] = static_cast<std::uint8_t>(lightLevel);
    byLevel[static_cast<std::size_t>(lightLevel)].push_back(start);
    const BlockRegistry& registry = blockRegistry();
    constexpr int kSteps[6][3] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};
    for (int l = lightLevel; l >= 2; --l) {  // level 1 lights nothing further
        const std::vector<std::size_t>& cells = byLevel[static_cast<std::size_t>(l)];
        for (std::size_t i = 0; i < cells.size(); ++i) {
            const std::size_t cell = cells[i];
            if (volume[cell] != l) continue;  // a better level got there since
            const int cx = static_cast<int>(cell % static_cast<std::size_t>(size));
            const int cy = static_cast<int>((cell / static_cast<std::size_t>(size)) % static_cast<std::size_t>(size));
            const int cz = static_cast<int>(cell / (static_cast<std::size_t>(size) * static_cast<std::size_t>(size)));
            for (const auto& step : kSteps) {
                const int nx = cx + step[0], ny = cy + step[1], nz = cz + step[2];
                if (nx < 0 || ny < 0 || nz < 0 || nx >= size || ny >= size || nz >= size) continue;
                const StateInfo& info = registry.state(level.block(originX + nx, originY + ny, originZ + nz));
                const int next = l - std::max(1, static_cast<int>(info.dampening));
                const std::size_t target = indexOf(nx, ny, nz);
                if (next > volume[target]) {
                    volume[target] = static_cast<std::uint8_t>(next);
                    byLevel[static_cast<std::size_t>(next)].push_back(target);
                }
            }
        }
    }
}

}  // namespace falcon
