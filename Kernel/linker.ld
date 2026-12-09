/* linker.ld */
ENTRY(_start)

PHDRS
{
    text PT_LOAD FLAGS(5);   /* R + X */
    data PT_LOAD FLAGS(6);   /* R + W */
}

SECTIONS
{
    . = 0x00100000;

    .text :
    {
        __text_start = .;

        KEEP(*(.text._start))
        *(.text*)

        __text_end = .;
    } :text

    .rodata :
    {
        __rodata_start = .;

        *(.rodata*)

        __rodata_end = .;
    } :text

    .data :
    {
        __data_start = .;

        *(.data*)

        __data_end = .;
    } :data

    .bss :
    {
        __bss_start = .;

        *(COMMON)
        *(.bss*)

        __bss_end = .;
    } :data

    __kernel_start = ADDR(.text);

    kernel_end = .;

    ASSERT(kernel_end <= 0x400000,
           "ERROR: kernel overlaps ROM area (4 MiB limit)")
}
/*END*/
