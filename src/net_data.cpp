// Puts the file nets/net.bin into the program's read-only data, under the name netData (see nnue.h).
#ifdef _WIN32
#define READ_ONLY_DATA ".section .rdata, \"dr\"\n"
#else
#define READ_ONLY_DATA ".section .rodata\n"
#endif

asm(READ_ONLY_DATA
    ".balign 64\n"  // the AVX2 code relies on this
    ".globl netData\n"
    "netData:\n"
    ".incbin \"" NET_FILE "\"\n"
    ".if . - netData != 197440\n"
    ".error \"nets/net.bin must have exactly 197440 bytes\"\n"
    ".endif\n"
    ".text\n");
