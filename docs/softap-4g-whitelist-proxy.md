# SoftAP → 4G 白名单代传（658 侧）

基线是 `4g-support` 的当前 tip（`master` 是它的祖先，不含这条线上的 SPI↔UART 字节管，不用作本功能起点）。本文件只定范围和分工。连接数、抢 UART、缓冲上限都还没数，下面写「待定」的地方不要在固件里先填一个数。

## 范围

主机 SoftAP 上的客户端，把白名单域名的 TCP/HTTPS 流量交给 658：SPI → 本固件 → UART1 → ML307Y。模组侧用**非透传** MIP 多 `connect_id`（`MIPOPEN` / `MIPSEND` / `MIPRD` / `MIPCLOSE`）做字节管道。TLS 在客户端和远端之间，658 和模组都不终结。

658 继续做一条可靠的 SPI↔UART 字节管。不按 `connect_id` 分流，不解析业务 AT。量产已有的 MQTT（`connect_id=0`）和 HTTP AT 仍由主机经这条字节管下发。

## 不含

- 不在 658 上做白名单、DNS、HTTP 或 TLS 终结。
- 不在 658 上发 `MIP*` / `MQTT*` / HTTP AT。开机波特率握手（`AT`、`AT+IPR`）和主机 CTRL `SET_BAUD` 除外，这是现有路径。
- 不把模组切进数据透传。透传会独占 UART，和 MQTT、HTTP、多 `connect_id` 不能同时用。固件里没有 `+++`、`ATO`、`MIPMODE`。
- 不改寄存器，不新造 AT 指令。
- 不改 RV1106B 主工程。主机侧的 SoftAP、白名单和 MIP 编排不在本仓。

## 与主机分工

主机：

- SoftAP 客户端接入、域名白名单、把 TCP/HTTPS 字节搬进 MIP 多连接。
- 编排 `MIPOPEN` / `MIPSEND` / `MIPRD` / `MIPCLOSE`，以及已有的 MQTT `connect_id=0` 和 HTTP AT。
- 这些会话共用**一条** UART 字节流。谁先写、应答和 URC 怎么拆，由主机串行化。658 看不到连接号。
- 代传默认不走模组数据透传。`MODEM_READY` 之前不要往字节管里塞业务 AT：握手会把下行环读走用来认 `OK`。

658：

- 一条上行（主机 → 模组，`XFER` / `BLK_UP`）和一条下行（模组 → 主机，`XFER` / `BLK_DN`），任意二进制。
- 握手完成后不再解析内容。环满丢掉新字节并计数，不覆盖还没确认的数据。
- 多连接压力如果把环或 UART 排干打满，只在已有字节管上小改调度。参数未定之前不改数字。

## 只读梳理（对照当前 `port_pt.c` / `spi_proto.h`）

协议说明 `docs/passthrough_protocol.md` §10 仍写下行环 2 KB、块长 2047。那些句子落后于代码。代传以本节的源码数字为准，本轮不改那份协议文档。

### 已具备

- **单字节管，不是模组透传。** `SPI_PROTO_MODE=1`。`app_loop()` 里旧的 MQTT 发布被 `#if !SPI_PROTO_MODE` 关掉。`mqtt_client.c` 已不在树里。握手和 `SET_BAUD` 只在字节流里认连续的 `OK`（`pull_ok()`），完成后 `modem_state=3`，不再解析 AT。
- **旧的手工 AT 表还在，默认不跑。** `uart1_link_test()` 里有 `AT+MIPCALL=1,1` 和 MQTT 连接步骤。`main()` 走的是 `app_loop()`，不进这个死循环。`config.h` 里 `UART1_EN=1` 的注释仍写「死在 `uart1_at_test()`」，和 `main.c` 不符。
- **上行环 16 KB。** `PT_TX_CAP=16384`，放显示 RAM `.pt.txring`。`BLK_UP` 先 DMA 进 SRAM 中转 `PT_TX_BOUNCE=2048`，CRC 通过才入环，允许跨尾。UART1 没有 TX DMA，主循环 `uart_tx()` 写 `UART1DATA`。有控制帧等着时每轮最多 `PT_UART_BUDGET=256` 字节，否则排空整环，空闲等待最多 `PT_UART_IDLE_MS=8`。`modem_state!=3` 不把主机数据写入 UART。
- **下行环物理 32 KB，可用 32767。** `PT_RX_SIZE=32768`，`PT_RX_CAP=32767`（流偏移用 `int16_t` 距离，差满 32768 会判反）。放 `.pt.rxring`。满则丢新字节，`rx_drop` 加一，置 `RX_OVF`。
- **BLK 上下行。** `BLK_UP` 半双工 DMA 收。`BLK_DN` 在 CS 上升沿的 SRAM 快路里做完，避免主循环被 UART 拖住。`dn_bounce=4224`，注释写明要装下一整包 `MIPRD`（4096 正文加帧头）。`SPI_BLK_MAX=4223`。`spi_blk_dn_dma_len` 把长度收成 32 的倍数，4224 的中转允许一次 DMA 到 4192。抄环和 CRC 按 `PT_UART_SLICE=16` 字节一片，片间 `spi_uart_drain_slices()`（`PT_UART_DRAIN_MAX=2`）。DMA 武装脉冲里另有最多 4 片的 FIFO 排干（`dma_kick_drain_uart`）。
- **UART1 接收。** 向量 14 普通 IRQ，不升成第二条 FIQ。`RX_BCNT>0` 才读 `DATA`，读完再清挂起。`PT_UART1_RX_POLL` 默认 0：就绪后主循环不再排空，只留 IRQ、以及 SPI FIQ 里的分片排干。握手阶段主循环再读最多 4 字节。
- **FLUSH 会话号是主机进程会话，不是 MIP `connect_id`。** 相同非 0 会话号的重发不第二次清空。清环会丢掉还在 UART 环里的字节。
- **诊断不改数据路径。** CTRL sub 8（BLK_DN 环）、sub 9（溢出/UART 分相）、sub 10（XFER/BLK_DN 流水）。
- **默认波特率 460800。** `UART1_IPR_TARGET`。921600 只在 460800 确认失败（`UART1_IPR_ALT`）或主机 CTRL `SET_BAUD` 时使用。

### 可能要改

- 多路 `MIPRD` 同时灌下行时，单环加 `uart_tx` 的 256 字节预算可能不够。要改也只动已有环或这段调度，且要等下面的待定项有数。本轮不改。
- 主机若把 MQTT URC、HTTP 应答和多条 MIP 应答串在同一条流里，658 不会拆。固件侧将来若要限速，落点是 `uart_tx()` 的预算，不是新的 AT 状态机。
- `docs/passthrough_protocol.md` 的缓冲章节与代码不一致。代传设计不要引用那里的 2 KB / 2047。
- `main.c`、`config.h`、`port_uart1.h` 里还有「上云状态机 / `mqtt_client`」的旧注释。本轮不扫这些注释。

### 未知

- 连接数预算：待定。MQTT 占 `connect_id=0` 之后 MIP 还能开几路、HTTP 占不占一条，固件里没有这个数。
- 与 MQTT/HTTP 抢 UART 时的固件侧策略：待定。现在是单 FIFO，谁先进入上行环谁先出 UART；下行同样是一条流。
- 缓冲上限：待定。物理上显示 RAM 约 60 KB，上下行环已占 16+32 KB；`dn_bounce` 4224 在 `.bss`（主栈余量），不能再无界加大。业务上允许多大并发未定。
- 模组非透传下单次 `MIPSEND` / `MIPRD` 的长度，以及 URC 会不会插在命令应答中间：待查手册。658 不解析，也不在本文件里写指令格式。
- RTS/CTS 是否接到 658：`docs/passthrough_protocol.md` §10.3 记为未确认。未确认前不开硬件流控。
- `PT_UART_DRAIN_MAX`、BLK_DN 与 XFER 的优先级要不要在多连接下调整：待板上数据。
- 一次长 UART 应答拆成多次 `BLK_DN` 时，ARM 抄环到 `finish_dma` 提交之间不允许 XFER 再把这段发走；提交点锁在抄环时的偏移。抄环在 FIQ 里按字节排 UART，下行 DMA 期间主循环也排 FIFO。避免缝上丢字节后把 `\r\nOK\r\n` / `+MIPURC` 挤进上一帧声明长度。

## 本分支占位

`port_pt.h` 的 `PT_SOFTAP_PROXY` 默认 0。置 1 仍走同一条字节管：不发 AT，不分配 `connect_id`，不改 UART 寄存器。它只表示「代传配套挂在现有管道上」，避免以后在固件里再开一套透传状态机。`uart_tx()` 旁有对应 TODO，参数未定，不改预算。

## 未做

- 不改 AT 表，不改寄存器。下行跨块连续性见上一节，其余数据路径不动。
- 不做多会话队列，不在固件里实现 MIP。
- 主机 SoftAP / 白名单 / MIP 编排不在本仓。
- 未改 `docs/passthrough_protocol.md` 里过时的环大小。
