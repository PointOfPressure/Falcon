#include "falcon/world/sign.hpp"

#include "falcon/net/protocol_data.hpp"
#include "falcon/world/dye.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <vector>

namespace falcon {
namespace {

bool endsWith(std::string_view text, std::string_view suffix) { return text.size() >= suffix.size() && text.substr(text.size() - suffix.size()) == suffix; }

// One line as a text component: a plain string when it has no style, else {text: "", extra: [runs]}.
NbtTag lineToNbt(const StyledText& line) {
    const bool plain = std::all_of(line.begin(), line.end(), [](const TextSpan& s) {
        return !s.hasColor && !s.bold && !s.italic && !s.underlined && !s.strikethrough && s.font.empty();
    });
    if (plain) return NbtTag::ofString(plainText(line));
    std::vector<NbtTag> runs;
    for (const TextSpan& span : line) {
        NbtTag run = NbtTag::compound();
        run.put("text", NbtTag::ofString(span.text));
        if (span.hasColor) {
            static const char* const kHex = "0123456789abcdef";
            std::string color = "#";
            for (int shift = 20; shift >= 0; shift -= 4) color += kHex[(span.rgb >> shift) & 15];
            run.put("color", NbtTag::ofString(color));
        }
        if (span.bold) run.put("bold", NbtTag::ofBool(true));
        if (span.italic) run.put("italic", NbtTag::ofBool(true));
        if (span.underlined) run.put("underlined", NbtTag::ofBool(true));
        if (span.strikethrough) run.put("strikethrough", NbtTag::ofBool(true));
        if (!span.font.empty()) run.put("font", NbtTag::ofString(span.font));
        runs.push_back(std::move(run));
    }
    NbtTag component = NbtTag::compound();
    component.put("text", NbtTag::ofString(""));
    component.put("extra", NbtTag::ofList(std::move(runs)));
    return component;
}

NbtTag textToNbt(const SignText& text) {
    std::vector<NbtTag> messages;
    // (a list holds one type of tag: if any line needs a compound, they all are compounds)
    bool anyStyled = false;
    for (const StyledText& line : text.lines) messages.push_back(lineToNbt(line));
    for (const NbtTag& m : messages) anyStyled = anyStyled || m.type == NbtTag::Type::Compound;
    if (anyStyled) {
        for (NbtTag& m : messages) {
            if (m.type != NbtTag::Type::String) continue;
            NbtTag wrapped = NbtTag::compound();
            wrapped.put("text", std::move(m));
            m = std::move(wrapped);
        }
    }
    NbtTag out = NbtTag::compound();
    out.put("messages", NbtTag::ofList(std::move(messages)));
    out.put("color", NbtTag::ofString(std::string(dye::kNames[static_cast<std::size_t>(text.color)])));
    out.put("has_glowing_text", NbtTag::ofBool(text.glowing));
    return out;
}

SignText textFromNbt(const NbtTag& tag) {
    SignText out;
    if (const NbtTag* messages = tag.get("messages"); messages != nullptr && messages->type == NbtTag::Type::List) {
        for (std::size_t i = 0; i < out.lines.size() && i < messages->items.size(); ++i) out.lines[i] = net::componentToStyled(messages->items[i]);
    }
    const std::string color = tag.getString("color");
    for (std::size_t i = 0; i < std::size(dye::kNames); ++i) {
        if (color == dye::kNames[i]) out.color = static_cast<int>(i);
    }
    out.glowing = tag.getInt("has_glowing_text", 0) != 0;
    return out;
}

}  // namespace

bool SignText::empty() const {
    return std::all_of(lines.begin(), lines.end(), [](const StyledText& line) { return plainText(line).empty(); });
}

NbtTag signToNbt(const Sign& sign) {
    NbtTag out = NbtTag::compound();
    out.put("front_text", textToNbt(sign.front));
    out.put("back_text", textToNbt(sign.back));
    out.put("is_waxed", NbtTag::ofBool(sign.waxed));
    return out;
}

std::optional<Sign> signFromNbt(const NbtTag& tag) {
    const NbtTag* front = tag.get("front_text");
    const NbtTag* back = tag.get("back_text");
    if (front == nullptr && back == nullptr) return std::nullopt;
    Sign sign;
    if (front != nullptr) sign.front = textFromNbt(*front);
    if (back != nullptr) sign.back = textFromNbt(*back);
    sign.waxed = tag.getInt("is_waxed", 0) != 0;
    return sign;
}

const Signs::Entry* Signs::find(const Pos& pos) const {
    const auto it = entries_.find(pos);
    return it == entries_.end() ? nullptr : &it->second;
}

void Signs::set(const Pos& pos, Sign sign) { entries_[pos] = Entry{std::move(sign), ++revision_}; }

void Signs::eraseChunk(int chunkX, int chunkZ) {
    std::erase_if(entries_, [&](const auto& e) { return (e.first[0] >> 4) == chunkX && (e.first[2] >> 4) == chunkZ; });
}

NbtTag Signs::toNbt() const {
    std::vector<NbtTag> list;
    for (const auto& [pos, entry] : entries_) {
        NbtTag tag = signToNbt(entry.sign);
        tag.put("x", NbtTag::ofInteger(NbtTag::Type::Int, pos[0]));
        tag.put("y", NbtTag::ofInteger(NbtTag::Type::Int, pos[1]));
        tag.put("z", NbtTag::ofInteger(NbtTag::Type::Int, pos[2]));
        list.push_back(std::move(tag));
    }
    return NbtTag::ofList(std::move(list));
}

void Signs::fromNbt(const NbtTag& list) {
    entries_.clear();
    if (list.type != NbtTag::Type::List) return;
    for (const NbtTag& tag : list.items) {
        if (auto sign = signFromNbt(tag)) {
            set({static_cast<int>(tag.getInt("x", 0)), static_cast<int>(tag.getInt("y", 0)), static_cast<int>(tag.getInt("z", 0))}, std::move(*sign));
        }
    }
}

bool isSignBlockName(std::string_view name) { return endsWith(name, "_sign"); }

std::optional<SignFrame> signFrame(const BlockRegistry& registry, Block block) {
    const std::string_view name = registry.type(block).name;
    if (!isSignBlockName(name)) return std::nullopt;
    const bool hanging = endsWith(name, "_hanging_sign");
    const bool wall = endsWith(name, hanging ? "_wall_hanging_sign" : "_wall_sign");
    float yaw = 0.0f;  // degrees from south, clockwise seen from above
    if (wall) {
        const std::string_view facing = registry.get(block, "facing");
        yaw = facing == "west" ? 90.0f : facing == "north" ? 180.0f : facing == "east" ? 270.0f : 0.0f;
    } else {
        yaw = static_cast<float>(std::atoi(std::string(registry.get(block, "rotation")).c_str())) * 22.5f;
    }
    SignFrame f;
    f.normalX = -std::sin(yaw * 0.017453292f);
    f.normalZ = std::cos(yaw * 0.017453292f);
    if (hanging) {
        f.center = {0.5f, 5.0f / 16.0f, 0.5f};
        f.halfThickness = 1.0f / 16.0f;
        f.scale = 0.015625f * 0.9f;
        f.lineHeight = 9;
        f.maxWidth = 60;
    } else {
        f.halfThickness = 0.66667f / 16.0f;
        f.scale = 0.015625f * (2.0f / 3.0f);
        if (wall) {  // the board against the block behind, seven pixels from the middle
            f.center = {0.5f - f.normalX * 7.0f / 16.0f, 8.33333f / 16.0f, 0.5f - f.normalZ * 7.0f / 16.0f};
        } else {
            f.center = {0.5f, 13.33333f / 16.0f, 0.5f};
        }
    }
    return f;
}

bool facesSignFront(const SignFrame& frame, int bx, int bz, double x, double z) {
    return (x - (bx + static_cast<double>(frame.center[0]))) * frame.normalX + (z - (bz + static_cast<double>(frame.center[2]))) * frame.normalZ >= 0.0;
}

std::uint32_t signDyeTextColor(int dye) {
    static constexpr std::uint32_t kColors[16] = {0xFFFFFF, 0xFF681F, 0xFF00FF, 0x9AC0CD, 0xFFFF00, 0xBFFF00, 0xFF69B4, 0x808080,
                                                  0xD3D3D3, 0x00FFFF, 0xA020F0, 0x0000FF, 0x8B4513, 0x00FF00, 0xFF0000, 0x000000};
    return kColors[dye & 15];
}

SignColors signColors(int dye, bool glowing) {
    const std::uint32_t full = signDyeTextColor(dye);
    const auto darkened = [](std::uint32_t rgb) {
        const auto part = [rgb](int shift) { return static_cast<std::uint32_t>(static_cast<float>((rgb >> shift) & 0xFF) * 0.4f) << shift; };
        return part(16) | part(8) | part(0);
    };
    if (!glowing) return {darkened(full), 0};
    // Black cannot glow: it gets a pale rim instead.
    return {full, (dye & 15) == 15 ? 0xF0EBCCu : darkened(full)};
}

SignApply applyToSign(Sign& sign, bool front, std::string_view item) {
    if (item == "honeycomb") {
        if (sign.waxed) return SignApply::None;
        sign.waxed = true;
        return SignApply::Waxed;
    }
    if (sign.waxed) return SignApply::None;
    SignText& text = sign.side(front);
    if (text.empty()) return SignApply::None;
    if (item == "glow_ink_sac") {
        if (text.glowing) return SignApply::None;
        text.glowing = true;
        return SignApply::Glow;
    }
    if (item == "ink_sac") {
        if (!text.glowing) return SignApply::None;
        text.glowing = false;
        return SignApply::Unglow;
    }
    if (endsWith(item, "_dye")) {
        for (std::size_t i = 0; i < std::size(dye::kNames); ++i) {
            if (item.substr(0, item.size() - 4) != dye::kNames[i] || text.color == static_cast<int>(i)) continue;
            text.color = static_cast<int>(i);
            return SignApply::Dyed;
        }
    }
    return SignApply::None;
}

}  // namespace falcon
