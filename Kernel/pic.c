
// pic.c

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

#include "pic.h"
#include "cpu.h"


#define PIC1_COMMAND   0x20
#define PIC1_DATA      0x21

#define PIC2_COMMAND   0xA0
#define PIC2_DATA      0xA1

#define PIC_EOI        0x20

/*
 * Send End Of Interrupt.
 *
 * IRQ0-IRQ7:
 *      acknowledge master PIC only
 *
 * IRQ8-IRQ15:
 *      acknowledge slave first,
 *      then master
 */

void pic_send_eoi(uint32_t irq)
{
    if (irq >= 8)
    {
        cpu_out8(
            PIC2_COMMAND,
            PIC_EOI
        );
    }


    cpu_out8(
        PIC1_COMMAND,
        PIC_EOI
    );
}

/*
 * Remap legacy PIC:
 *
 * Master:
 *      IRQ0 -> 0x20
 *      IRQ1 -> 0x21
 *      ...
 *
 * Slave:
 *      IRQ8  -> 0x28
 *      IRQ15 -> 0x2F
 *
 */

void init_pic(void)
{
    /*
     * Start initialization sequence
     */

    cpu_out8(PIC1_COMMAND, 0x11);
    cpu_io_wait();

    cpu_out8(PIC2_COMMAND, 0x11);
    cpu_io_wait();

    /*
     * Vector offsets
     */

    cpu_out8(PIC1_DATA, 0x20);
    cpu_io_wait();

    cpu_out8(PIC2_DATA, 0x28);
    cpu_io_wait();

    /*
     * Wiring:
     *
     * IRQ2 is the cascade line.
     */

    cpu_out8(PIC1_DATA, 0x04);
    cpu_io_wait();

    cpu_out8(PIC2_DATA, 0x02);
    cpu_io_wait();

    /*
     * 8086 mode
     */

    cpu_out8(PIC1_DATA, 0x01);
    cpu_io_wait();

    cpu_out8(PIC2_DATA, 0x01);
    cpu_io_wait();

    /*
     * Enable:
     *
     * Master:
     *      IRQ0 = PIT
     *      IRQ1 = keyboard
     *      IRQ2 = PIC cascade
     *
     * Slave:
     *      IRQ12 = PS/2 mouse
     */

    cpu_out8(PIC1_DATA, 0xF8);
    cpu_io_wait();

    /*
     * Slave IRQ mask:
     *
     * IRQ8  disabled
     * IRQ9  disabled
     * IRQ10 disabled
     * IRQ11 disabled
     * IRQ12 ENABLED
     * IRQ13 disabled
     * IRQ14 disabled
     * IRQ15 disabled
     *
     * Binary:
     *
     * 11101111
     *     ^
     *     IRQ12
     */

    cpu_out8(PIC2_DATA, 0xEF);
    cpu_io_wait();

}
