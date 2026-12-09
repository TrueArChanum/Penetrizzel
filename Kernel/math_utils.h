
// math_utils.h

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <math.h>

#define M_PI_F 3.14159265358979323846f

#define FLOAT_COMPARISON_EPSILON 0.0001f

// 📐 to fix "-Wfloat-equal" Errors
static inline bool float_zero(float x)
{
    return fabsf(x) < FLOAT_COMPARISON_EPSILON;
}

static inline bool float_equal(float a, float b)
{
    return fabsf(a - b) < FLOAT_COMPARISON_EPSILON;
}

// 📐 Math Utilities
static inline int div_floor(int a, int b)
{
    return (a < 0) ? ((a - b + 1) / b) : (a / b);
}

// 🎲 RNG Utilities — Deterministic RNG for game units and systems

extern unsigned int worldSeed;  // 🌍 Global seed for deterministic randomness
//TODO Regenerate worldSeed on “NEW GAME” ?
//if (result == STARTER_NEW_GAME) {
//    worldSeed = rand(); // regenerate seed
//    init_world_rng(worldSeed);
//}

enum { RNG_DEFAULT_SEED = 123456789u }; // Default fallback seed; replace with worldSeed during game init

typedef struct
{

    uint32_t state;

} RNG;

extern RNG world_rng;

// 🎯 Initialize RNG with a custom seed
static inline void rng_seed(RNG *rng, uint32_t seed)
{
    rng->state = seed ? seed : RNG_DEFAULT_SEED;
}

// 🧠 Get current RNG state (for saving/debugging)
static inline uint32_t rng_get_state(const RNG *rng)
{
    return rng->state;
}

// 🔁 Set RNG state (for restoring from save or sync)
static inline void rng_set_state(RNG *rng, uint32_t state)
{
    rng->state = state ? state : RNG_DEFAULT_SEED;
}

// 🎲 Generate a 32-bit random number
static inline uint32_t rng_next(RNG *rng)
{
    uint32_t x = rng->state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    rng->state = x;
    return x;
}

// 🎯 Generate a random number in range [0, max) without modulo bias
static inline uint32_t rng_range(RNG *rng, uint32_t max)
{
    if (max == 0) return 0;
    uint32_t threshold = UINT32_MAX - (UINT32_MAX % max);
    uint32_t x;
    do {
        x = rng_next(rng);
    } while (x > threshold);
    return x % max;
}

// ⚔️ Generate a random boolean (e.g. hit/miss, crit yes/no)
static inline int rng_bool(RNG *rng)
{
    return (int)(rng_next(rng) >> 31);
}

// 🎲 Generate a float in [0, 1)
static inline float rng_float(RNG* rng)
{
    return rng_next(rng) / (float)UINT32_MAX;
}

void init_world_rng(uint32_t seed);

// 🎲 Example Usage:
// RNG rng;                                             // Personal RNG stream for unit
// rng_seed(&rng, unit_id * 1337);                      // Seed based on unit ID or spawn time
// int damage = rng_range(&rng, 10);                    // Damage roll [0–9]
// uint8_t wurf = (uint8_t)(rng_range(&rng, 20) + 1);   // d20 roll [1–20]

// 🔒 Clamp a int8 value between min and max
static inline int8_t clamp(int8_t value, int8_t min, int8_t max)
{
    if (value < min) return min;
    if (value > max) return max;
    return value;
}

// 🎯 Safe wrapper for rng_range — returns 0 if max is invalid or RNG is NULL
static inline uint32_t safe_rng_range(RNG* rng, uint32_t max)
{
    if (!rng || max == 0) return 0;
    return rng_range(rng, max);
}

static inline int int_abs(int x)
{
    return x < 0 ? -x : x;
}

