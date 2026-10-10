# v2 ARMGO 工作基线

本文件记录 `feat/passthrough-v2` 的当前工作基线：tag 指哪一版 658、板上怎么认、1106 探针用哪组参数。帧格式见 [passthrough_protocol.md](passthrough_protocol.md)。探针在 RV1106 仓库，不在本仓。

## tag

Gitee `sadyjx/rv1106_ac658` 的附注 tag `v2-armgo-67k` 指向 658 提交 `cad77e95c7587882d2ab70136de2ed45901f4717`（2026-10-09 19:45，查表 CRC，BLK_UP 增加 ARMGO）。这是当前工作基线。tag 停在这一提交上。

tag 名和附注里的「67 KB/s」没有实测记录。保存下来的探针输出里没有 67.3 KB/s，也没有 66000–69999 B/s。

## 实测

2026-10-09 20:45，从机是 `cad77e95`（同一次开机约 20:06 起来；`f383d835` 在 22:54 才提交）。探针是 1106 仓库 `c3849b7fd199081ec04e43dae2fb32a6b2f74b0e`，ARMGO，`--len 2044 -n 200 --gap 1`，并带 `--wait-int`。控制帧 100 kHz，突发 1 MHz。结果 200/200，`rate=61571 B/s`（墙钟 6.640 s，约 33.2 ms/块），FLUSH 成功，`miso_magic=0`。这一版探针在每次传输前仍有固定 `Pace`（名义 1 ms）。

2026-10-10 在干净的 `cad77e95` 上复测。推荐组合是 1106 探针 `8c2cc9a02b9f5eb73c3ffdf36ae7d81f15271ebb`，参数 `--wait-int --xfer-delay-ms 1`，ARMGO，200×2044。吞吐约 50 KB/s。五轮的首轮都是 199/200：第 0 块 OFFSET，随后 fallback，`miso_magic=0`，速率 50032–50155 B/s。每轮软复位后再跑都是 200/200，`miso_magic=0`，速率 50783–50846 B/s。复测期间 658 没有重启，也没有 Halt。

## 不加 `--xfer-delay-ms 1` 时 FLUSH 会 `miso_magic`

`cad77e95` 的 XFER 回复在主循环 `on_xfer` 里装，FLUSH/CTRL 回复在主循环 `on_ctrl` 里装，然后才由 `proto_load` / `proto_arm_int` 拉高 PHY_INT。调用链是 `pt_poll` → `spi_slave_drain` → `proto_on_frame` → `pt_on_frame`。

1106 探针从 `a3185b9160d5fd1480cd2c939514e70f1a043f0d` 起，`--wait-int` 且没有 `--xfer-delay-ms` 时 `XferPaceMs` 返回 0，`SpiDev::Pace` 不再在两次传输之间睡眠。`Driver::ResetStream` 里的 `SleepMs(2)` 还在，这段不等 PHY_INT。FLUSH 那一拍时钟出来的 MISO 仍是上一拍留下的 0，探针报 `miso_magic`。`Driver::Xfer` 的重发是连续两次 `Transmit`，pace 为 0 时两帧贴在一起，重试到上限后块测试为 0/200。

`--xfer-delay-ms 1` 把传输前的间隔设回 1 ms。名义 1 ms 的 `clock_nanosleep` 在这块板上大约是 7 ms，足够主循环把 XFER 回复装好。`--v2-status` 在去掉 Pace 之后仍能通：读状态在两拍之间另有 `SleepMs(1)`，而且不对第一拍 MISO 查 magic。

## 用 COM3 认版本

不要用 STATUS 的 `fw_build`（回复偏移 37，4 字节）区分 `cad77e95` 和 `f383d835`。`PT_FW_BUILD` 写在编译 `port_pt.o` 的命令行里。只换了 git HEAD、这个源文件的时间戳没变时，增量 make 不会重编它，后一版固件的 STATUS 仍报 `0xCAD77E95`。

看 COM3 开机 SRAM 行的 `remain`。`sram total` 都是 `0x10600`。

| 固件 | remain | 同一行横幅 |
| --- | --- | --- |
| `cad77e95`（本基线） | `0x4984` | `used = 0xBC7C`，`comm` 大小 `0x3600`，`bss` 大小 `0x867C` |
| `f383d835` | `0x373C` | `used = 0xCEC4`，`comm` 大小 `0x4600`，`bss` 大小 `0x88C4` |

## `f383d835` 与基线的差异

`f383d835cbbe259fbc21e95e70f9cd977f7d304e`（2026-10-09 22:54）不是 tag `v2-armgo-67k`，也不是 20:45 那次 61571 B/s 的从机。它在 CS 上升沿中断里加了 SRAM 快路，简单帧不等主循环：

- `port_spi_slave.c` 的 `proto_fast_try` 在 `spi_cs_rise_isr` 收满一帧后于 SRAM 里校验 magic 和 CRC。PING 直接回复。STATUS / XFER / BLK_UP 交给 `port_pt.c` 的 `pt_fast_frame`（`fast_status`、`fast_xfer`、`fast_blk_up`），经 `spi_fs_reply` 装进 MISO 并拉高 PHY_INT。
- 块结束时 `pt_fast_finish` 可以在中断里装结果并拉高 PHY_INT。`flow_busy` 期间不消费 `dma_exit`，仍由主循环 `finish_dma` 接手。
- CTRL / FLUSH 仍走主循环 `on_ctrl`。ARMGO 成功时仍然不装回复，由 `dma_kick` 拉高 PHY_INT，表示可以发突发。

协议正文里「2026-10-09 起」的 CS 上升沿快路指的是这一提交。工作基线仍是 tag 上的 `cad77e95`。
