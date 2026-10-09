本文件是 v1。现行协议是 v2，见 `docs/passthrough_protocol.md`。v1 的 PUB / BULK / DOWN / CFG / IMG 已从固件删除。

# AB5682C SPI 从机协议

RV1106 做主机，AB5682C（本仓库）做 SPI1 从机。一次 CS 拉低是一帧，帧长固定 64 字节。从机在这次事务里移出的是**上一次**准备好的回复。本帧收完后，从机组回复、装进发送缓冲，然后拉高 PHY_INT，给下一次事务用。两帧之间至少留 1 ms，并且要等 PHY_INT 变高再开下一帧。2026-10-09 起 PING / STATUS / XFER / BLK_UP 这些简单帧和块结果在 CS 上升沿中断的 SRAM 快路里就地装好回复并拉高 PHY_INT（几十微秒量级，不再等主循环）；CTRL / BLK_DN / 坏帧仍由主循环 `spi_slave_drain()` 处理，落在主循环时 PHY_INT 仍可能晚到毫秒级。

`config.h` 里 `SPI_PROTO_MODE`：

- `1`（默认）：本文的正式协议
- `0`：原来的演示。MISO 循环 `A1 B2 C3 D4`，最新一帧仍按 `n= f= l= <hex>` 发到 `watch/ab5682c/data`

主机侧编解码在 RV1106 仓库 `feat/ac658-spi` 的 `project/src/ac658_frame.*`。魔数、版本、命令号、CRC、BULK 头、PUB 布局、错误码和 STATUS 字段和本文件一致。对照的主机提交是 `cc7a203`。

## 接线

CON8 同名对接。主机 MOSI → 从机 DI（PF2），主机 MISO → 从机 DO（PF1），CLK → PF3，CS → PE3。

| 信号 | 连接器 | 网络 | 芯片 |
| --- | --- | --- | --- |
| PHY_INT | CON8 脚 5 | R31 22Ω | PB5，GPIO 输出，高有效 |
| PHY_RST | CON8 脚 6 | R32 22Ω | PA4，GPIO 输入，低有效 |

原理图 `JS01_4G_V10` 第 3 页：U6 脚 22 的网络名就是 PA4，符号上没有把这根脚接到芯片复位。`RESET_N` 是 ML307Y 的脚 15，和 CON8 不是一根线。所以 PHY_RST 按普通 GPIO 做：内部上拉，读到低就 `WDT_RST()` 软复位。2026-10-08 实测：1106 把 GPIO1_B2（Linux 42，CON8 脚 6）拉低 12.4 ms 后，调试口 `PHY_RST low` 到开机 banner 约 106 ms，不是约 2 s。这根脚要马上松开，一直拉低会反复复位。1106 上 GPIO1_B1（PHY_INT，Linux 41）和 GPIO1_B2 默认是 SDMMC0_CLK/CMD（IOMUX `0x20180028`），改成 GPIO 才能用；PHY_RST 不能配下拉，空闲保持输入。PA4 也能复用成 SPI1CLK（WS2812），当前 `UART1_EN=1` 时那条演示不会跑，正式协议把 PA4 固定成 GPIO 输入。

PHY_INT 在有待读回复，或下行队列里还有数据时为高。主机开始移出这条回复（本帧第一个时钟）后拉低；若 CS 上升时又有新回复或队列仍非空，再拉高。空闲回复（cmd=0）不拉高。

## 帧

| 字节 | 字段 |
| --- | --- |
| 0..1 | 魔数 `A5 5A` |
| 2 | 版本，只认 `1` |
| 3 | 命令 |
| 4..5 | 序号 `uint16` 大端 |
| 6..7 | 载荷长度 `uint16` 大端，`0..54` |
| 8..61 | 载荷，不够的字节填 0 |
| 62..63 | CRC16 大端 |

CRC-16/CCITT-FALSE：多项式 `0x1021`，初值 `0xFFFF`，输入输出都不反转，结果不异或。校验范围是字节 0..61（含补上的 0），CRC 自身不参与。ASCII `"123456789"` 的结果是 `0x29B1`，线上就是 `29 B1`。

CS 上升沿是帧边界。收到的字节不是 64，或者魔数 / 版本 / 长度 / CRC 不对：丢掉并计数，**不回** `0xFF`。长度和 CRC 都对才执行命令。回复放进下一次事务的发送缓冲。

中断（`spi_slave_isr`、`spi_cs_rise_isr`、`proto_rx_byte`、`proto_commit`）的基本活还是三件：读 `SPI1BUF`、把字节放进 RAM 里的双缓冲、按下标把预先装好的 `tx[]` 写入 `SPI1BUF`。这些函数在 `.com_text.isr`（片内 RAM）。2026-10-09 起 `spi_cs_rise_isr` 里多了一段 CS 上升沿快路 `proto_fast_try`：帧校验（含 CRC，表在 SRAM）、PING / STATUS / XFER / BLK_UP 的执行与回复装帧、块结果装帧（`pt_fast_finish`）都在这段 SRAM 快路里做完并拉高 PHY_INT，主机不用再等主循环毫秒级轮询。`co_tick_get`（Flash 库函数）不进快路，STATUS 的开机时长和 DMA 超时起点用主循环每轮刷新的 `pt_tick_ms` 影子。CTRL / BLK_DN / 坏帧留给主循环照原路处理；主循环 `handshake`/`baud_job` 折叠 rx 流的窗口里快路主动让路（`flow_busy`），此时同样走主循环慢路。MQTT 仍然只跑在主循环。

以前组帧函数 `proto_svc()` / `proto_finish()` 放在 Flash，中断一调用就停机：串口先打出 `ERROR ======> IRQ in Flash`，然后 `<<< Halt >>>: 8001`，看门狗复位。预先装进 `SPI1BUF` 的 `A5` 能移出来，所以主机会看到一拍 `A5` 加 63 个 `00`，随后没有 `[SPI]` 日志。`SPI_PROTO_MODE 0` 的回显能通，是因为那条中断路径被链接进了 `.com_text.isr`，没有再去取 Flash 上的指令。

没有待发回复时，发送缓冲是 cmd=0、序号 0、长度 0 的空帧，CRC 照算。

## 命令

| 值 | 名字 | 含义 |
| --- | --- | --- |
| 0 | 空 | 从机无待发数据 |
| 1 | PING | 探活 |
| 2 | STATUS | 读链路状态 |
| 3 | PUB | 发一条 MQTT |
| 4 | CFG | 配置，占位 |
| 5 | DOWN | 取一条下行 |
| 6 | BULK | 分片，拼完后按 PUB 发 |
| 7 | IMG | 半双工 DMA 收一截原始图像 |

成功回复的命令字节是 `请求 | 0x80`，序号与请求相同。PING / PUB / BULK 接受时载荷长度为 0。

错误回复命令字节是 `0xFF`（不是 `请求|0x80`），序号仍与请求相同，载荷长度 1，`data[0]` 为错误码：

| 码 | 名字 | 含义 |
| --- | --- | --- |
| 1 | BAD_CMD | 不认识的命令 |
| 2 | BAD_LEN | 长度和这条命令的布局对不上 |
| 3 | BUSY | 上一条 MQTT 还没交给模块，或分片缓冲还被占用 |
| 4 | BULK | 分片头非法、最后一片标志不对、或同一序号内容冲突 |
| 5 | TOO_BIG | 拼起来超过 2048 字节 |
| 6 | PARAM | topic 或 payload 含有 AT 命令里不能直接放的字节 |
| 7 | IMG | 收图没武装、DMA 超时、CS 提前抬高，或 DMA 完成标志在时钟开始前就置位 |

短帧、超长帧、坏魔数、坏版本、坏长度、坏 CRC 只计数，不回 `0xFF`。

## PUB 载荷

`data[0]` 是 topic 长度，后面紧跟 topic，再后面是 payload。三者都算在帧的 `len` 里面。

- `len == 0`：空 payload，topic 用默认 `watch/ab5682c/data`
- `data[0] == 0`：同样用默认 topic，payload 从 `data[1]` 开始
- `data[0] > 0`：topic 是 `data[1 .. topic_len]`，payload 是剩下的字节。`1 + topic_len` 必须小于等于 `len`，topic 最长 63 字节

发出去的 AT 命令是：

```text
AT+MQTTPUB=0,"<topic>",0,0,0,<payload_len>,"<payload>"
```

topic 和 payload 只能是可打印 ASCII（`0x20..0x7E`），并且不能含 `"` 和 `\`。否则回 PARAM，避免把 AT 行截断。这是内联 `AT+MQTTPUB`（消息最长 2048）的限制；没有改成 hex 编码，因为 hex 会把同样的 2048 预算砍半。

SPI 回复只表示从机收下了，不等于 broker 已经确认。模块没连上时先排队，连上后由原来的状态机发出，两条之间至少 300 ms。队列里同时只放一条。

主机 PUB 限速：两条之间至少 350 ms。收到 BUSY 时按约 100 ms 退避重发，作为兜底。PING 和 STATUS 不受这条限速。

## BULK

载荷前 6 字节：

| 偏移 | 字段 |
| --- | --- |
| 0 | flags，bit0 = 最后一片 |
| 1 | msg_id |
| 2..3 | index，`uint16` 大端，从 0 起 |
| 4..5 | count，`uint16` 大端 |
| 6.. | 本片数据，最多 48 字节 |

非最后一片必须是 48 字节。最后一片的 flags bit0 必须为 1，其它片必须为 0。`index` 必须小于 `count`。片可以乱序到达。同一 `index` 再来一次、内容相同，忽略；内容不同，整条消息作废并回 BULK。`msg_id` 或 `count` 中途变了，丢掉未完成的那条，从新片重新开始。

全部到齐后，把各片数据按 index 接成一条，再按上一节的 PUB 布局解析（topic 长度在整段的第一个字节）。上限 2048 字节，和 `AT+MQTTPUB` 直接带内容的上限一致。超过回 TOO_BIG。

每片被接受（还没拼完，或已经交出去发）都回 `BULK|0x80`、长度 0。拼完后的 MQTT 发送和单帧 PUB 共用同一个排队。

## STATUS 载荷

固定 16 字节：

| 偏移 | 字段 |
| --- | --- |
| 0 | 链路：0 开机，1 等 SIM，2 等注网，3 等 PDP，4 正在连 MQTT，5 MQTT 已连，6 失败 |
| 1 | MQTT 已连则为 1 |
| 2 | CSQ rssi，0..31 或 99；还没查过是 `0xFF` |
| 3 | CSQ ber；还没查过是 `0xFF` |
| 4..5 | 通过校验的帧数，`uint16` 大端，饱和在 65535 |
| 6..7 | 短帧或超长帧（主机源码成员名是 `frames_size`，读的仍是这两字节） |
| 8..9 | CRC 错 |
| 10..11 | 魔数 / 版本 / 长度错 |
| 12..13 | 分片作废、下行队列满等丢弃 |
| 14 | 下行队列里还有几条（0..2） |
| 15 | bit0：MQTT 发送排队中 |

连上之后大约每 10 秒查一次 `AT+CSQ`。信号要等第一次查完才不是 `0xFF`。

## CFG / DOWN

CFG 先占位：最多留下 16 字节，不写进模块。回复 `CFG|0x80`，两字节：`0` 表示没有应用到模块，第二字节是实际留下的长度。

DOWN：连上 MQTT 后从机订 `watch/ab5682c/down`（QoS 0）。ML307Y《MQTT 手册》V6.8.6 §3.9 的接收消息 URC 是：

```text
+MQTTURC: "publish",<connect_id>,<mid>,<topic>,<total_len>,<payload_len>,<payload>
```

`<topic>` 是引号字符串，里面的逗号不算字段分隔。`<total_len>` 是整条负载的长度，`<payload_len>` 是这一条 URC 里负载的长度，`<payload>` 是 `payload_len` 后面那个逗号之后的原始字节，按 `payload_len` 截取，逗号和引号都留在载荷里。手册示例：`+MQTTURC: "publish",0,2,"world",5,5,12345`。`conn`、`suback`、`pubnmi`、`drop` 以及其它命令标识忽略。`payload_len` 为 0 不入队。拷进队列时最多 54 字节；行比 `payload_len` 短时只拷行里剩下的字节。解析层单行 128 字节。手册注明 ML307Y 上 topic 加消息超过 512 字节会把这条 URC 分包，`payload_len` 只是这一包的长度，从机不把多包拼回去。收下后放进深度为 2 的队列，并拉高 PHY_INT。主机发 DOWN，回复在**下一次**事务里；有数据时载荷就是这段字节，没有时长度 0。

## 和主机实现的差别

对照 RV1106 仓库 `feat/ac658-spi` 提交 `cc7a203`（只读，未改那个仓库）。帧头、CRC、命令号、BULK 6 字节头与 `ac658_frame` 相同，单测用了同一组向量（`"123456789"` → `0x29B1`，PING 序号 `0x1234` 载荷 `10 20 30`，100 字节分成 48+48+4）。

- PUB 的 topic/payload 布局、`0xFF` 帧的 `data[0]` 错误码（1 BAD_CMD、2 BAD_LEN、3 BUSY、4 BULK、5 TOO_BIG、6 PARAM、7 IMG）以及 STATUS 的 16 字节顺序、宽度和大端，和主机 `ParseStatus` / `ErrorName` 一致。主机把偏移 6 的成员叫做 `frames_size`，含义仍是短帧或超长帧计数。`cc7a203` 还没有 IMG。
- 主机 `ReassembleBulk` 是整批重组：重复序号直接失败，`msg_id` 或 `count` 不一致也不会从新片重开。从机边收边拼：内容相同的重复片忽略，内容不同才失败；`msg_id` 或 `count` 变了就丢掉未完成的那条。
- 上文的主机 PUB 限速（两条至少 350 ms，BUSY 退避约 100 ms，PING/STATUS 不限）是本协议对主机的要求。`cc7a203` 仍用 `ac658_interval_ms`（默认 1000 ms，下限 1 ms）限制每一拍，BUSY 要等到下一拍才重发。

## 收图（半双工 DMA）

控制面不变：64 字节全双工，中断里逐字节收发。图像本体不走这 64 字节，也不走 MQTT。SPI1 没有 RX FIFO / 水位中断。`SPI1CON.bit4`（RXSEL）在 DMA 时只能选一边：0 发送，1 接收。所以收图时 `RXSEL=1`，MISO 上的字节作废，主机不要拿来当应答。

`SPI1DMACNT` 只有 11 位，一截最多 **2047** 字节。更长的图由主机拆开，每截重复下面的四拍。

ARM 载荷 10 字节，大端：

| 偏移 | 字段 |
| --- | --- |
| 0 | `1`（ARM） |
| 1 | id |
| 2..3 | 这一截的字节数，1..2047 |
| 4..5 | 这截原始字节的 CRC16/CCITT-FALSE |
| 6..7 | index，从 0 |
| 8..9 | count，至少 1 |

GO 载荷至少 2 字节：`2`，同一个 id。

四拍：

1. 主机发 IMG/ARM（命令 7）。这一拍移出的是上一帧的旧回复。从机在主循环里武装参数，把 `IMG|0x80` 放进发送缓冲：`data[0]=0`，`data[1]=id`，`data[2..3]=len`，并拉高 PHY_INT。控制帧时钟保持 **100 kHz**。
2. 主机等 PHY_INT，再发 IMG/GO。这一拍移出的才是 ARM 的应答。CS 抬高之后从机才切 DMA：关掉逐字节处理，`RXSEL=1`，`SPI1DMAADR` 指向片内缓冲，写 `SPI1DMACNT` 启动，再拉高 PHY_INT。
3. 主机等这根 PHY_INT，然后 CS 拉低，连续打出正好 `len` 个原始字节，再拉高 CS。不要多时钟，也不要夹 64 字节帧头。图像这一段可以试 **500 kHz～1 MHz**。1 MHz 全双工逐字节已经实测每帧少 1 字节；DMA 是为了躲开那个逐字节中断，**还没有在板上量过**。
4. 从机 DMA 完成（`SPIPND`）或 CS 提前抬高 / 500 ms 没完成。切回逐字节从机，拉高 PHY_INT。主机再发一拍 PING（或任意 64 字节控制帧）把结果移出来：成功是 `IMG|0x80`，`data[0]=0`；CRC 不对是同一条命令，`data[0]=2`。超时、没武装、或完成标志在时钟开始前就置位，回 `0xFF`，`data[0]=7`（IMG）。

字节中断和 DMA 共用 `spi_slave_isr`。`img_mode` 为 1 时中断只看 `SPIPND` 并清掉，不读 `SPI1BUF`。CS 上升若 DMA 还没完成，记失败。主循环看到 CS 曾经拉低才承认这次完成；一个时钟都没有就完成，当成启动失败退回字节模式。

从机把原始字节留在 RAM 里，直到下一次 ARM 覆盖。不发给 MQTT。

主机探测在 RV1106 仓库 `tools/ac658_spi_probe`，交叉编译产物 `/tmp/ac658_spi_probe`。它不读 PHY_INT，用 `--gap`（默认 50 ms，不要用 `-w 1000`）代替。控制帧时钟是 `-s`（默认 100000），图像段是 `--img-hz`。伪代码：

```text
spi_xfer(arm_frame)                 # 100 kHz，丢掉 MISO
wait PHY_INT
spi_xfer(go_frame) -> arm_ack       # 仍是 100 kHz，检查 cmd=0x87 且 data[0]=0
wait PHY_INT
cs_low(); spi_clock(raw, len); cs_high()   # 可换 500 kHz～1 MHz，忽略 MISO
wait PHY_INT
spi_xfer(ping_frame) -> img_result  # 回到 100 kHz
```

板上示例（先 `adb push` 到 `/tmp/ac658_spi_probe`）：

```sh
/tmp/ac658_spi_probe -s 100000 --img --len 256 --img-hz 100000 --gap 50 -n 1
```

已知风险：手册没有从机 DMA 例程。写 `SPI1DMACNT` 在从机模式下是“武装”，还是会自己产生时钟，要以示波器为准。若第三拍 MISO 不是空闲、或结果帧的 `data[0]` 一直是 7，就先退回 100 kHz 全双工，不要把控制帧也放进 DMA。相对 100 kHz 逐字节，DMA 收图时 CPU 不再每字节进中断，64 字节约 5 ms 的中断开销会收成一次完成中断；1 MHz 下一截 2047 字节约 16 ms 时钟。控制帧仍是 100 kHz 全双工，吞吐提升只发生在图像那一段。
