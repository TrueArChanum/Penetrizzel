
// PNOConsoleCommands.c

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

#include "PNOConsoleCommands.h"

#include <stddef.h>
#include <stdint.h>

static PNOConsoleWriteLineFn g_write_line;

#define PNO_CONSOLE_NAME_MAX  PNO_PROGRAM_NAME_MAX
#define PNO_CONSOLE_LINE_MAX  32u
#define PNO_CONSOLE_APPS_MAX  PROGRAM_MANAGER_MAX_APPLICATIONS

static void pno_console_write(const char *text)
{
    if (g_write_line != NULL && text != NULL)
        g_write_line(text);
}

static void pno_console_write_status(const char *operation, ProgramManagerStatus status)
{
    char line[96];
    size_t used = 0u;
    const char *status_text = ProgramManager_StatusString(status);

    while (operation != NULL && *operation != '\0' && used + 1u < sizeof(line))
        line[used++] = *operation++;

    if (used + 2u < sizeof(line))
    {
        line[used++] = ':';
        line[used++] = ' ';
    }

    while (status_text != NULL && *status_text != '\0' && used + 1u < sizeof(line))
        line[used++] = *status_text++;

    line[used] = '\0';
    pno_console_write(line);

    if (status == PM_ERR_LOADER)
    {
        const char *loader_text = PNO_LoaderStatusString(ProgramManager_GetLastLoaderStatus());
        char loader_line[96];
        size_t i = 0u;
        const char prefix[] = "PNO loader: ";
        size_t p;

        for (p = 0u; p < sizeof(prefix) - 1u && i + 1u < sizeof(loader_line); ++p)
            loader_line[i++] = prefix[p];
        while (loader_text != NULL && *loader_text != '\0' && i + 1u < sizeof(loader_line))
            loader_line[i++] = *loader_text++;
        loader_line[i] = '\0';
        pno_console_write(loader_line);
    }
}

static size_t pno_console_bounded_length(const char *text, size_t maximum)
{
    size_t length = 0u;

    if (text == NULL)
        return maximum + 1u;

    while (length <= maximum && text[length] != '\0')
        ++length;

    return length;
}

static bool pno_console_valid_name(const char *name)
{
    size_t length;
    size_t i;

    length = pno_console_bounded_length(name, PNO_CONSOLE_NAME_MAX);
    if (length == 0u || length > PNO_CONSOLE_NAME_MAX)
        return false;

    for (i = 0u; i < length; ++i)
    {
        unsigned char c = (unsigned char)name[i];

        if (c <= 32u || c == 127u || c == '/' || c == '\\')
            return false;
    }

    return true;
}

static void pno_console_append(char *buffer, size_t capacity, size_t *used, const char *text)
{
    if (buffer == NULL || used == NULL || capacity == 0u || text == NULL)
        return;

    while (*text != '\0' && *used + 1u < capacity)
        buffer[(*used)++] = *text++;
    buffer[*used] = '\0';
}

static void pno_console_append_u32(char *buffer, size_t capacity, size_t *used, uint32_t value)
{
    char digits[10];
    size_t count = 0u;

    do
    {
        digits[count++] = (char)('0' + (value % 10u));
        value /= 10u;
    } while (value != 0u && count < sizeof(digits));

    while (count != 0u && *used + 1u < capacity)
        buffer[(*used)++] = digits[--count];
    buffer[*used] = '\0';
}

static void pno_console_append_u64(char *buffer, size_t capacity, size_t *used, uint64_t value)
{
    char digits[20];
    size_t count = 0u;

    do
    {
        digits[count++] = (char)('0' + (uint32_t)(value % 10u));
        value /= 10u;
    } while (value != 0u && count < sizeof(digits));

    while (count != 0u && *used + 1u < capacity)
        buffer[(*used)++] = digits[--count];
    buffer[*used] = '\0';
}

static void pno_console_usage(const char *usage)
{
    pno_console_write(usage);
}

void PNOConsoleCommands_Init(PNOConsoleWriteLineFn write_line)
{
    g_write_line = write_line;
}

void PNOConsoleCommand_APPS(int argc, char **argv)
{
    uint32_t count;
    uint32_t i;
    ProgramManagerApplicationInfo info;

    (void)argv;

    if (argc != 1)
    {
        pno_console_usage("Usage: APPS");
        return;
    }

    count = ProgramManager_GetDiscoveredCount();
    if (count == 0u)
    {
        pno_console_write("No discovered PNO applications.\n Use RESCAN after mounting FAS.");
        return;
    }

    for (i = 0u; i < count && i < PNO_CONSOLE_APPS_MAX; ++i)
    {
        char line[112];
        size_t used = 0u;

        if (!ProgramManager_GetApplicationInfo(i, &info))
            continue;

        line[0] = '\0';
        pno_console_append_u32(line, sizeof(line), &used, i);
        pno_console_append(line, sizeof(line), &used, ": ");
        pno_console_append(line, sizeof(line), &used, info.name);
        pno_console_append(line, sizeof(line), &used, " ( ");
        pno_console_append_u64(line, sizeof(line), &used, info.size_bytes);
        pno_console_append(line, sizeof(line), &used, " bytes)");
        pno_console_append(line, sizeof(line), &used, info.loaded ? " [loaded]" : " [not loaded]");
        if (info.active)
            pno_console_append(line, sizeof(line), &used, " [active]");
        pno_console_write(line);
    }

    {
        char summary[64];
        size_t used = 0u;
        summary[0] = '\0';
        pno_console_append(summary, sizeof(summary), &used, "Discovered: ");
        pno_console_append_u32(summary, sizeof(summary), &used, count);
        pno_console_append(summary, sizeof(summary), &used, ", loaded: ");
        pno_console_append_u32(summary, sizeof(summary), &used, ProgramManager_GetLoadedCount());
        pno_console_write(summary);
    }
}

void PNOConsoleCommand_RESCAN(int argc, char **argv)
{
    ProgramManagerStatus status;

    (void)argv;

    if (argc != 1)
    {
        pno_console_usage("Usage: RESCAN");
        return;
    }

    status = ProgramManager_Discover();
    pno_console_write_status("RESCAN", status);
    if (status == PM_OK)
    {
        char line[64];
        size_t used = 0u;
        line[0] = '\0';
        pno_console_append(line, sizeof(line), &used, "Discovered applications: ");
        pno_console_append_u32(line, sizeof(line), &used, ProgramManager_GetDiscoveredCount());
        pno_console_write(line);
    }
}

static bool pno_console_normalize_name(
    const char *input,
    char *output,
    size_t output_capacity)
{
    size_t length;
    size_t i;
    bool has_extension = false;

    if (input == NULL || output == NULL)
        return false;

    length = pno_console_bounded_length(input, PNO_CONSOLE_NAME_MAX);

    if (length == 0u || length > PNO_CONSOLE_NAME_MAX)
        return false;

    if (!pno_console_valid_name(input))
        return false;

    if (length >= 4u)
    {
        const char *ext = &input[length - 4u];

        has_extension =
            ext[0] == '.' &&
            (ext[1] == 'p' || ext[1] == 'P') &&
            (ext[2] == 'n' || ext[2] == 'N') &&
            (ext[3] == 'o' || ext[3] == 'O');
    }

    if (!has_extension)
    {
        if (length + 4u >= output_capacity)
            return false;
    }
    else if (length >= output_capacity)
    {
        return false;
    }

    for (i = 0u; i < length; ++i)
        output[i] = input[i];

    if (!has_extension)
    {
        output[length++] = '.';
        output[length++] = 'p';
        output[length++] = 'n';
        output[length++] = 'o';
    }

    output[length] = '\0';

    return true;
}

void PNOConsoleCommand_RUN(int argc, char **argv)
{
    ProgramManagerStatus status;
    char normalized_name[PNO_CONSOLE_NAME_MAX + 5u];

    if (argc != 2)
    {
        pno_console_usage("Usage: RUN <name>");
        return;
    }

    if (!pno_console_normalize_name(
        argv[1],
        normalized_name,
        sizeof(normalized_name)))
    {
        pno_console_write("RUN: invalid application name");
        return;
    }

    if (ProgramManager_IsLoaded(normalized_name))
        status = ProgramManager_Activate(normalized_name);
    else
        status = ProgramManager_Load(normalized_name, true);

    pno_console_write_status("RUN", status);
}

void PNOConsoleCommand_KILL(int argc, char **argv)
{
    ProgramManagerStatus status;
    char normalized_name[PNO_CONSOLE_NAME_MAX + 5u];

    if (argc != 2)
    {
        pno_console_usage("Usage: KILL <name>");
        return;
    }

    if (!pno_console_normalize_name(
        argv[1],
        normalized_name,
        sizeof(normalized_name)))
    {
        pno_console_write("KILL: invalid application name");
        return;
    }

    if (!ProgramManager_IsLoaded(normalized_name))
    {
        pno_console_write_status("KILL", PM_ERR_NOT_LOADED);
        return;
    }

    status = ProgramManager_Unload(normalized_name);
    pno_console_write_status("KILL", status);
}
