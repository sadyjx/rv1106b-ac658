# v1 MQTT 网关用过的 AT 指令

来源是标签 `v1-mqtt-gateway`（`2d00a86`）。正式主循环是 `main.c` 的 `app_loop()`：先 `mqtt_client_init()`，再 `uart1_init(115200)`，之后每轮 `uart1_rx_pump()` 和 `mqtt_task()`。`uart1_at_test()` / `uart1_link_test()` 是要换掉 `app_loop()` 才会跑的手工死循环，参数和正式状态机不是同一套，文末单独列出，1106 不要拿那张表当连接流程。

UART1：TX=PB7，RX=PB6。命令一律以单个 `\r` 结束，不要发 `\r\n`（`port_uart1.h`）。模块回显实测是关的；解析层也不剥回显，回显行对不上下面的类型就会当成未知行丢掉。

密码不在本文出现。连接串里的密码宏是 `MQTT_PASSWD`（`mqtt_client.h`），下文写成 `<MQTT_PASSWD>`，由 1106 自己的配置提供。

v2 透传之后，658 不再跑这台状态机，也不再解析 AT。下面除第 2 节的开机波特率握手外，都要由 1106 自己做。

---

## 1. 正式状态机

状态枚举在 `mqtt_client.c` 的 `mqtt_state_t`。命令、超时、次数在 `mqtt_steps[]`。判读在 `mqtt_line_handle()`（只改标志，不发命令）。发送、超时、重试、跳转在 `mqtt_task()`。

重试间隔就是该步的 `timeout_ms`：到点立刻重发，没有额外间隔。`send_max` 含第一次。收到 `+CME ERROR` / `+CMS ERROR` 只把 `err_seen` 置上，**不立刻失败**，仍然等到超时再重发；次数用尽后失败原因会带上“见过 ERROR”。普通 `ERROR` 在状态机里不当成功，也不单设重试。

失败进入 `MS_FAIL` 后 `mqtt_task()` 直接返回，不再重试，要复位才重新开始（`mqtt_fail()`）。

| 状态 | 日志名 | `link` 值（`mqtt_link_status()`） |
| --- | --- | --- |
| `MS_BOOT` | BOOT | 0 |
| `MS_SIM` | SIM | 1 |
| `MS_REG` | REG | 2 |
| `MS_PDP` | PDP | 3 |
| `MS_MQTTCONN` | MQTT_CONN | 4 |
| `MS_MQTTCHECK` | MQTT_CHECK | 4 |
| `MS_READY` | READY | 5，且 `mqtt_up=1` |
| `MS_FAIL` | FAIL | 6 |

### 1.1 BOOT：等模组认 AT

- 指令：`AT\r`。来源：`mqtt_steps[MS_BOOT]`。
- 发送时机：上电后先空等 `MQTT_BOOT_WAIT_MS`（4000 ms），这期间 UART1 保持 115200，不发任何 AT（`mqtt_task()` 开头）。等完调用 `at_parser_reset()` 和 `uart1_rx_flush()`，再发第一包 `AT`。
- 前置：无。
- 成功：行类型 `AT_LINE_OK`（整行就是 `OK`），或 `AT_LINE_MATREADY`（行首 `+MATREADY`）。两者都把 `mqtt_st.got` 置上，`mqtt_line_handle()`。
- 失败：超时内两者都没出现。`+CME ERROR` / `+CMS ERROR` 只记 `err_seen`。
- 超时：2000 ms。次数：5（含第一次）。间隔：2000 ms。
- 5 次都失败，且还没试过高速口（`boot_fast==0`）：**不进入 FAIL**。本地 UART 改到 `UART1_IPR_TARGET`（921600），`sent_cnt` 清零，再按同样的 2000 ms × 5 发 `AT`。见第 2 节。
- 921600 上 5 次仍失败：本地波特率改回 115200，然后 `mqtt_fail()`，停在 `MS_FAIL`。
- 成功之后、进入 SIM 之前：若 `UART1_IPR_SWITCH_EN` 为 1（标签上就是 1），先走完第 2 节的 `AT+IPR`，再 `mqtt_advance()` 到 `MS_SIM`。

### 1.2 SIM：等 SIM

- 指令：`AT+CPIN?\r`。来源：`mqtt_steps[MS_SIM]`。
- 前置：BOOT 已成功，且波特率切换已结束。
- 成功：行类型 `AT_LINE_CPIN`（行首 `+CPIN:`），且行内含子串 `READY`（`line_has()`）。不要求整行等于 `+CPIN: READY`。
- 收到 `+CPIN:` 但不是 READY：`resp_seen=1`，`got` 仍为假，继续等到超时再重发。
- 超时：1000 ms。次数：3。间隔：1000 ms。
- 次数用尽：`mqtt_fail()` → `MS_FAIL`。日志里若见过 CME/CMS，失败原因会写明。

### 1.3 REG：等注网

- 指令：`AT+CEREG?\r`。来源：`mqtt_steps[MS_REG]`。
- 前置：SIM 成功。
- 成功：行类型 `AT_LINE_CEREG`（行首 `+CEREG:`），且**第一个逗号后面**去掉空格的字符是 `1` 或 `5`（`cereg_ok()`）。`1` 是已注册，`5` 是漫游。注释写明“正在搜索”也算有回应，要接着查，所以次数很多。
- 收到 `+CEREG:` 但 stat 不是 1/5：`resp_seen=1`，超时后重发。重发日志在 `resp_seen` 为真时**不**附加 `module never replied`。
- 超时：2000 ms。次数：30。间隔：2000 ms。最多约 60 s。
- 次数用尽：`MS_FAIL`。

### 1.4 PDP：激活拨号

- 指令：`AT+MIPCALL=1,1\r`。两个 `1` 都是字面量，代码没有再配 APN。来源：`mqtt_steps[MS_PDP]`。
- 前置：注网成功。v1 不发 `AT+CGDCONT` 就能连上，这条指令没有编进 `mqtt_steps[]`。`port_uart1.h` 只在手工测试的注释里说：若看不到带 IP 的 `+MIPCALL`，多半要先 `AT+CGDCONT=1,"IP","<运营商APN>"`。1106 建议只在配置了 APN 时才发 `AT+CGDCONT`，没有 APN 就和 v1 一样直接 `AT+MIPCALL=1,1`。
- 成功：行类型 `AT_LINE_MIPCALL`（行首 `+MIPCALL:`），且行内有 `"`，引号后第一个字符是 `0`–`9`（`mipcall_ok()`）。注释期望形态是 `+MIPCALL: 1,1,"10.x.x.x"`。代码不校验第一个 `1`，也不解析 IP。
- 超时：10000 ms。次数：3。间隔：10000 ms。
- 次数用尽：`MS_FAIL`。没天线时注释提到可能看到 `+CME ERROR: 100`，仍然要等满超时和次数。

### 1.5 MQTTCONN：连接 broker

- 指令（`mqtt_client.h` 的 `MQTT_CMD_CONN`，结尾一个 `\r`）：

```
AT+MQTTCONN=0,"139.196.196.93",31193,"afasfasd123","hc08797","<MQTT_PASSWD>"\r
```

- 参数（都在 `mqtt_client.h`，端口用两层 `MQTT_TOSTR` 拼进字符串）：

| 字段 | 代码里的值 | 含义（手册 §3.2） |
| --- | --- | --- |
| connect_id | `0` | 客户端序号，范围 0~5 |
| host | `139.196.196.93`（`MQTT_HOST`） | broker 地址 |
| port | `31193`（`MQTT_PORT`） | 省略时手册默认 1883，这里显式写出 |
| clientID | `afasfasd123`（`MQTT_CLIENT_ID`） | 终端 ID |
| user | `hc08797`（`MQTT_USER`） | 用户名 |
| passwd | `<MQTT_PASSWD>`（`MQTT_PASSWD`） | 由 1106 配置提供，不要写进仓库 |

- 固件**没有**发 `AT+MQTTCFG`。因此保活和会话类型用模组默认值，不是固件写死的。手册《MQTT 用户手册》V6.8.6（`ac658/data/src/` 里的 zip，文件名 `MQTT用户手册_V6.8.6.pdf`）§2 的实际键名是：
  - `AT+MQTTCFG="keepalive",<connect_id>[,<keepalive_time>]`。`<keepalive_time>` 默认 **120 秒**（0 或 60~65535）。
  - `AT+MQTTCFG="clean",<connect_id>[,<clean_session>]`。`<clean_session>` 默认 **0**（恢复旧会话；1 才是新会话）。
  - 这两条都只能在该 `connect_id` 的 MQTT 连接**创建前**配置。连接已经存在时再写会 `+CME ERROR`。
  - 协议版本注释写当前只支持 MQTT 3.1.1。QoS 不在这条连接命令里，发布和订阅各自带，见第 3 节和第 1.7 节，都是 0。
- 发送时机：PDP 成功后发，只发一次。
- 前置：PDP 成功。同一个 `connect_id` 重复连接，手册写会返回错误，所以这里 `send_max=1`。
- 成功判定**不是** `OK`。`OK` 只表示命令被接受。成功是之后的 `+MQTTURC:`，由 `conn_urc()` 处理：
  - 不检查引号里是不是 `"conn"`，只找**最后一个逗号**后面的字段。
  - 该字段必须是**单个数字**（后面不能再跟数字，所以 `10`、`255` 直接忽略）。
  - 数字是 `0`：`got=1`，进入下一步。
  - 数字是 `5`：`reject=1`，`mqtt_task()` 立刻 `mqtt_fail()`，文案是 `server rejected (conn state 5)`，提示查协议版本 / client id / 用户名 / 密码，并写明这不是信号问题。**不再重试。**
  - 其它单个数字：`resp_seen=1`，既不成功也不拒绝，一直等到超时。
- 超时：20000 ms。次数：1。没有重发。注释说模组自己会重连（他们把 conn 状态 1 理解成“正在重连”），固件再发一次只会搅乱日志。
- 次数用尽（也就是这一次超时）：`MS_FAIL`。
- 和手册编号不一致，1106 不要照抄固件对 `5` 的解释。手册 §3.9 的 `<conn_state>` 是：

| 值 | 手册含义 |
| --- | --- |
| 0 | 连接成功 |
| 1 | 正在重连 |
| 2 | 用户主动断开 |
| 3 | 服务器拒绝（协议版本、标识符、用户名或密码错误） |
| 4 | 服务器断开 |
| 5 | Ping 超时 |
| 6 | 网络异常 |
| 7~254 | 保留 |
| 255 | 未知错误 |

`port_uart1.h` 的手工测试注释把 5 写成“服务器拒绝”、把 4 或 6 写成“网络异常 / ping 超时”，和手册 §3.9 不一致，也和 `conn_urc()` 只特殊处理 0 和 5 不完全一样。1106 应按手册 §3.9 判，拒绝（3）不要重试同一组账号，1/5/6 可以按业务决定是否重连。

### 1.6 MQTTCHECK：复核

- 指令：`AT+MQTTSTATE=0\r`。`0` 是 connect_id。来源：`mqtt_steps[MS_MQTTCHECK]`。
- 前置：上一拍已经把 conn 判成成功。
- 成功：行类型 `AT_LINE_MQTT`（行首 `+MQTT`，但不是 `+MQTTURC:`），且当前步是 `MS_MQTTCHECK`，并且 `mqttstate_ok()` 为真：冒号后去掉空格是字符 `2`，后面不再跟数字。
- 这套编号和 conn 不是一套。代码注释和手册 §3.7 一致：`1` 正在连接或重连，`2` 连接成功，`3` 连接断开。
- `OK` 不算这一步成功。
- 超时：2000 ms。次数：5。间隔：2000 ms。注释写“10 秒内查不到连接成功就停”。5×2000 ms 就是 10 s。
- 次数用尽：`MS_FAIL`。成功则进入 `MS_READY`。

### 1.7 READY 之后：订阅、发布、CSQ

进入 `MS_READY` 后 `mqtt_task()` 只调 `mqtt_pub_step()`，不再回到前面的状态。

**订阅（只发一次）**

- 指令：`AT+MQTTSUB=0,"watch/ab5682c/down",0\r`
- 来源：`mqtt_pub_step()`，宏 `MQTT_DOWN_TOPIC`。connect_id=`0`，QoS=`0`。
- 时机：`mqtt_sub_sent==0`，且没有待发 PUB、也没有在等 `+MQTTPUB:`。
- 发出去就把 `mqtt_sub_sent` 置 1，并 `return`。**不等** `+MQTTSUB:`，也**不看** `+MQTTURC: "suback"`。失败不会重订。
- 手册 §3.3：命令接受时先 `+MQTTSUB: <connect_id>,<mid>` 再 `OK`；订阅结果另报 `+MQTTURC: "suback",...`，超时则 `+MQTTURC: "timeout",...`。v1 这些都忽略。

**CSQ 轮询**

- 指令：`AT+CSQ\r`。来源：`mqtt_pub_step()`，周期 `MQTT_CSQ_MS` = 10000 ms。
- 时机：订阅标志已置上，没有待发 PUB，没有在等发布回执，且距 `mqtt_csq_at` 已满 10 s。订阅刚发出的那一轮会把 `mqtt_csq_at` 设成当前时刻，所以第一次 CSQ 在订阅约 10 s 之后。
- 不看是否回了 `OK`，没有单独的超时和重试。下一轮 10 s 到了再发。
- 解析：任意时刻的 `AT_LINE_CSQ`（行首 `+CSQ:`）都进 `mqtt_csq_parse()`。冒号后是 rssi，逗号后是 ber，都按十进制读，大于 255 饱和到 255。还没解析过时两者是 `0xFF`（`mqtt_link_status()`）。代码不把 99 特殊处理；99 表示无信号是 `port_uart1.h` 注释和指令表注释里的说明。

**断线**

- `MS_READY` 之后如果再来 `+MQTTURC: "conn",...`，`mqtt_line_handle()` 把它交给 `mqtt_down_capture()`。那条只认 `"publish"`，conn 被丢掉。
- 没有从 READY 退回 MQTTCONN 的路径，也不会把 `mqtt_sub_sent` 清零，所以模组自己重连成功后，固件**不会**再订一次下行主题。
- 固件不发 `AT+MQTTDISC`。

---

## 2. 开机波特率握手（v2 仍由 658 做，1106 不要做）

v1 实现在 `mqtt_client.c` 的 `ipr_switch_busy()` / `ipr_local_baud()`，开关是 `config.h` 的 `UART1_IPR_SWITCH_EN=1`，目标 `UART1_IPR_TARGET=921600`，上电默认 `UART1_BAUD_DEFAULT=115200`。`IPR_WAIT_MS=1000`。每子步只等这一次，没有 `send_max`。切本地波特率时 `uart1_set_baud()`、`at_parser_reset()`、`uart1_rx_flush()`，再 `delay_ms(20)`。

顺序：

1. 上电空等 4000 ms，UART 保持 115200（第 1.1 节）。
2. 115200 发 `AT\r`，规则见第 1.1 节。
3. 115200 上收到 `OK` 或 `+MATREADY` 之后，发 `AT+IPR=921600\r`（`ipr_st` 0→1）。
4. 1000 ms 内收到 `OK`：本地改到 921600，再发 `AT\r` 确认（`ipr_st` 2）。确认也是 1000 ms 内的 `OK`。确认成功才进入 SIM。
5. `AT+IPR=921600` 得到 `ERROR` / `+CME ERROR` / `+CMS ERROR`，或 1000 ms 无 `OK`：放弃升速，本地保持 115200，**仍然进入 SIM**（`ipr_st=5`）。
6. 已升到 921600 但确认 `AT` 失败：再发 `AT+IPR=115200\r`，本地改回 115200，再发 `AT\r` 确认。确认失败则打日志“模组可能仍停在 921600”，然后照样进入 SIM。
7. 第 1 步的 `AT` 在 115200 上 5 次都没有 `OK`：不发 `AT+IPR`，只把**本地** UART 改成 921600，再按 2000 ms × 5 发 `AT`。这是为了 MCU 复位后模组还停在上次的 921600（IPR 不掉电保存）。这一路一旦 `AT` 成功，仍会走进上面的 `AT+IPR=921600`（此时本地已经是 921600）。921600 上 5 次仍失败：本地改回 115200，状态机 FAIL。

行回调里，`ipr_st` 为 1~4 时，`OK` 置 `ipr_ok`，`ERROR` / CME / CMS 置 `ipr_err`，行内含 `+IPR:` 也会把该行打出来，但不单独当成功。

**v2（`port_pt.c` 的 `handshake()`）仍由 658 做这一步，1106 默认不要再发 `AT+IPR`。** 默认目标是 `UART1_IPR_TARGET=460800`，不是 921600。选定理由：`e95f56fe` 上 460800、SPI 4 MHz 透传，64KB×3 与 256KB 的 md5 匹配、`rx_drop=0`，`kbps_read` 为 25.87～31.06（≥20 KiB/s）；同文件在 921600 上 md5 不匹配。上电等 4000 ms；115200 发 `AT`；看到 `OK` 后发 `AT+IPR=460800`，OK 后再把本地 UART 切到 460800 并确认。115200 超时则先探 460800，再探 921600（模组可能停在旧速率），探到后仍再拉回 460800。460800 确认失败才退到 `UART1_IPR_ALT=921600`。显式切回 921600：CTRL sub 2 `SET_BAUD`，或主机 `AC658_UART_BAUD=921600` / `--uart-baud 921600`。v2 只在字节流里认连续的 `O``K`。握手完成后 658 不再解析 AT。

---

## 3. 运行中的 PUB

正式协议（`SPI_PROTO_MODE`）走 `mqtt_raw_send()`，不是下面手工测试那种 hex 载荷。

- 指令格式（qos 来自 `MQTT_PUB_QOS`，标签上是 0）：

```
AT+MQTTPUB=0,"<topic>",<qos>,0,0,<payload_len>,"<payload>"\r
```

- 五个尾部参数对上手册 §3.5：`qos`、`retain=0`（服务器不保留）、`dup=0`（新消息）、`msg_len`、可选的 `message`。v1 总是把 message 放进同一条 AT，不走省略 message 后的数据模式。1106 走数据模式时，提示符规则见下面「数据模式提示符」。
- 上行主题默认 `watch/ab5682c/data`（`MQTT_TOPIC`，也是 `SPI_DEFAULT_TOPIC`）。主机 PUB 帧可以自带主题，最长 `SPI_TOPIC_MAX`（63）字节，更长则 `mqtt_pub_message()` 拒绝。
- 发送时机（`mqtt_pub_step()`）：`mqtt_raw.pending` 为真，且距上一次 `mqtt_pub.sent_at` 已满 `MQTT_PUB_MIN_MS`（**300 ms**）。订阅那一拍会先占用一轮并刷新 `sent_at`。两条 PUB 之间至少 300 ms。
- 排队语义：`mqtt_pub_message()` 在 `pending` 仍为 1 时返回 0，调用方不能覆盖。SPI 侧因此是“上一条没发走就拒绝”，不是无界队列。非协议演示路径（`!SPI_PROTO_MODE` 的 `mqtt_pub_frame()`）才是“只留最新一帧”。
- 长度上限：
  - 非 bulk：`len > SPI_PAYLOAD_MAX`（54）直接拒绝。
  - bulk：`len > SPI_BULK_MAX`（2048）拒绝。2048 和手册对 ML307Y“命令里直接带数据”的上限一致（§3.5 注 19：ML307Y 直接输入 0~2048 字节）。
  - 前缀用 96 字节栈缓冲拼 `AT+MQTTPUB=0,"主题",0,0,0,长度,"`。主题 63 字节时前缀大约 90 字节，刚好放得下；拼不下就丢弃这条并打 `PUB raw prefix failed`，**不重发**。
- 字符限制（`spi_proto.c` 的 `pub_byte_ok()`，经 `port_spi_slave.c` 的 `spi_pub_parse()` 在调用 `mqtt_pub_message()` 之前执行）：每个主题字节和载荷字节都必须是可打印 ASCII `0x20..0x7E`，且不能是 `"` 或 `\`。否则 SPI 回 PARAM，不会发 AT。这样是为了避免把内联 AT 行截断。`mqtt_raw_send()` 本身不再检查，它原样把字节夹在引号里。
- 期望响应：`mqtt_line_handle()` 在 `MS_READY` 看到 `AT_LINE_MQTT` 且行内有 `+MQTTPUB:` 时调用 `mqtt_pub_ack()`。取**第一个逗号后**的十进制数为 `mid`。`waiting_ack` 清掉，下一轮打 `[MQTT] PUB n=... acked, mid=...`。
- 手册 §3.5 的同步响应是 `+MQTTPUB: <connect_id>,<mid>,<length>` 然后 `OK`。QoS 0 没有后续 `puback` URC。v1 只认 `+MQTTPUB:`，不把单独的 `OK` 当发布成功。
- 超时：`MQTT_PUB_ACK_MS` = 3000 ms。只打错误日志并清掉 `waiting_ack`，**不重发、不改状态**。下一条只要再过 300 ms 就可以发。
- 演示路径（`!SPI_PROTO_MODE`，`mqtt_pub_send()`）把载荷先变成小写 hex，再包成 `n=<发布序号> f=<帧序号> l=<真实长度> <hex>`，超长时 hex 只含前 `MQTT_PUB_FRAME_LEN`（32）字节并在末尾加 `..`。命令缓冲 192 字节，载荷缓冲 128 字节。这不是 SPI 正式协议那条路。

**数据模式提示符（已定稿，2026-10-08 上板）：** 透传之后不要再把二进制塞进带引号的 `<message>`。手册 §3.5 写明 `<message>` 可以省略，模组进入数据模式后按 `<msg_len>` 收原始字节；ML307Y 在数据模式下长度 0~4000，输入达到指定长度或超过 10 s 就发送（注 19、注 20）。

发 `AT+MQTTPUB=...,<len>\r`（不带 `<message>`）之后，ML307Y 三次发布回的原始字节都是 `0D 0A 3E 20`，也就是 CR、LF、`>`、空格。`>` 后面没有换行。

不能按“等一整行”去等 `>`。行解析会把 `>` 前面的 CR/LF 当成行尾，提示符就丢了。必须在字节流里匹配 `>`：匹配前跳过 CR、LF、空格和 Tab，`>` 后面的那个空格也要吃掉或忽略，然后再写原始载荷。

需要改收发编码时用 §2 的 `AT+MQTTCFG="encoding",<connect_id>[,<input_format>[,<output_format>]]`。`input_format`：0 是 ASCII，1 是十六进制字符串，2 是转义字符串。`output_format`：0 是原始字符串，1 是十六进制字符串。设置后立即生效，作用于 `MQTTPUB` 的 `<message>`。QoS 0 仍以 `+MQTTPUB:` 作为发出确认。

---

## 4. URC

解析层把行首 `+MQTTURC:` 标成 `AT_LINE_MQTTURC`，必须写在 `+MQTT` 判断之前（`at_parser.c`）。

### 4.1 连接阶段

仅当状态是 `MS_MQTTCONN` 时，整条 URC 交给 `conn_urc()`。规则见第 1.5 节。它不区分 `conn` / `suback` / 其它关键字。

### 4.2 已连接后的 publish

`MS_READY` 时 URC 进 `mqtt_down_capture()` → `spi_mqtt_urc_publish()`（`spi_proto.c`）。注释写明格式来自手册 V6.8.6 §3.9：

```
+MQTTURC: "publish",<connect_id>,<mid>,<topic>,<total_len>,<payload_len>,<payload>
```

解析规则（返回 0 表示这是一条 publish，即使 `out_len` 为 0；返回 -1 表示不是 publish 或头部不完整）：

1. 找到 `+MQTTURC:`，跳过空白，必须是 `"publish"`。
2. 跳过 connect_id、mid（两个整数）。
3. topic 是引号字符串。遇到 `\` 时连同下一字节一起跳过，避免把转义引号当成结束。topic 文本不保留。
4. 再读一个整数并丢掉（这是 `total_len`）。
5. 再读一个整数，这是 `payload_len`。
6. 载荷从 `payload_len` **后面那个逗号之后**开始，按长度取，**不再按逗号切**。逗号和引号若出现在这段长度里，会留在载荷里。
7. 实际拷贝长度 = min(`payload_len`, 行内剩余字节, `cap`)。`cap` 在 `mqtt_down_capture()` 里是 `MQTT_DOWN_CAP`（54）。行比 `payload_len` 短就只拷剩余部分。
8. `payload_len` 为 0：函数仍返回 0，但 `mqtt_down_capture()` 在 `n==0` 时不入队。

手册同一节的注：ML307Y 上 topic 加消息总长度**超过 512 字节**会把这条 publish URC 分包。`payload_len` 只是这一包的长度，`total_len` 才是整条。v1 **不拼包**，每一包最多把 54 字节推进下行队列。

### 4.3 其它 URC

`spi_mqtt_urc_publish()` 对非 `publish` 返回 -1，调用方直接返回。因此已连接后的下列上报全部忽略，没有状态变化：

- `"conn"`（断线、重连成功都不会让固件重订或重连）
- `"suback"` / `"unsuback"` / `"timeout"`
- `"pubnmi"` / `"drop"`（缓存模式的新数据提示和丢弃提示；固件没开 cached 模式，也没发 `AT+MQTTREAD`）
- `"puback"` / `"pubrec"` / `"pubcomp"`（QoS 0 本来就没有这些）
- `"pingresp"`

手册 §3.9 的格式留作 1106 实现参考：

| 标识 | 格式 |
| --- | --- |
| conn | `+MQTTURC: "conn",<connect_id>,<conn_state>` |
| pubnmi | `+MQTTURC: "pubnmi",<connect_id>,<mid>,<data_len>` |
| drop | `+MQTTURC: "drop",<connect_id>,<dropped_length>` |
| publish | 见上 |
| pingresp | `+MQTTURC: "pingresp",<connect_id>,<ping_ret>` |
| timeout | `+MQTTURC: "timeout",<connect_id>,<mid>` |
| suback | `+MQTTURC: "suback",<connect_id>,<mid>,<code>[,<code1>,...]` |
| unsuback | `+MQTTURC: "unsuback",<connect_id>,<mid>` |
| puback | `+MQTTURC: "puback",<connect_id>,<mid>,<dup>` |
| pubrec | `+MQTTURC: "pubrec",<connect_id>,<mid>,<dup>` |
| pubcomp | `+MQTTURC: "pubcomp",<connect_id>,<mid>,<dup>` |

`suback` 的 `code`：0/1/2 表示订阅成功且 QoS 为 0/1/2，128 表示失败。

---

## 5. 行解析约定

来源：`at_parser.c` / `at_parser.h`，`AT_LINE_BUF_SIZE` = **128**（不含结尾 `\0`）。v2 之后 1106 自己切行，**不受这 128 字节限制**。658 上这个解析器也不再被 UART 接收路径喂数据。

- 行结束：`\r` 和 `\n` 都结束一行。`\r\n` 里的第二个字符如果缓冲已空，则跳过，不当成空行。
- 行缓冲在回调返回后会被下一行覆盖，要留就得自己拷。
- 不可打印字节（`< 0x20` 或 `>= 0x7F`）不丢弃，改成 `?` 再存。避免波特率错误时把残字节拼成假的 `OK`。
- 超过 128 字节：置溢出，继续吃到行尾，回调类型 `AT_LINE_OVERFLOW`，**不**再按 OK/URC 去认。状态机的 `default` 分支忽略这种行。下行 publish 若整行超过 128，载荷会被截断且类型不再是 MQTTURC，队列里不会有这条。
- 类型匹配是整行或前缀，顺序见 `at_parser_line_out()`：`OK`、`ERROR`、`+CME ERROR:`、`+CMS ERROR:`、`+MATREADY`、`+CPIN:`、`+CEREG:`、`+CGATT:`、`+CSQ:`、`+MIPCALL:`、`+MPING:`、`+MQTTURC:`、其它 `+MQTT`、整行纯数字（给 `AT+CIMI` 这种无前缀 IMSI）、其余 `UNKNOWN`。
- `OK` 只表示“这条 AT 被接受”，业务成功要看各步自己的 URC 或结果行（`at_parser.h` 注释）。
- 回显：模块回显关着。若打开，回显的命令行通常是 `UNKNOWN`，不会被当成 `OK`。解析层没有“跳过与刚发命令相同的行”的逻辑。

---

## 6. 手工测试里出现、正式状态机不发的命令

`uart1_at_test()` 的表 `uart1_at_cmds[]` 只发 `UART1_AT_SEND_IDX` 选中的一条（标签上是 0，即 `AT`），每 `UART1_AT_SEND_MS`（1000 ms）重发，上电先等 `UART1_AT_BOOT_MS`（5000 ms）。表内还有：

| 指令 | 注释里的期望 |
| --- | --- |
| `ATI\r` | 厂商 / 型号 / 版本，解析成 `UNKNOWN` |
| `AT+CPIN?\r` | `+CPIN: READY` |
| `AT+CIMI\r` | 一整行数字 IMSI |
| `AT+CSQ\r` | 第一个数 0~31，99 无信号 |
| `AT+CGATT?\r` | 附着，注释写 1 表示已附着。正式状态机用 `AT+CEREG?` 而不是这条 |

`uart1_link_test()` 按固定等待往下走，**不看回应内容**，走完一轮从头再来。等待时间在 `uart1_link_steps[]`：`AT` 500 ms，`AT+CPIN?` 500 ms，`AT+CEREG?` 500 ms，`AT+CSQ` 500 ms，`AT+MIPCALL=1,1` 10000 ms，`MQTT_CMD_CONN` 15000 ms，`AT+MQTTSTATE=0` 2000 ms。上电等待 5000 ms。这组时间不能拿去实现第 1 节。

---

## 7. 建议的 1106 侧接口

只是建议，方便把上面的规则收口。实现放在 1106 仓库，不要再改 658 来跑这台状态机。

- `at_cmd(cmd, expect, timeout_ms)`：发一条以 `\r` 结尾的命令，在 `timeout_ms` 内收集后续行。`expect` 可以是“出现 `OK`”、“出现匹配谓词的行”或“出现某条 URC”。超时返回失败，不把更早的 `OK` 算进这一次。命令和 URC 分两条通道，避免 `MQTTCONN` 的 `OK` 被当成连上。
- `at_on_urc(cb)`：连接建立之后所有 `+MQTTURC` 都进回调，带上引号里的类型字符串。`publish` 按第 4.2 节用 `payload_len` 截取；`total_len > payload_len` 时按 512 字节分包规则把后续包拼完再交给业务。
- `mqtt_connect(host, port, client_id, user, passwd)`：连接创建前如需改默认值，用 `AT+MQTTCFG="keepalive",<id>,<keepalive_time>` 和 `AT+MQTTCFG="clean",<id>,<clean_session>`。这两条只能在连接创建前发。要和 v1 行为一致就不要发，沿用默认 120 秒和 clean session 0。然后再 `AT+MQTTCONN`。成功条件用手册的 `conn` 状态 0。状态 3（服务器拒绝）不自动重连，也不要用同一组账号重试。密码只来自 1106 配置。
- 重连：模组默认会自动重连。手册 §2 的 `AT+MQTTCFG="reconn",<id>[,<reconn_times>[,<reconn_interval>[,<mode>]]]` 只能在连接前改。默认 `reconn_times=3`、`reconn_interval=20` 秒、`mode=0`（固定间隔；`mode=1` 才是按倍数拉开间隔）。`conn` 状态 1、5、6 先等模组自己回到 0，回到 0 后再订一次主题。状态 2 或 4、大约 90 秒还没回到 0、或者 `AT+MQTTSTATE=0` 回 3 时，1106 主动发 `AT+MQTTDISC=0`，然后从 `AT+MIPCALL` 检查起重走 `AT+MQTTCONN`。状态 3 不走这条自动重连。
- `mqtt_sub(topic, qos)`：`AT+MQTTSUB`，等 `suback` 的 `code < 128`。断线重连后必须再订。v1 下行主题是 `watch/ab5682c/down`，QoS 0。
- `mqtt_pub(topic, payload, qos)`：优先用手册 §3.5 的数据模式。先写 `msg_len`，再在字节流里匹配 `>`：匹配前跳过 CR、LF、空格和 Tab，`>` 后的空格也吃掉，然后写原始载荷。板上抓到的提示是 `0D 0A 3E 20`，不能按行等。这样不受 `"` 和 `\` 限制。若仍用内联引号，就保持 v1 的可打印 ASCII 限制，并保证 `msg_len` 与字节数一致。两条之间至少隔 300 ms。QoS 0 以 `+MQTTPUB:` 为成功，3 s 无回执记失败。上行主题 v1 是 `watch/ab5682c/data`。十六进制收发用 `AT+MQTTCFG="encoding",<id>,<input_format>[,<output_format>]`，不要写成 `"input_format"`。
- `mqtt_csq()`：`AT+CSQ`，解析 `+CSQ: <rssi>,<ber>`。v1 是连接成功后每 10 s 一次，不阻塞发布。
- 开机不要在 1106 上做 115200 / `AT+IPR`。默认速率由 658 握手到 460800。切 921600 只用 `AC658_UART_BAUD=921600` 或 `--uart-baud 921600`。等 `STATUS` 里模组就绪再发业务 AT。

---

## 8. 1106 侧实测记录（2026-10-08）

沿用已有连接：`AT+MIPCALL?` 已经有 IP 就跳过拨号；`AT+MQTTSTATE=0` 返回 2 就跳过 `MQTTCONN`，直接重订阅。这样走之后不再出现 607 / `CME ERROR: 50`。

- 上行：`hello`、含 `"` 和 `\` 的 14 字节文本、hex `00FF22615C`，对端收到的内容和发出去的一致。
- 下行：100 字节和 1000 字节都完整。1000 字节跨过 512 字节分包，已经拼好。
- `AT+CSQ`：rssi=26，ber=99。
- `--mqtt-fresh`：`AT+MQTTDISC` 得到 conn 状态 2，再 `AT+MQTTCONN` 得到 conn 状态 0，随后 `suback` 正常。
