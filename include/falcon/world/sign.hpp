#pragma once

#include "falcon/assets/nbt.hpp"
#include "falcon/text/styled_text.hpp"
#include "falcon/world/block_registry.hpp"

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>

namespace falcon {

// The text of one face of a sign (SignText): four lines, the dye they are written in (DyeColor's order, black to start with) and whether they glow.
struct SignText {
    std::array<StyledText, 4> lines;
    int color = 15;  // DyeColor.BLACK
    bool glowing = false;
    [[nodiscard]] bool empty() const;
    bool operator==(const SignText&) const = default;
};

// What a sign keeps (SignBlockEntity): its two faces and whether honeycomb has closed it to changes.
struct Sign {
    SignText front, back;
    bool waxed = false;
    [[nodiscard]] SignText& side(bool isFront) { return isFront ? front : back; }
    [[nodiscard]] const SignText& side(bool isFront) const { return isFront ? front : back; }
    bool operator==(const Sign&) const = default;
};

// The block entity's compound: {front_text: {messages, color, has_glowing_text}, back_text, is_waxed}.
[[nodiscard]] NbtTag signToNbt(const Sign& sign);
// Nothing for a compound that is not a sign's (it has neither face).
[[nodiscard]] std::optional<Sign> signFromNbt(const NbtTag& tag);

// Every sign of one dimension that has something to keep, by position. Each change gives the entry a new revision, which is what the drawn text is cached by.
class Signs {
public:
    using Pos = std::array<int, 3>;
    struct Entry {
        Sign sign;
        std::uint64_t revision = 0;
    };
    [[nodiscard]] const Entry* find(const Pos& pos) const;
    void set(const Pos& pos, Sign sign);
    void erase(const Pos& pos) { entries_.erase(pos); }
    void eraseChunk(int chunkX, int chunkZ);
    void clear() { entries_.clear(); }
    [[nodiscard]] const std::map<Pos, Entry>& all() const { return entries_; }
    // A list of the compounds above, each with x, y and z. fromNbt replaces everything.
    [[nodiscard]] NbtTag toNbt() const;
    void fromNbt(const NbtTag& list);

private:
    std::map<Pos, Entry> entries_;
    std::uint64_t revision_ = 0;
};

// Where a sign block's text goes: the middle of its board (in the block, 0..1), the way its front faces (a unit vector on the ground plane) and the
// text's measures (SignRenderer and HangingSignRenderer).
struct SignFrame {
    std::array<float, 3> center{};
    float normalX = 0.0f, normalZ = 1.0f;
    float halfThickness = 0.0f;  // from the middle of the board to either face, in blocks
    float scale = 0.0f;          // blocks per font pixel
    int lineHeight = 10;
    int maxWidth = 90;           // font pixels
};
// Nothing for a block that is not a sign.
[[nodiscard]] std::optional<SignFrame> signFrame(const BlockRegistry& registry, Block block);
[[nodiscard]] bool isSignBlockName(std::string_view name);
// Whether a viewer at (x, z) stands on the front side of the sign in block (bx, bz).
[[nodiscard]] bool facesSignFront(const SignFrame& frame, int bx, int bz, double x, double z);

// DyeColor.getTextColor, 0xRRGGBB.
[[nodiscard]] std::uint32_t signDyeTextColor(int dye);
// The colours a face is drawn in (SignRenderer): `text` for the letters, `outline` round them when it glows.
struct SignColors {
    std::uint32_t text = 0, outline = 0;
};
[[nodiscard]] SignColors signColors(int dye, bool glowing);

// What an item used on a sign does (SignApplicator: dyes, glow ink sac, ink sac, honeycomb).
enum class SignApply : std::uint8_t { None, Dyed, Glow, Unglow, Waxed };
// Applies `item` to the face. None: the item does nothing here (the face has no text, it is already so, or the item is not one of these).
[[nodiscard]] SignApply applyToSign(Sign& sign, bool front, std::string_view item);

}  // namespace falcon
