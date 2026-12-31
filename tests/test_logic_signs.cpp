// Signs (world/sign.hpp): what dyes, ink sacs and honeycomb do to one, the colours its text is drawn in, and the compound it is kept as (which is
// the block entity's, so a server's is read the same way). No world and no graphics card.
#include "falcon/world/sign.hpp"
#include "test_logic.hpp"

namespace {
falcon::StyledText line(const char* text) {
    falcon::TextSpan span;
    span.text = text;
    return {span};
}
}  // namespace

void testSigns() {
    using namespace falcon;

    // A face with nothing on it takes no dye or ink; honeycomb does not ask.
    {
        Sign sign;
        LCHECK(applyToSign(sign, true, "red_dye") == SignApply::None);
        LCHECK(applyToSign(sign, true, "glow_ink_sac") == SignApply::None);
        LCHECK(applyToSign(sign, true, "honeycomb") == SignApply::Waxed);
        LCHECK(applyToSign(sign, true, "honeycomb") == SignApply::None);
    }

    // Only the face clicked changes, a change that changes nothing is refused, and wax ends them all.
    {
        Sign sign;
        sign.front.lines[0] = line("front");
        sign.back.lines[0] = line("back");
        LCHECK(applyToSign(sign, true, "ink_sac") == SignApply::None);  // (it does not glow yet)
        LCHECK(applyToSign(sign, true, "glow_ink_sac") == SignApply::Glow);
        LCHECK(applyToSign(sign, true, "glow_ink_sac") == SignApply::None);
        LCHECK(sign.front.glowing && !sign.back.glowing);
        LCHECK(applyToSign(sign, true, "ink_sac") == SignApply::Unglow);
        LCHECK(applyToSign(sign, true, "light_blue_dye") == SignApply::Dyed && sign.front.color == 3);
        LCHECK(applyToSign(sign, true, "light_blue_dye") == SignApply::None);
        LCHECK(sign.back.color == 15);
        LCHECK(applyToSign(sign, true, "stick") == SignApply::None);
        sign.waxed = true;
        LCHECK(applyToSign(sign, true, "red_dye") == SignApply::None);
    }

    // Plain dyed text is the dye at 0.4; glowing is the dye itself with that round it; black has a pale rim.
    LCHECK(signColors(14, false).text == 0x660000);
    LCHECK(signColors(14, true).text == 0xFF0000 && signColors(14, true).outline == 0x660000);
    LCHECK(signColors(15, true).text == 0x000000 && signColors(15, true).outline == 0xF0EBCC);

    // There and back, styles included.
    {
        Sign sign;
        sign.front.lines[1] = line("hello");
        sign.front.color = 11;
        sign.front.glowing = true;
        TextSpan styled;
        styled.text = "bold red";
        styled.bold = true;
        styled.hasColor = true;
        styled.rgb = 0xFF5555;
        sign.back.lines[2] = {styled};
        sign.waxed = true;
        const auto again = signFromNbt(signToNbt(sign));
        LCHECK(again && *again == sign);
        LCHECK(!signFromNbt(NbtTag::compound()));
    }

    // The store: a change is a new revision, a chunk that goes takes its own signs only, and the list reads back.
    {
        Signs signs;
        Sign sign;
        sign.front.lines[0] = line("a");
        signs.set({-1, 64, 0}, sign);
        signs.set({16, 70, 5}, sign);
        const auto first = signs.find({-1, 64, 0})->revision;
        signs.set({-1, 64, 0}, sign);
        LCHECK(signs.find({-1, 64, 0})->revision != first);
        Signs read;
        read.fromNbt(signs.toNbt());
        LCHECK(read.all().size() == 2 && read.find({16, 70, 5}) != nullptr && read.find({16, 70, 5})->sign == sign);
        read.eraseChunk(-1, 0);
        LCHECK(read.all().size() == 1 && read.find({-1, 64, 0}) == nullptr);
    }
}
