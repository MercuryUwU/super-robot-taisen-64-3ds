// english.bin, linked into the program (its folder is on the include path).
    .section .rodata
    .balign 4
    .global srw64_english_data
    .global srw64_english_data_end
srw64_english_data:
    .incbin "english.bin"
srw64_english_data_end:
    .byte 0
#if defined(__linux__) && defined(__ELF__)
    .section .note.GNU-stack,"",%progbits
#endif
