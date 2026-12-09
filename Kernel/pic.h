
// pic.h

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

#ifndef PIC_H
#define PIC_H

#include <stdint.h>

void init_pic(void);

void pic_send_eoi(uint32_t irq);

#endif
