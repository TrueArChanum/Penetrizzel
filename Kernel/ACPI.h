
// ACPI.h

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

#ifndef ACPI_H
#define ACPI_H

#include <stdbool.h>
#include <stdint.h>

bool acpi_init(void);
bool acpi_init_from_rsdp(uint64_t rsdp_address);

bool acpi_poweroff(void);

void shutdown(void);
void reboot(void);

#endif
