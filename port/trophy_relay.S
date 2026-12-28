/* the helper program of ps5_trophies.c, built from trophy_relay.c by build.sh */
    .section .rodata,"a",@progbits
    .globl trophy_relay, trophy_relay_end
    .balign 16
trophy_relay:
    .incbin "trophy_relay.elf"
trophy_relay_end:
    .section .note.GNU-stack,"",@progbits
