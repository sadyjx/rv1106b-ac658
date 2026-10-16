#ifndef _PORT_UART1_H
#define _PORT_UART1_H

//串口1 (UART1), 固定映射: TX = PB7, RX = PB6
//
//引脚映射寄存器 FUNCMCON0:
//    [27:24] UT1TXMAP = 5 -> G5 = PB7
//    [31:28] UT1RXMAP = 5 -> G5 = PB6
//这两组是固定搭配, TX/RX 不能对调, 也不能改成别的脚。
//(见 ab568x_usermanual.pdf Register 3-17, 以及 platform/bsp/bsp_uart.h 的 uart_pin 枚举)
//
//串口时钟源是 XOSC 26MHz, 波特率 = 26MHz / (UART1BAUD + 1), 由 bsp_uart_init() 按 baudrate 算。
//收发走 SDK 的共享串口中断 IRQ_UART_VECTOR, 所以 platform/bsp/bsp_uart.h 里的
//UART1_MODULE_EN 必须为 1, 否则只发不收。

#include "include.h"
#include "at_parser.h"      //at_line_handler_t / at_line_type_t 用在下面的 uart1_line_hook_set()

#define UART1_BAUD_DEFAULT      115200
#define UART1_RX_BUF_SIZE       256     //接收环形缓冲大小, 必须是 2 的幂

//初始化。baudrate 传 0 则用 UART1_BAUD_DEFAULT。可以重复调用来改波特率(会清空接收缓冲)。
void uart1_init(u32 baudrate);

//只改 UART1 波特率并丢掉接收环里的旧字节。不重新映射引脚。
void uart1_set_baud(u32 baudrate);

//发送
void uart1_send_byte(u8 dat);                   //发 1 字节, 内部等发送寄存器空
void uart1_send(const u8 *buf, u16 len);        //发一段数据
void uart1_send_str(const char *str);           //发字符串, 遇到 '\0' 结束

//接收: 数据由中断收进环形缓冲, 下面几个只负责往外搬, 都不会阻塞。
u16  uart1_read(u8 *buf, u16 len);              //最多搬 len 字节, 返回实际搬到的字节数
u16  uart1_rx_count(void);                      //缓冲里还有多少字节没搬走
void uart1_rx_flush(void);                      //丢弃缓冲里所有还没搬走的数据
/* 手册第 9 章 p.68：RX_BCNT>0 才读 DATA，读完这一字节再 CRXPND 一次。
   关 IRQ 和 FIQ 之后整段做完，避免和另一路同时读到同一个保持寄存器。
   cap 为 0 直接返回。返回这次实际读到的字节数。 */
u8 uart1_poll_rx_cap(u8 cap);
/* 计数已是 0 且 bit9 仍置时，再确认一次后只清挂起。计数不是 0 则不动。 */
void uart1_rx_clear_sticky(void);
u32 uart1_rx_pop_cnt(void);
u32 uart1_rx_bcnt0_bit9_cnt(void);
/* 主循环追赶用，上限 64。SPI 字节中断和抄环不要走这个。 */
u8 uart1_poll_rx(void);

//把接收缓冲搬到空为止, 搬的时候顺手喂一份给解析层(挂过 uart1_parser_attach() 之后,
//每搬一次就会触发若干次行回调)。主循环每轮调一次。
//为什么必须搬到空: 每轮只搬固定字节数的话, 遇上模块连着吐数据会跟不上来速,
//接收环形缓冲只有 256 字节, 迟早溢出丢数据。搬空就自限了 —— 缓冲总共就那么多。
//注意这个函数耗时和"这一轮收到多少数据"有关(里面会转发到调试串口), 不是常数时间。
void uart1_rx_pump(void);

//按 [TX 长度] "内容" 的格式打一行发出去的指令(里面的 \r 转义成 \\r), 和 [RX] 那两行对得上。
//纯调试用。**开不开由 config.h 的 APP_LOG_LEVEL 决定**(级别 0 时函数体整个不做),
//调用处一行都不用动。
void uart1_print_cmd(const char *cmd);

//挂上 AT 回话解析层(at_parser.c): 收到的字节除了照原样转发, 还会按"行"切出来、
//贴个类型标签再回回调一次, 打印成 "[LINE] <类型> \"<行内容>\"" 这样。
//放在 uart1_init() 之前是**保守做法**, 不是硬要求 —— 真正的要求是赶在第一次
//uart1_rx_pump() 之前(那才是第一次把数据喂给解析层的时候)。完整道理见 at_parser.h。
void uart1_parser_attach(void);

//应用侧的行回调。挂上之后, 每解析出一行, 都会在打完 [LINE] 那行**之后**再原样回调一次。
//为什么要转这么一层、不让应用自己去调 at_parser_init(): 打印是传输层的事("把模块说的话
//照原样打给人看"), 判读是应用层的事。分开之后运行时要一键关日志, 就只有一个地方要改。
//回调是在 uart1_rx_pump() 里同步跑的 —— **里面绝对不要发指令或者做别的重活**, 理由和
//量化的代价见 mqtt_client.h。参数 hook 可以在任何时候设, 只要赶在第一次 uart1_rx_pump()
//之前(回调是每次调用时现取的, 跟 uart1_parser_attach() 谁先谁后无所谓)。
//line 只在回调期间有效(指向解析层内部缓冲), 要留着用自己拷走。
void uart1_line_hook_set(at_line_handler_t hook);

//**日志级别的管辖范围**(别弄混): config.h 的 APP_LOG_LEVEL 管的是**主循环里**的日志 ——
//这个文件的收发转发([RX]/[LINE]/[TX])、mqtt_client.c 的状态机、main.c 的心跳。
//下面两个手工测试函数 uart1_at_test() / uart1_link_test() **不受它管**: 那两个都是死循环、
//要手动换掉 app_loop() 才会跑, 打开就是要看输出, 被级别掐掉反而莫名其妙。

//AT 指令测试(对接 ML307Y): 只发 port_uart1.c 里指令表 uart1_at_cmds[] 中选中的那一条
//(选中哪条由 port_uart1.c 的 UART1_AT_SEND_IDX 决定, 填表里的序号), 并把模块回的数据
//转发到调试串口(UART0, 就是 printf 那个口), 电脑串口助手上能直接看到回话。
//换指令只改 UART1_AT_SEND_IDX 一个数字; 加指令往表里加一行。开机日志会把整张表连序号打一遍。
//
//判读:
//    有回应并且带 "OK"     -> 通信成功。这个模块回显是关的(实测), 不会看到命令被吐回来
//    什么都没有            -> 模块没开机/供电不够/EN 没使能/接线问题
//    一堆乱码              -> 波特率不对, 或电平没转干净
//    有回应但没有 OK       -> 命令格式不对, 必须以 \r(CR)结尾。手册里写死了是 <CR>,
//                             多发一个 \n 可能被当成一条空命令, 反而多回一个 OK 干扰判断
//另外每行回话后面还会跟一行 [LINE], 把解析层认出来的类型标出来
//(OK / ERROR / CPIN / CEREG / MQTTURC ...)。类型是 UNKNOWN 的行不是错, 只是暂时用不上。
//
//这是死循环(和 ws2812_demo() 一样), 打开它就不会走到后面的 func_run()。里面自带喂狗。
void uart1_at_test(void);

#define UART1_AT_POLL_MS    10      //主循环步进(ms), 也是接收转发的响应间隔
#define UART1_AT_SEND_MS    1000    //同一条指令隔多久重发一次(ms)。模块回一条要 1s 出头, 别调太小
#define UART1_AT_BOOT_MS    5000    //上电后先等模块开机这么久(ms), 期间只收不发

//网络链路测试: 按 port_uart1.c 里 uart1_link_steps[] 的顺序走一遍, 走完从头再来 ——
//AT -> AT+CPIN? -> AT+CEREG? -> AT+CSQ -> AT+MIPCALL=1,1 -> AT+MQTTCONN -> AT+MQTTSTATE。
//MQTT 用 MQTT用户手册 3.2/3.7。要先 AT+MIPCALL 把 PDP 激活拿到 IP, 后面 MQTT 才谈得上。
//
//怎么判读(从下往上看, 每一层都要下一层成立):
//    +MQTTURC: "conn",0,0  -> 连上服务器了, 链路全通
//    conn 回来是 5          -> 服务器拒绝: 协议版本/客户端标识/用户名/密码错。
//                             不是网络问题, 别去查信号。也可能是同一个 client id
//                             在别处还连着, 换一个 client id 试
//    conn 回来是 4 或 6     -> 网络异常 / ping超时。这时把 uart1_link_steps[] 里
//                             注释掉的那两步 ping 打开, 就能分清是网络的事还是 MQTT 的事
//    conn 那条 URC 一直不来-> 看 "OK" 回来了没。OK 回来但没 URC, 大多是网络还没通
//    "+MIPCALL: 1,1,\"10.x.x.x\"" 没回来 -> PDP 没起来, 大多是没有 APN,
//                             需要先 AT+CGDCONT=1,"IP","<运营商APN>" 配一下
//    CPIN 那步不是 READY    -> SIM 卡的问题, 后面不用看
//    CEREG 第二个数不是 1/5 -> 没注上网, 后面不用看
//
//容易看错的地方: MQTTCONN 的 conn 状态和 MQTTSTATE 的状态是两套编号, 别混 ——
//   +MQTTURC: "conn",0,<x>  x=0 才是成功(5=服务器拒绝);
//   +MQTTSTATE: <y>         y=2 才是成功(1=正在连接或重连, 3=断开)。
//这是死循环(和 ws2812_demo() 一样), 打开它就不会走到后面的 func_run()。里面自带喂狗。
void uart1_link_test(void);

#endif  //_PORT_UART1_H
