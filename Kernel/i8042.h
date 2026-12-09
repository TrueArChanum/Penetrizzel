
// i8042.h

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

#ifndef I8042_H
#define I8042_H

#include <stdbool.h>
#include <stdint.h>

/*
 * Standard 8042 ports.
 */
#define I8042_DATA       0x60
#define I8042_STATUS     0x64
#define I8042_COMMAND    0x64

/*
 * Status bits.
 */
#define I8042_ST_OBF     0x01u   /* Output buffer full */
#define I8042_ST_IBF     0x02u   /* Input buffer full */
#define I8042_ST_AUX     0x20u   /* Output byte came from auxiliary device */
#define I8042_ST_XLATE   0x40u   /* Translation enabled */

/*
 * Controller commands.
 */
#define I8042_CMD_READ_CONFIG       0x20u
#define I8042_CMD_WRITE_CONFIG      0x60u

#define I8042_CMD_DISABLE_KBD      0xADu
#define I8042_CMD_ENABLE_KBD       0xAEu

#define I8042_CMD_DISABLE_AUX      0xA7u
#define I8042_CMD_ENABLE_AUX       0xA8u

#define I8042_CMD_WRITE_AUX        0xD4u

/*
 * Controller configuration bits.
 */
#define I8042_CFG_IRQ1             0x01u
#define I8042_CFG_IRQ12            0x02u
#define I8042_CFG_AUX_CLOCK_DISABLE 0x20u
#define I8042_CFG_TRANSLATION      0x40u
#define I8042_CFG_KBD_CLOCK_DISABLE 0x10u

/*
 * Basic controller operations.
 */
bool i8042_init(void);

bool i8042_wait_input_empty(void);
bool i8042_wait_output_full(void);

bool i8042_read(uint8_t *value);
bool i8042_write_data(uint8_t value);
bool i8042_write_command(uint8_t command);

uint8_t i8042_read_status(void);

/*
 * Drain everything currently waiting in the controller output buffer.
 *
 * This intentionally consumes bytes.
 */
void i8042_flush_output(void);

/*
 * Disable legacy PS/2 keyboard interface.
 */
bool i8042_disable_legacy_keyboard(void);

/*
 * Disable legacy PS/2 mouse / AUX interface.
 */
bool i8042_disable_legacy_mouse(void);

/*
 * Send a byte to the auxiliary PS/2 device.
 */
bool i8042_write_aux(uint8_t value);

#endif
