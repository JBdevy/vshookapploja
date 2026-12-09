// Generated from assets/CatSynth.json by scripts/generate-synth-bank.mjs.
#pragma once
#include <array>

namespace jaras::audio::factory_bank {
inline constexpr std::array<const char*, 8> names{
    "Sine moog", "Sub Circuit", "Silk Strings", "Amber Brass", "Tine Keys", "Glide Lead", "Crystal Pad", "Velvet Pluck"
};
inline constexpr std::array<float, names.size()> holdMilliseconds{
    15000.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f
};
inline constexpr std::array<std::array<float, 34>, names.size()> patches{{
    {{ // Sine moog
        0.0f, 1.0f, -12.0f, 0.0f,
        0.0f, 1.0f, 0.0f, 0.0f,
        0.0f, 1.0f, 12.0f, 0.0f,
        0.0f, 18000.0f, 0.22f, 0.0f, 0.0f, 0.4f,
        0.008f, 25.0f, 0.72f, 0.029999999999999995f,
        0.011f, 0.28f, 0.4f, 0.24f,
        0.0f, 6.38f, 0.05f, 0.0f, 0.035f, 0.0f, 1.0f, 1.0f
    }},
    {{ // Sub Circuit
        2.0f, 0.65f, 0.0f, 0.0f,
        3.0f, 0.28f, -12.0f, 0.0f,
        0.0f, 0.19f, -12.0f, 0.0f,
        0.0f, 245.0f, 0.31f, 0.0f, 0.22f, 0.72f,
        0.004f, 0.24f, 0.58f, 0.095f,
        0.002f, 0.18f, 0.09f, 0.085f,
        0.0f, 4.2f, 0.0f, 0.0f, 0.025f, 0.0f, 0.82f, 1.0f
    }},
    {{ // Silk Strings
        2.0f, 0.48f, 0.0f, -7.0f,
        2.0f, 0.47f, 0.0f, 8.0f,
        1.0f, 0.17f, 12.0f, 2.0f,
        0.008f, 1480.0f, 0.12f, 0.0f, 0.05f, 0.32f,
        0.47f, 1.65f, 0.81f, 0.32f,
        0.72f, 1.21f, 0.61f, 0.91f,
        0.0f, 0.32f, 0.055f, 0.055f, 0.0f, 0.83f, 0.78f, 0.0f
    }},
    {{ // Amber Brass
        2.0f, 0.55f, 12.0f, -3.0f,
        2.0f, 0.42f, 12.0f, 5.0f,
        2.0f, 0.33f, 0.0f, 0.0f,
        0.004f, 780.0f, 0.23f, 0.0f, 0.18f, 0.64f,
        0.024f, 0.38f, 0.76f, 0.19f,
        0.078f, 0.41f, 0.31f, 0.18f,
        0.0f, 4.8f, 0.025f, 0.0f, 0.0f, 0.32f, 0.78f, 0.0f
    }},
    {{ // Tine Keys
        0.0f, 0.78f, 0.0f, 0.0f,
        1.0f, 0.28f, 12.0f, 2.0f,
        0.0f, 0.21f, 19.0f, -3.0f,
        0.0f, 1080.0f, 0.13f, 0.0f, 0.055f, 0.75f,
        0.003f, 1.21f, 0.23f, 0.46f,
        0.001f, 0.21f, 0.07f, 0.18f,
        0.0f, 4.9f, 0.0f, 0.0f, 0.0f, 0.24f, 0.84f, 0.0f
    }},
    {{ // Glide Lead
        2.0f, 0.57f, 0.0f, -2.0f,
        3.0f, 0.43f, 0.0f, 4.0f,
        1.0f, 0.19f, -12.0f, 0.0f,
        0.0f, 1260.0f, 0.39f, 0.0f, 0.29f, 0.47f,
        0.009f, 0.34f, 0.76f, 0.155f,
        0.017f, 0.31f, 0.3f, 0.14f,
        0.0f, 5.1f, 0.075f, 0.018f, 0.13f, 0.0f, 0.77f, 1.0f
    }},
    {{ // Crystal Pad
        1.0f, 0.59f, 0.0f, 0.0f,
        0.0f, 0.32f, 12.0f, 7.0f,
        0.0f, 0.31f, 24.0f, -5.0f,
        0.012f, 2320.0f, 0.16f, 0.0f, 0.045f, 0.31f,
        0.069f, 1.22f, 0.63f, 0.26f,
        0.006f, 0.51f, 0.35f, 1.2f,
        0.0f, 0.39f, 0.073f, 0.045f, 0.0f, 0.71f, 0.82f, 0.0f
    }},
    {{ // Velvet Pluck
        4.0f, 0.49f, 0.0f, -2.0f,
        1.0f, 0.35f, 12.0f, 4.0f,
        2.0f, 0.13f, 0.0f, 2.0f,
        0.007f, 520.0f, 0.38f, 0.0f, 0.16f, 0.8f,
        0.002f, 0.19f, 0.055f, 0.12f,
        0.001f, 0.113f, 0.015f, 0.095f,
        1.0f, 3.65f, 0.0f, 0.0f, 0.0f, 0.33f, 0.83f, 0.0f
    }}
}};
} // namespace jaras::audio::factory_bank
