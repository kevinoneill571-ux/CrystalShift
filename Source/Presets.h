// Presets.h: "crystal type" presets. Each one starts from the plugin defaults
// and overrides a few parameters (values are in the parameters' own units).
#pragma once

#include <cstdint>
#include <utility>
#include <vector>

struct CrystalPreset
{
    const char* name;
    const char* tagline;
    std::uint32_t colour; // ARGB, for the gem in the sidebar
    std::vector<std::pair<const char*, float>> values;
};

inline const std::vector<CrystalPreset>& crystalPresets()
{
    static const std::vector<CrystalPreset> presets {
        { "Quartz", "The reference crystal. Clean SSB filter, no colour.", 0xffdfe7ec, {} },

        { "Amethyst", "Shifted up, silky high-end analog saturation.", 0xff9b5de5,
          { { "detune", 180.f }, { "spread", 3.f }, { "bandwidth", 6000.f }, { "ripple", 0.8f },
            { "drive", 3.f }, { "color", 55.f }, { "colorband", 2.f }, { "output", -1.f },
            { "lowcut", 1.f }, { "lowcutfreq", 420.f } } },

        { "Smokey", "Shifted down, warm low-mid grit, 4:1 compression.", 0xff8d7b6a,
          { { "detune", -120.f }, { "drive", 4.f }, { "feedback", 12.f }, { "color", 45.f }, { "colorband", 1.f },
            { "comp", 50.f }, { "ratio", 1.f }, { "output", -1.f } } },

        { "Garnet", "Shifted way down, saturated low end.", 0xffa4161a,
          { { "detune", -350.f }, { "ifshift", 200.f }, { "bandwidth", 3000.f }, { "poles", 7.f },
            { "color", 60.f }, { "colorband", 0.f } } },

        { "Petrified Wood", "Deepest shift, low-end grit, slammed, rocking wah.", 0xffb07d4f,
          { { "detune", -450.f }, { "ifshift", 300.f }, { "bandwidth", 3000.f }, { "poles", 8.f }, { "ripple", 1.f },
            { "color", 70.f }, { "colorband", 0.f }, { "nuke", 1.f }, { "wah", 80.f }, { "wahrate", 1.2f },
            { "output", -4.f } } },
    };
    return presets;
}
