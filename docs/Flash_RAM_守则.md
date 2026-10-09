# Flash / RAM 守则（AB5682C）

本工程的程序放在片外 Flash 上，CPU 用 XIP 执行：取指要先把指令所在的 cache line 从 Flash 填进缓存。ROM 里有一道检查（符号 `isr_cache` / `dump_err_cache_str`，字符串不在 `app.bin` 里）。踩中之后串口先打 `ERROR ======> ...`，然后 `halt(0x8001)`，看门狗复位。

两条都会得到 `ERRNO: 1` 和 `<<< Halt >>>: 8001`：

| 打印 | 含义 |
| --- | --- |
| `IRQ in Flash: ... <flash PC> <sram RA>` | 中断服务里去执行 Flash 上的指令 |
| `GIE-DIS in Flash: 1 <其他> <flash PC>` | 全局中断已经关掉（`PICCONCLR = BIT(0)`），又去 Flash 取下一条指令 |

`0x10000000` 起是 Flash。`0x16a00` 起的 `.comm`（`.com_text*` / `.com_rodata*` / `.srodata*`）在 SRAM。`0x84000` 附近是片内 ROM（`memcpy`、`__riscv_save_*`、`printf` 用的 `my_printf`）。ROM 可以在关中断或中断里调用。Flash 不行。

cache line 按 128 字节对齐理解：函数入口把当前这一行填进缓存时中断还开着，关中断之后要跨到下一行（地址低 7 位变成 `0x00`）才会 Halt。所以「关中断的那条指令没立刻死」不能说明这段是安全的。

## 两次踩坑

1. **mode1 中断里组帧**（2026-10-06）。`spi_slave_isr` 在 `.com_text.isr`，但它调用的 `proto_svc` / `proto_finish` 在 Flash。串口：`IRQ in Flash: 0 1 - 100147fa 147f8`，接着 `<<< Halt >>>: 8001`。主机只能看到预先塞进 `SPI1BUF` 的 `A5` 和一串 `00`。修法是中断只收发字节，组帧改到主循环。见 `docs/spi_protocol.md`。

2. **下行入队**（2026-10-07）。`spi_slave_down_push` 在 Flash `.text`（当时入口 `0x10014b8c`）。它执行 `GLOBAL_INT_DISABLE()`（`0x10014b9a` 写 `PICCONCLR`）之后还在 Flash 里跑，`memcpy` 本身在 ROM `0x84044`，返回后下一条 Flash 行是 `0x10014c00`（`down_w &= 1`）。连续两次向 `watch/ab5682c/down` 发布都得到 `GIE-DIS in Flash: 1 24200 10014c00`。`[LINE] MQTTURC` 已经打完，说明死在行回调里的入队，不是死在 `printf`。

3. **开机装空帧**（2026-10-07，v2 `e6f7ad1`）。`crit_tx_install` 在 `.com_text.spi` 里关中断，再调同在 SRAM 的 `proto_arm_int`。`tx_cmd == 0` 时 `proto_arm_int` 调用 Flash 上的 `pt_want_int`（`port_pt.c`，入口 `0x100136ea`）。串口在打出 `spi` / `uart1` 之后是 `GIE-DIS in Flash: 1 24228 100136e8`。`0x100136e8` 不是指令起点，它落在前一个函数 `xfer_flags` 的返回指令 `jalr x0,414(tp)`（`0x100136e6`）后半；取指地址按 4 字节对齐，覆盖了 `pt_want_int` 的第一条。`0x24228` 在 `mem_heap`（`0x21ec4`，10368 字节）里面，和上次的 `0x24200` 一样是寄存器现场，不是代码。当时的检查只扫 Flash 函数里的 `PICCONCLR`，以及 ISR 的 `R_RISCV_CALL`，没有顺着「SRAM 里已经关中断」再往下看被调函数。

## 规则

1. **中断入口，以及它直接或间接调用的每个函数，必须在 SRAM 或 ROM。** 入口包括 `.com_text.isr` 里的函数，以及 `sys_irq_init` / `extab_user_isr_set` / `bsp_uart_init` 注册的回调。UART1 的接收回调要放在 `.com_text.uart`（`bsp_uart.h` 写了这条）。
2. **`GLOBAL_INT_DISABLE()` 到 `GLOBAL_INT_RESTORE()` 之间执行的每条指令必须在 SRAM 或 ROM。** 关中断的那个函数自己就要放在 `.com_text` / `.com_text.isr` / `.com_text.spi`。在 Flash 函数里关中断、再调用一个 SRAM 函数，只要 SRAM 函数返回时中断仍是关的，返回到 Flash 的下一条指令照样 Halt。SRAM 函数必须在返回前 `GLOBAL_INT_RESTORE()`。
3. **关中断区间尽量短。** 能在开中断时做完的拷贝、解析、`printf`、`co_tick_get` 不要放进临界区。临界区只留对共享变量和 SFR 的那几下写。
4. **中断和临界区里用到的常量、查表、字符串也不能从 Flash 取。** 普通 `const` / 字符串进 `.rodata`，链接脚本把 `*(.rodata*)` 放在 Flash。要进 SRAM 就标 `AT(.com_rodata.xxx)` 或 `AT(.srodata)`。`.comm` 收集的是 `*(.com_text*)`、`*(.com_rodata*)`、`*(.srodata*)`，另外还有 `bsp_halt.o` / `debug.o` / `gui.o` 等少数 `.rodata`。`AT(.text.xxx)` 和普通 `.rodata` 都在 Flash。
5. **库函数先看落点再调用。** `memcpy` / `memset` / `memcmp` 在 ROM `0x84000` 附近，临界区里可以调用。`printf` / `my_printf` 也在这块 ROM，但它慢，而且格式串如果在 Flash，取格式串本身有风险；中断和临界区里不要 `printf`。`__riscv_save_*` / `__riscv_restore_*` 是编译器插在 ROM 里的现场保存，可以有。
6. **Flash 擦写。** 本仓库 port 不直接擦写程序 Flash。SDK 的 `os_spiflash_program` / `spiflash_program` 在擦写时，取指缓存不能再去读同一片 Flash。`bsp_uart.h` 要求 UART 接收回调放在 `.com_text.uart`，就是为了擦写期间中断还能跑。擦写路径沿用 SDK 已放进 SRAM/ROM 的函数，不要在 port 里新写一段跑在 `.text` 里的擦除循环。
7. **多语句宏调用必须加花括号。** `WDT_RST()` / `WDT_RST_DELAY()` 在 `macro.h` 里是两条语句，没有用 `do { } while (0)` 包住。写成 `if (cond) WDT_RST();` 时，只有第一条赋值进 `if`，后面的 `while (1)` 永远执行。2026-10-09 因此开机后主循环不再打心跳，也不重启。调用这类宏时，`if` / `else` / `for` / `while` 的体一律写成 `{ WDT_RST(); }`。不要改 SDK 的 `macro.h`。

`GLOBAL_INT_DISABLE()` 的定义在 `platform/header/global.h`：保存 `PICCON` 的 bit0，再 `PICCONCLR = BIT(0)`。`PICCONCLR` 的地址是 `0x530`。

## 自查

链接之后运行（`make` 打包 `app.dcf` 之前会自动跑，也可以单独 `make check`）：

```sh
python3 tools/check_flash_ram.py \
  --elf sdk/app/projects/AB5682C_240/Output/bin/app.rv32 \
  --map sdk/app/projects/AB5682C_240/Output/bin/map.txt \
  --objdir sdk/app/projects/AB5682C_240/Output/obj \
  --src sdk/app/projects/AB5682C_240
```

脚本做三件事：

- 从 `.com_text.isr` 以及上述三个注册点出发，顺着 `.o` 里的 `R_RISCV_CALL` 往下走。调用目标地址 `>= 0x10000000` 且调用链从 `projects/AB5682C_240/` 出发，就失败。
- 在 Flash 上的函数机器码里找对 `0x530` 的 `sw`（即 `PICCONCLR`）。函数属于 `port/` 或 `main.o` 就失败。`functions/`（含关机流程）和 SDK 库只打印 `WARN`，不让 `make` 失败。
- 在全部函数（含 SRAM）里，从写 `PICCONCLR` 走到恢复 `PICCON` 之前的调用，再跟着这些被调函数往下走（它们进来时中断仍是关的，直到它们自己恢复）。恢复既认 `sw rs, 0x540(x0)`，也认先把 `0x540` 放进寄存器再 `sw rs, 0(该寄存器)`（`crit_tx_install` 就是把地址放在 `s2`）。调用目标 `>= 0x10000000` 且关中断的函数属于 `port/` 或 `main.o` 就失败。ROM（`memcpy`、`__riscv_save_*`）和 SRAM 放行。SDK 里同样的调用只 `WARN`。

手查一个地址：在 `Output/bin/map.txt` 里搜这个 PC。落在 `.text` / `.bcom_text` 就是 Flash，落在 `.com_text` 就是 SRAM。

SRAM 余量用启动日志那行，或脚本打印的同一公式：`remain = __sram_size - __comm_size - __bss_size`（`bsp_sys.c` 的 `print_comm_info`）。
