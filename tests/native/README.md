# Native code for processors nobody here has

`probe.pda` is a small C app that uses what a loader can get wrong: addresses in data, a jump
table, zero-filled memory, the C library, callbacks, and calls with many arguments.
`tests/unit/test_native_rv.c` loads its RISC-V file with the system's own loader at several
addresses and runs it in a small RV32IMAC interpreter (`tests/unit/rv32.h`), answering its pda.h calls.

`probe.riscv32.bin` is committed, so the test runs without a RISC-V compiler. After changing
`main.c`, or `pda_api.list` in a way that moves functions, make it again:

    tools/pdabuild.sh --for riscv32 --out /tmp/probe tests/native/probe.pda
    cp /tmp/probe/app.riscv32.bin tests/native/probe.riscv32.bin

With another app's file as its argument the test only starts and stops that app, which is how the
Rust SDK checks its RISC-V builds: `test_native_rv app.riscv32.bin`.
