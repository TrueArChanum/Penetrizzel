
// math_utils.c

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

#include "math_utils.h"

RNG world_rng; // 🌍 Global RNG stream for world-level randomness
unsigned int worldSeed = 0;  // 🌍 Global seed for deterministic randomness

void init_world_rng(uint32_t seed)
{
    rng_seed(&world_rng, seed);
}
