
// GOP_MTRR.h

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

#ifndef GOP_MTRR_H
#define GOP_MTRR_H

#include <stdint.h>
#include <stdbool.h>

typedef enum
{
    GOP_MTRR_STATUS_OK = 0,
    GOP_MTRR_STATUS_UNSUPPORTED,
    GOP_MTRR_STATUS_NO_PHYS_BITS,
    GOP_MTRR_STATUS_INVALID_RANGE,
    GOP_MTRR_STATUS_MTRR_DISABLED,
    GOP_MTRR_STATUS_OVERLAP,
    GOP_MTRR_STATUS_NO_SLOTS,
    GOP_MTRR_STATUS_TOO_MANY_RANGES,
    GOP_MTRR_STATUS_VERIFY_FAILED,

    GOP_MTRR_STATUS_ALREADY_UC,
    GOP_MTRR_STATUS_ALREADY_WC
} GOP_MTRR_STATUS;

GOP_MTRR_STATUS gop_mtrr_get_status(void);

bool gop_mtrr_init(uint64_t framebuffer_address, uint64_t framebuffer_size);
bool gop_mtrr_is_enabled(void);
bool gop_mtrr_restore(void);

#endif

