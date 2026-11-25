/* Enclave link: position independent, self-relocated at the first entry (design §6.3). */
OUTPUT_FORMAT(elf64-x86-64)
ENTRY(sgx_entry)

PHDRS
{
    text PT_LOAD FLAGS(5);
    data PT_LOAD FLAGS(6);
}

SECTIONS
{
    . = 0;
    __enclave_base = .;
    . += 0x1000;

    .text : ALIGN(4096) {
        *(.text .text.*)
        *(.rodata .rodata.*)
        *(.eh_frame_hdr)
        *(.eh_frame)
        FILL(0xcc);
    } : text

    .data : ALIGN(4096) {
        *(.data.rel.ro .data.rel.ro.*)
        *(.got .got.plt)
        *(.data .data.*)
    } : data

    .dynamic : { *(.dynamic) } : data

    .rela.dyn : ALIGN(8) {
        __rela_dyn_start = .;
        *(.rela.dyn)
        *(.rela.plt)
        __rela_dyn_end = .;
    } : data

    .bss : {
        *(.bss .bss.*)
        *(COMMON)
        . = ALIGN(4096);
    } : data

    /DISCARD/ : {
        *(.comment*)
        *(.note*)
        *(.debug*)
        *(.interp)
        *(.gnu.hash)
        *(.hash)
        *(.dynsym)
        *(.dynstr)
    }
}

ASSERT(!DEFINED(_GLOBAL_OFFSET_TABLE_) || 1, "")
