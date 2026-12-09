
// mouse.c

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

#include "mouse.h"

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

#include "cpu.h"
#include "framebuffer.h"
#include "USB.h"
#include "i8042.h"

#define MOUSE_SCREEN_WIDTH   FB_WIDTH
#define MOUSE_SCREEN_HEIGHT  FB_HEIGHT

#define MOUSE_CMD_SET_DEFAULTS  0xF6
#define MOUSE_CMD_ENABLE        0xF4

#define PACKET_LEFT             0x01
#define PACKET_RIGHT            0x02
#define PACKET_MIDDLE           0x04
#define PACKET_ALWAYS_ONE       0x08
#define PACKET_X_OVERFLOW       0x40
#define PACKET_Y_OVERFLOW       0x80

#define MOUSE_CURSOR_WIDTH   8
#define MOUSE_CURSOR_HEIGHT  8

#define MOUSE_MAX_X (MOUSE_SCREEN_WIDTH - MOUSE_CURSOR_WIDTH)
#define MOUSE_MAX_Y (MOUSE_SCREEN_HEIGHT - MOUSE_CURSOR_HEIGHT)

static volatile int32_t mouse_x =   MOUSE_SCREEN_WIDTH  / 2;
static volatile int32_t mouse_y =   MOUSE_SCREEN_HEIGHT / 2;

static volatile int32_t mouse_dx =  0;
static volatile int32_t mouse_dy =  0;

static volatile bool mouse_left =   false;
static volatile bool mouse_right =  false;
static volatile bool mouse_middle = false;

static volatile bool mouse_left_pressed_event =  false;
static volatile bool mouse_left_released_event = false;


// Packet assembly. packet[0] = buttons/status. packet[1] = X movement. packet[2] = Y movement.
static uint8_t mouse_packet[3];
static uint8_t mouse_packet_index = 0;

static bool mouse_use_usb = false;

#define I8042_CMD_READ_CTR    0x20
#define I8042_CMD_WRITE_CTR   0x60
#define I8042_CMD_AUX_ENABLE  0xA8
#define I8042_CMD_AUX_SEND    0xD4

#define CTR_IRQ1       0x01
#define CTR_IRQ12      0x02
#define CTR_AUXDIS     0x20
#define CTR_XLATE      0x40

#define MOUSE_F4       0xF4
#define MOUSE_F6       0xF6

static bool mouse_wait_ack(void)
{
    uint32_t timeout = 1000000u;

    while (timeout--)
    {
        uint8_t status = i8042_read_status();

        if ((status & I8042_ST_OBF) == 0)
            continue;

        uint8_t value = cpu_in8(I8042_DATA);

        /*
         * Only consume AUX-device responses here.
         *
         * If this byte did not come from AUX, it is not our ACK.
         */
        if ((status & I8042_ST_AUX) == 0)
            continue;

        if (value == 0xFA)       /* ACK */
            return true;

        if (value == 0xFE)       /* Resend */
            return false;
    }

    return false;
}

static bool mouse_controller_init(void)
{
    uint8_t config;

    /*
     * Start from a clean controller output buffer.
     *
     * This is safe here because mouse_init() runs during kernel
     * initialization, before interrupts are enabled.
     */
    i8042_flush_output();

    /*
     * Enable the AUX (mouse) interface.
     */
    if (!i8042_write_command(I8042_CMD_ENABLE_AUX))
        return false;

    /*
     * Read the 8042 controller configuration byte.
     */
    if (!i8042_write_command(I8042_CMD_READ_CONFIG))
        return false;

    if (!i8042_read(&config))
        return false;

    /*
     * Enable IRQ12 and enable the AUX clock.
     */
    config |= I8042_CFG_IRQ12;
    config &= (uint8_t)~I8042_CFG_AUX_CLOCK_DISABLE;

    /*
     * Write the modified controller configuration byte.
     */
    if (!i8042_write_command(I8042_CMD_WRITE_CONFIG))
        return false;

    if (!i8042_write_data(config))
        return false;

    /*
     * Reset the mouse to its default settings.
     *
     * F6 -> mouse
     * FA <- ACK
     */
    if (!i8042_write_aux(MOUSE_CMD_SET_DEFAULTS))
        return false;

    if (!mouse_wait_ack())
        return false;

    /*
     * Enable streaming.
     *
     * F4 -> mouse
     * FA <- ACK
     */
    if (!i8042_write_aux(MOUSE_CMD_ENABLE))
        return false;

    if (!mouse_wait_ack())
        return false;

    /*
     * From this point onward the AUX device may generate asynchronous
     * mouse packets. Do not flush the controller here.
     */
    mouse_packet_index = 0;

    return true;
}

void mouse_init(void)
{
    mouse_x = MOUSE_SCREEN_WIDTH / 2;
    mouse_y = MOUSE_SCREEN_HEIGHT / 2;

    mouse_dx = 0;
    mouse_dy = 0;

    mouse_left = false;
    mouse_right = false;
    mouse_middle = false;

    mouse_left_pressed_event = false;
    mouse_left_released_event = false;

    mouse_packet_index = 0;

    mouse_use_usb = usb_mouse_present();

    if (!mouse_use_usb)
        (void)mouse_controller_init();
}

static void mouse_process_packet(void)
{
    uint8_t status = mouse_packet[0];

    // Byte 0 must have bit 3 set. If not, packet synchronization has been lost.
    if ((status & PACKET_ALWAYS_ONE) == 0)  return;

    // Ignore overflow packets. The movement cannot be represented reliably in the packet.
    if (status & (PACKET_X_OVERFLOW | PACKET_Y_OVERFLOW))   return;

    // PS/2 X movement is a signed 8-bit value.
    int32_t dx = (int32_t)(int8_t)mouse_packet[1];

    // PS/2 Y movement is also signed 8-bit, but positive Y means
    // movement upward on the screen. Invert it for framebuffer coordinates.
    int32_t dy = -(int32_t)(int8_t)mouse_packet[2];

    mouse_dx = dx;
    mouse_dy = dy;

    // Update position.
    int32_t x = mouse_x + dx;
    int32_t y = mouse_y + dy;

    // Clamp the CURSOR ORIGIN, not the cursor's right/bottom edge.
    if (x < 0)                  x = 0;
    else if (x > MOUSE_MAX_X)   x = MOUSE_MAX_X;

    if (y < 0)                  y = 0;
    else if (y > MOUSE_MAX_Y)   y = MOUSE_MAX_Y;

    mouse_x = x;
    mouse_y = y;

    // Buttons.
    bool old_left = mouse_left;

    bool new_left   = (status & PACKET_LEFT) != 0;
    bool new_right  = (status & PACKET_RIGHT) != 0;
    bool new_middle = (status & PACKET_MIDDLE) != 0;

    mouse_left   = new_left;
    mouse_right  = new_right;
    mouse_middle = new_middle;

    // Generate one-shot button events.
    if (!old_left && new_left)  mouse_left_pressed_event = true;
    if (old_left && !new_left)  mouse_left_released_event = true;
}

static void mouse_feed_byte(uint8_t value)
{
    if (mouse_packet_index == 0)
    {
        if ((value & PACKET_ALWAYS_ONE) == 0)   return;

        mouse_packet[0] = value;
        mouse_packet_index = 1;
        return;
    }

    mouse_packet[mouse_packet_index++] = value;

    // Assuming a basic 3-byte PS/2 mouse; could be wrong?
    // byte 0 = buttons/sign/overflow
    // byte 1 = X
    // byte 2 = Y
    if (mouse_packet_index == 3)
    {
        mouse_packet_index = 0;
        mouse_process_packet();
    }
}

void irq12_handler_c(void)
{
    if (mouse_use_usb)  return;

    mouse_feed_byte(cpu_in8(I8042_DATA));
}

// Public state interface
void mouse_get_state(MouseState *state)
{
    if (state == NULL)  return;

    // IRQ12 cannot interrupt while this function is executing if interrupts are disabled by the caller.
    // For the simple single-threaded kernel this is normally sufficient.

    state->x = mouse_x;
    state->y = mouse_y;

    state->dx = mouse_dx;
    state->dy = mouse_dy;

    state->left = mouse_left;
    state->right = mouse_right;
    state->middle = mouse_middle;

    state->left_pressed = mouse_left_pressed_event;
    state->left_released = mouse_left_released_event;
}

int32_t mouse_get_x(void)
{
    return mouse_x;
}


int32_t mouse_get_y(void)
{
    return mouse_y;
}


bool mouse_left_down(void)
{
    return mouse_left;
}


bool mouse_consume_left_press(void)
{
    bool pressed = mouse_left_pressed_event;

    mouse_left_pressed_event = false;

    return pressed;
}

bool mouse_consume_left_release(void)
{
    bool released = mouse_left_released_event;

    mouse_left_released_event = false;

    return released;
}



// HID

void mouse_process_hid_report(
    const XHCI_HID_MOUSE_REPORT *report
)
{
    int32_t x;
    int32_t y;

    bool old_left;
    bool new_left;
    bool new_right;
    bool new_middle;

    if (!mouse_use_usb)  return;

    if (report == NULL)
        return;

    mouse_dx = (int32_t)report->x;
    mouse_dy = (int32_t)report->y;  // TODO TEST : y-axis correct?

    x = mouse_x + mouse_dx;
    y = mouse_y + mouse_dy;

    if (x < 0)
        x = 0;
    else if (x > MOUSE_MAX_X)
        x = MOUSE_MAX_X;

    if (y < 0)
        y = 0;
    else if (y > MOUSE_MAX_Y)
        y = MOUSE_MAX_Y;

    mouse_x = x;
    mouse_y = y;

    old_left = mouse_left;

    new_left =
    (report->buttons & PACKET_LEFT) != 0;

    new_right =
    (report->buttons & PACKET_RIGHT) != 0;

    new_middle =
    (report->buttons & PACKET_MIDDLE) != 0;

    mouse_left = new_left;
    mouse_right = new_right;
    mouse_middle = new_middle;

    if (!old_left && new_left)
        mouse_left_pressed_event = true;

    if (old_left && !new_left)
        mouse_left_released_event = true;
}

