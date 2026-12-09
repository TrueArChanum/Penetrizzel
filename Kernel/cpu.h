
// cpu.h

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

#ifndef CPU_H
#define CPU_H

#include <stdint.h>

typedef struct
{
    uint16_t limit;
    uint32_t base;
} __attribute__((packed)) IDTR;

void cpu_io_wait(void);

void cpu_cli(void);
void cpu_sti(void);
void cpu_hlt(void);
void cpu_sti_hlt(void);

void cpu_lidt(const IDTR *idtr);

uint8_t  cpu_in8(uint16_t port);
uint16_t cpu_in16(uint16_t port);
uint32_t cpu_in32(uint16_t port);

void cpu_out8(uint16_t port, uint8_t value);
void cpu_out16(uint16_t port, uint16_t value);
void cpu_out32(uint16_t port, uint32_t value);

// AVX2 stuff
uint64_t cpu_xgetbv(uint32_t index);
void cpu_xsetbv(uint32_t index, uint64_t value);

#endif
