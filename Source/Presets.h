// Presets.h: "crystal type" presets. Each one starts from the plugin defaults
// and overrides a few parameters (values are in the parameters' own units).
#pragma once

#include <cstdint>
#include <string_view>
#include <utility>
#include <vector>

// Controls the presets never touch: switching crystals keeps the user's setting,
// and changing them doesn't mark a preset as edited.
inline bool presetIndependent(const char* paramId)
{
    for (const char* id : { "poles" })
        if (std::string_view(paramId) == id) return true;
    return false;
}

struct CrystalPreset
{
    const char* name;
    const char* tagline;
    std::uint32_t colour; // ARGB, for the gem in the sidebar
    std::vector<std::pair<const char*, float>> values;
};

// Where the numbers come from (see README, "Crystal types"):
//  - Shift = the crystal's colour. Colour is a light resonance: impurity atoms absorb
//    some light frequencies and the rest gets through. The centre of the light each
//    crystal passes is moved down 38 octaves into audio, and the shift is its distance
//    from clear quartz (white light, centre 529 nm).
//      shift = (c / lambda - c / 529.2 nm) / 2^38
//      Amethyst 425 nm violet -> +505 Hz · Smokey 590 nm brown -> -213 Hz
//      Garnet 650 nm red -> -383 Hz · Petrified Wood 750 nm hematite red -> -607 Hz
//  - Poles are NOT part of the presets: the Poles knob is the user's, and it keeps its
//    setting when you switch crystals (see kPresetIndependent).
//  - Ripple = how irregular the crystal is: cubic garnet is the most symmetric (0 dB,
//    maximally flat); amethyst is usually twinned (0.8); petrified wood has no order (1.5).
//  - IF Shift lifts the passband just enough that the shifted band's bottom stays
//    above ~90 Hz, so big downward shifts don't fold back through 0 Hz.
//  The tone stages (Color, Comp, Wah, Nuke, Low cut) are each crystal's character.
inline const std::vector<CrystalPreset>& crystalPresets()
{
    static const std::vector<CrystalPreset> presets {
        { "Quartz", "Clear: passes all light. The clean reference.", 0xffdfe7ec, {} },

        { "Amethyst", "Passes violet (425 nm): +505 Hz. Silky highs.", 0xff9b5de5,
          { { "detune", 505.f }, { "spread", 3.f }, { "bandwidth", 6000.f }, { "ripple", 0.8f },
            { "drive", 3.f }, { "color", 55.f }, { "colorband", 2.f }, { "output", -1.f },
            { "lowcut", 1.f }, { "lowcutfreq", 800.f } } },

        { "Smokey", "Passes brown (590 nm): -213 Hz. Low-mid grit, 4:1.", 0xff8d7b6a,
          { { "detune", -213.f }, { "ifshift", 10.f }, { "bandwidth", 3000.f }, { "drive", 4.f }, { "feedback", 12.f },
            { "color", 45.f }, { "colorband", 1.f }, { "comp", 50.f }, { "ratio", 1.f }, { "output", -1.f } } },

        { "Garnet", "Passes red (650 nm): -383 Hz. Smooth, low-end grit.", 0xffa4161a,
          { { "detune", -383.f }, { "ifshift", 180.f }, { "bandwidth", 3000.f }, { "ripple", 0.f },
            { "color", 60.f }, { "colorband", 0.f } } },

        { "Petrified Wood", "Deep red (750 nm): -607 Hz. Slammed, rocking wah.", 0xffb07d4f,
          { { "detune", -607.f }, { "ifshift", 450.f }, { "bandwidth", 3500.f }, { "ripple", 1.5f },
            { "color", 70.f }, { "colorband", 0.f }, { "nuke", 1.f }, { "wah", 80.f }, { "wahrate", 1.2f },
            { "output", -4.f } } },
    };
    return presets;
}
