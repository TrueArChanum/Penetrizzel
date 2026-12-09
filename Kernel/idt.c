
// idt.c

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

#include "idt.h"
#include "cpu.h"

#include <stdint.h>
#include <stddef.h>

/*
 * NOTE: Two GDT configurations handled by "kernel_gdt.asm":
 * UEFI: 0x00 Null, 0x08 64-bit Code, 0x10 32-bit Code, 0x18 32-bit Data
 * BIOS: 0x00 Null, 0x08 32-bit Code, 0x10 32-bit Data
 */

#define IDT_ENTRIES          256
#define IDT_FLAG_INTERRUPT   0x8E

#define CODE_SELECTOR        0x08 // BIOS only
//#define CODE_SELECTOR          0x10 // UEFI only
//#define DATA_SELECTOR          0x18 // UEFI only; used in irq.asm, not here...

extern void default_interrupt(void);

/*
 * Legacy PIC IRQ handlers
 *
 * IRQ0  -> vector 0x20
 * IRQ1  -> vector 0x21
 * ...
 * IRQ15 -> vector 0x2F
 */

extern void irq0(void);
extern void irq1(void);
extern void irq2(void);
extern void irq3(void);
extern void irq4(void);
extern void irq5(void);
extern void irq6(void);
extern void irq7(void);
extern void irq8(void);
extern void irq9(void);
extern void irq10(void);
extern void irq11(void);
extern void irq12(void);
extern void irq13(void);
extern void irq14(void);
extern void irq15(void);

// Exceptions
extern void isr0(void);
extern void isr1(void);
extern void isr2(void);
extern void isr3(void);
extern void isr4(void);
extern void isr5(void);
extern void isr6(void);
extern void isr7(void);
extern void isr8(void);
extern void isr9(void);
extern void isr10(void);
extern void isr11(void);
extern void isr12(void);
extern void isr13(void);
extern void isr14(void);
extern void isr15(void);
extern void isr16(void);
extern void isr17(void);
extern void isr18(void);
extern void isr19(void);
extern void isr20(void);
extern void isr21(void);
extern void isr22(void);
extern void isr23(void);
extern void isr24(void);
extern void isr25(void);
extern void isr26(void);
extern void isr27(void);
extern void isr28(void);
extern void isr29(void);
extern void isr30(void);
extern void isr31(void);

static IDTEntry g_idt[IDT_ENTRIES];

static void idt_set_gate(
    uint32_t vector,
    void (*handler)(void)
)
{
    uintptr_t addr = (uintptr_t)handler;


    g_idt[vector].offset_low = (uint16_t)(addr & 0xFFFF);


    g_idt[vector].selector = CODE_SELECTOR;


    g_idt[vector].zero = 0;


    g_idt[vector].flags = IDT_FLAG_INTERRUPT;


    g_idt[vector].offset_high = (uint16_t)((addr >> 16) & 0xFFFF);
}

// Initialize Interrupt Descriptor Table
void init_idt(void)
{


    //Fill every vector with a safe handler.
    //This prevents a completely empty IDT.

    for(uint32_t i = 0;
        i < IDT_ENTRIES;
    i++)
        {
            idt_set_gate(
                i,
                default_interrupt
            );
        }

        idt_set_gate(0, isr0);
        idt_set_gate(1, isr1);
        idt_set_gate(2, isr2);
        idt_set_gate(3, isr3);
        idt_set_gate(4, isr4);
        idt_set_gate(5, isr5);
        idt_set_gate(6, isr6);
        idt_set_gate(7, isr7);
        idt_set_gate(8, isr8);
        idt_set_gate(9, isr9);
        idt_set_gate(10, isr10);
        idt_set_gate(11, isr11);
        idt_set_gate(12, isr12);
        idt_set_gate(13, isr13);
        idt_set_gate(14, isr14);
        idt_set_gate(15, isr15);
        idt_set_gate(16, isr16);
        idt_set_gate(17, isr17);
        idt_set_gate(18, isr18);
        idt_set_gate(19, isr19);
        idt_set_gate(20, isr20);
        idt_set_gate(21, isr21);
        idt_set_gate(22, isr22);
        idt_set_gate(23, isr23);
        idt_set_gate(24, isr24);
        idt_set_gate(25, isr25);
        idt_set_gate(26, isr26);
        idt_set_gate(27, isr27);
        idt_set_gate(28, isr28);
        idt_set_gate(29, isr29);
        idt_set_gate(30, isr30);
        idt_set_gate(31, isr31);

        /*
         * Legacy PIC IRQ mapping
         *
         * Master PIC:
         *
         * IRQ0 -> 0x20
         * IRQ1 -> 0x21
         * ...
         * IRQ7 -> 0x27
         */

        idt_set_gate(0x20, irq0);
        idt_set_gate(0x21, irq1);
        idt_set_gate(0x22, irq2);
        idt_set_gate(0x23, irq3);
        idt_set_gate(0x24, irq4);
        idt_set_gate(0x25, irq5);
        idt_set_gate(0x26, irq6);
        idt_set_gate(0x27, irq7);

        /*
         * Slave PIC:
         *
         * IRQ8  -> 0x28
         * IRQ9  -> 0x29
         * ...
         * IRQ15 -> 0x2F
         */

        idt_set_gate(0x28, irq8);
        idt_set_gate(0x29, irq9);
        idt_set_gate(0x2A, irq10);
        idt_set_gate(0x2B, irq11);
        idt_set_gate(0x2C, irq12);
        idt_set_gate(0x2D, irq13);
        idt_set_gate(0x2E, irq14);
        idt_set_gate(0x2F, irq15);

        /*
         * Load IDT
         */

        IDTR idtr;

        idtr.limit = sizeof(g_idt) - 1;

        idtr.base = (uintptr_t)g_idt;

        cpu_lidt(&idtr);
}
