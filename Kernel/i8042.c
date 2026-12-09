
// i8042.c

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

#include "i8042.h"

#include "cpu.h"
#include <stddef.h>

#define I8042_TIMEOUT 1000000u


uint8_t i8042_read_status(void)
{
    return cpu_in8(I8042_STATUS);
}


bool i8042_wait_input_empty(void)
{
    uint32_t timeout = I8042_TIMEOUT;

    while (timeout--)
    {
        if ((cpu_in8(I8042_STATUS) & I8042_ST_IBF) == 0)
            return true;
    }

    return false;
}


bool i8042_wait_output_full(void)
{
    uint32_t timeout = I8042_TIMEOUT;

    while (timeout--)
    {
        if (cpu_in8(I8042_STATUS) & I8042_ST_OBF)
            return true;
    }

    return false;
}


bool i8042_write_command(uint8_t command)
{
    if (!i8042_wait_input_empty())
        return false;

    cpu_out8(I8042_COMMAND, command);

    return true;
}


bool i8042_write_data(uint8_t value)
{
    if (!i8042_wait_input_empty())
        return false;

    cpu_out8(I8042_DATA, value);

    return true;
}


bool i8042_read(uint8_t *value)
{
    if (value == NULL)
        return false;

    if (!i8042_wait_output_full())
        return false;

    *value = cpu_in8(I8042_DATA);

    return true;
}


void i8042_flush_output(void)
{
    uint32_t timeout = I8042_TIMEOUT;

    while (timeout--)
    {
        if ((cpu_in8(I8042_STATUS) & I8042_ST_OBF) == 0)
            return;

        (void)cpu_in8(I8042_DATA);
    }
}


bool i8042_init(void)
{
    /*
     * At this stage we are only making sure the controller's
     * command/data interface is usable.
     *
     * We intentionally do not initialize a PS/2 keyboard or mouse
     * here. The keyboard/mouse drivers decide whether PS/2 is used.
     */
    i8042_flush_output();

    return true;
}


bool i8042_disable_legacy_keyboard(void)
{
    uint8_t config;

    /*
     * Stop the keyboard interface first.
     */
    if (!i8042_write_command(I8042_CMD_DISABLE_KBD))
        return false;

    /*
     * Read controller configuration byte.
     */
    if (!i8042_write_command(I8042_CMD_READ_CONFIG))
        return false;

    if (!i8042_read(&config))
        return false;

    /*
     * Disable IRQ1.
     *
     * Also disable the keyboard clock.
     */
    config &= (uint8_t)~I8042_CFG_IRQ1;
    config |= I8042_CFG_KBD_CLOCK_DISABLE;

    if (!i8042_write_command(I8042_CMD_WRITE_CONFIG))
        return false;

    if (!i8042_write_data(config))
        return false;

    //kprintf(" Disable legacy KBD\n");

    return true;
}


bool i8042_disable_legacy_mouse(void)
{
    uint8_t config;

    /*
     * Stop the AUX interface.
     */
    if (!i8042_write_command(I8042_CMD_DISABLE_AUX))
        return false;

    /*
     * Read controller configuration byte.
     */
    if (!i8042_write_command(I8042_CMD_READ_CONFIG))
        return false;

    if (!i8042_read(&config))
        return false;

    /*
     * Disable IRQ12 and the AUX clock.
     */
    config &= (uint8_t)~I8042_CFG_IRQ12;
    config |= I8042_CFG_AUX_CLOCK_DISABLE;

    if (!i8042_write_command(I8042_CMD_WRITE_CONFIG))
        return false;

    if (!i8042_write_data(config))
        return false;

    //kprintf(" Disable legacy mouse\n");

    return true;
}

bool i8042_write_aux(uint8_t value)
{
    if (!i8042_write_command(I8042_CMD_WRITE_AUX))
        return false;

    return i8042_write_data(value);
}
