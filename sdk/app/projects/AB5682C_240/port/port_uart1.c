#include "include.h"
#include "port_uart1.h"
#include "at_parser.h"
#include "port_pt.h"

//UART1 固定映射: TX = PB7, RX = PB6 (就是 uart_pin 枚举里 UART1 那组的第 5 个)
static const uart_cfg_t uart1_cfg = {
    .tx = UART1_TX_PB7,
    .rx = UART1_RX_PB6,
};

//接收环形缓冲: 中断里推 uart1_rx_wr, uart1_read() 里推 uart1_rx_rd。
//大小取 2 的幂, 这样用 & (SIZE-1) 代替取模, 而且 u16 溢出回绕后
//wr - rd 仍然等于未读字节数, 不用额外处理。
static u8 uart1_rx_buf[UART1_RX_BUF_SIZE];
static volatile u16 uart1_rx_wr;
static volatile u16 uart1_rx_rd;

//接收中断回调。必须放在 .com_text.uart(RAM 区):
//串口中断有可能在操作 flash 期间进来, 那时候只能执行 RAM 里的代码,
//bsp_uart.h 里对这个回调的说明也是这么要求的。
AT(.com_text.uart)
static void uart1_rx_handle(u8 *buf, u16 len)
{
    pt_uart_rx(buf, len);
    (void)uart1_rx_buf;
    (void)uart1_rx_wr;
}

/* 读 DATA 的次数，以及 bcnt=0 且 bit9 仍置的次数。CTRL9 0xFD 末尾两个 u32。 */
static volatile u32 uart1_rx_pop_n;
static volatile u32 uart1_bcnt0_bit9_n;

/* PICCON bit0 是 IRQ，bit2 是 FIQ。只关 bit0 时 SPI FIQ 仍能插进来再读一次 DATA。 */
AT(.com_text.uart)
static u32 uart1_rx_mask(void)
{
    u32 saved = PICCON & (BIT(0) | BIT(2));

    PICCONCLR = BIT(0) | BIT(2);
    asm volatile("" ::: "memory");
    return saved;
}

AT(.com_text.uart)
static void uart1_rx_unmask(u32 saved)
{
    asm volatile("" ::: "memory");
    PICCONSET = saved;
}

/* 手册第 9 章 p.68：
   RX_BCNT[13:11] 为 0..4，0 表示没有数据。
   CRXPND（CPND bit9）只在 RX_BCNT 非 0 时把计数减 1。
   读 DATA 取接收缓冲，不减计数。RX_BCNT=0 时 DATA 仍是上一字节。
   正确顺序：
     bcnt = RX_BCNT
     if bcnt == 0: 不读 DATA；bit9 仍置且再读仍是 0 才 CRXPND 清挂起
     else: b = DATA; CRXPND          // 先读这一字节，再弹出 1 */
AT(.com_text.uart)
u8 uart1_poll_rx_cap(u8 cap)
{
    u8 b;
    u8 n;
    u32 saved;

    if (cap == 0)
        return 0;
    if (cap > 64)
        cap = 64;
    if (!(UART1CON & BIT(9)) && ((UART1CON >> 11) & 7) == 0)
        return 0;
    saved = uart1_rx_mask();
    n = 0;
    while (n < cap) {
        u32 con = UART1CON;
        u8 bcnt = (u8)((con >> 11) & 7);

        if (con & BIT(15))
            UART1CPND |= BIT(15);
        if (bcnt == 0) {
            if (con & BIT(9)) {
                if (uart1_bcnt0_bit9_n != 0xFFFFFFFFu)
                    uart1_bcnt0_bit9_n++;
                if (((UART1CON >> 11) & 7) == 0)
                    UART1CPND |= BIT(9);
                else
                    continue;
            }
            break;
        }
        b = (u8)UART1DATA;
        UART1CPND |= BIT(9);
        if (uart1_rx_pop_n != 0xFFFFFFFFu)
            uart1_rx_pop_n++;
        pt_uart_rx(&b, 1);
        n++;
    }
    uart1_rx_unmask(saved);
    return n;
}

AT(.com_text.uart)
void uart1_rx_clear_sticky(void)
{
    u32 saved = uart1_rx_mask();

    if (((UART1CON >> 11) & 7) == 0 && (UART1CON & BIT(9))) {
        if (((UART1CON >> 11) & 7) == 0)
            UART1CPND |= BIT(9);
    }
    uart1_rx_unmask(saved);
}

u32 uart1_rx_pop_cnt(void)
{
    return uart1_rx_pop_n;
}

u32 uart1_rx_bcnt0_bit9_cnt(void)
{
    return uart1_bcnt0_bit9_n;
}

AT(.com_text.uart)
u8 uart1_poll_rx(void)
{
    return uart1_poll_rx_cap(64);
}

void uart1_init(u32 baudrate)
{
    if (baudrate == 0) {
        baudrate = UART1_BAUD_DEFAULT;
    }

    uart1_rx_wr = 0;
    uart1_rx_rd = 0;

    //引脚复用、时钟门、时钟源、波特率、中断注册都在这个函数里
    bsp_uart_init(&uart1_cfg, baudrate, uart1_rx_handle);
}

void uart1_set_baud(u32 baudrate)
{
    if (baudrate == 0) {
        baudrate = UART1_BAUD_DEFAULT;
    }
    uart1_rx_flush();
    bsp_uart_baudrate_set(&uart1_cfg, baudrate);
    uart1_rx_flush();
}

void uart1_send_byte(u8 dat)
{
    bsp_uart_send_byte(&uart1_cfg, (char)dat);
}

void uart1_send(const u8 *buf, u16 len)
{
    u16 i;

    if (buf == NULL) {
        return;
    }
    for (i = 0; i < len; i++) {
        bsp_uart_send_byte(&uart1_cfg, (char)buf[i]);
    }
}

void uart1_send_str(const char *str)
{
    if (str == NULL) {
        return;
    }
    bsp_uart_send_str(&uart1_cfg, (char *)str);
}

u16 uart1_read(u8 *buf, u16 len)
{
    u16 cnt = 0;

    if (buf == NULL) {
        return 0;
    }
    while (cnt < len && uart1_rx_rd != uart1_rx_wr) {
        buf[cnt] = uart1_rx_buf[uart1_rx_rd & (UART1_RX_BUF_SIZE - 1)];
        cnt++;
        uart1_rx_rd++;
    }
    return cnt;
}

u16 uart1_rx_count(void)
{
    return (u16)(uart1_rx_wr - uart1_rx_rd);
}

void uart1_rx_flush(void)
{
    uart1_rx_rd = uart1_rx_wr;
}

//---------------------------------------------------------------------
//AT 指令测试(对接 ML307Y)
//---------------------------------------------------------------------

//一次搬运的字节数。只是显示用的分块大小, 取小一点省栈:
//外层是"搬到空为止"的循环, 所以不管一次搬多少都不会丢数据。
#define UART1_AT_CHUNK      64

//转义打印时的分块大小。转义最坏要 2 倍空间, 所以栈缓冲是 UART1_AT_ESC_CHUNK * 2 + 1 字节。
//为什么不一次转义完整条: MQTT 连接命令有 70 多个字符, 一次转义要开 150 字节栈;
//以后发 JSON 数据更长。分块之后缓冲固定, 和命令多长没关系。
#define UART1_AT_ESC_CHUNK  32

//AT 指令表。加/减/换指令只改这张表, 别的地方不用动。
//注意: 每条结尾必须是一个 \r(手册规定命令以 <CR> 结束, 不是 \r\n)。
static const char *const uart1_at_cmds[] = {
    "AT\r",             //[0] 通联测试
    "ATI\r",            //[1] 厂商/型号/版本
    "AT+CPIN?\r",       //[2] SIM卡状态: 回 "+CPIN: READY" 表示卡正常
    "AT+CIMI\r",        //[3] SIM卡号(IMSI)
    "AT+CSQ\r",         //[4] 信号质量: 第一个数 0~31 越大越好, 99 = 无信号
    "AT+CGATT?\r",      //[5] 网络附着: 1 = 已附着
};
#define UART1_AT_CMD_CNT    (sizeof(uart1_at_cmds) / sizeof(uart1_at_cmds[0]))

//要发哪一条 —— 填上面表里的序号。换指令只改这一个数字, 表不用动。
//开机日志会把整张表连序号打一遍, 对着挑就行。
#define UART1_AT_SEND_IDX   0       //[0] = "AT\r"


static void uart1_escape(const u8 *buf, u16 len, char *text)
{
    u16 i, n = 0;
    u8  c;

    for (i = 0; i < len; i++) {
        c = buf[i];
        if (c == '\r') {
            text[n++] = '\\';
            text[n++] = 'r';
        } else if (c == '\n') {
            text[n++] = '\\';
            text[n++] = 'n';
        } else if (c >= 0x20 && c < 0x7f) {     //可打印字符原样
            text[n++] = (char)c;
        } else {                                //其它(含乱码)都打点
            text[n++] = '.';
        }
    }
    text[n] = '\0';
}


static void uart1_forward(const u8 *buf, u16 len)
{
#if APP_LOG_LEVEL >= 1
    //最坏情况一个字节展开成 2 个字符(\r -> "\\r"), 所以开 2 倍 + 1 个结束符
    char text[UART1_AT_CHUNK * 2 + 1];
    u16 i;

    //十六进制那行是整段日志里最费的一笔: 一个字节要 3 个字符, 30 字节的回话光这一行
    //就是 90 多个字符。级别 1 只留下面那行文本, 能省掉三分之二。
    if (APP_LOG_LEVEL >= 2) {
        printf("[RX %d] ", len);
        for (i = 0; i < len; i++) {
            printf("%02x ", buf[i]);
        }
        printf("\n");
    }

    uart1_escape(buf, len, text);
    printf("       \"%s\"\n", text);
#else
    //级别 0: 这一段整个不做了。**注意这不只是"少打两行"** —— 那个 129 字节的栈缓冲、
    //转义循环、以及每字符 87µs 的轮询发送全都没了, 这才是把主循环最坏一轮压下来的那一笔。
    (void)buf;
    (void)len;
#endif
}


static void uart1_print_escaped(const char *str)
{
    char text[UART1_AT_ESC_CHUNK * 2 + 1];
    u16 len = (u16)strlen(str);     //命令都是 '\0' 结尾的字符串, 长度用 strlen 数
    u16 off, n;

    for (off = 0; off < len; off += n) {
        n = len - off;
        if (n > UART1_AT_ESC_CHUNK) {
            n = UART1_AT_ESC_CHUNK;
        }
        uart1_escape((const u8 *)str + off, n, text);
        printf("%s", text);
    }
}


void uart1_print_cmd(const char *cmd)
{
#if APP_LOG_LEVEL >= 1
    printf("[TX %d] \"", (int)strlen(cmd));
    uart1_print_escaped(cmd);       //单独一句, 别塞进上面的 printf —— 参数求值顺序没保证
    printf("\"\n");
#else
    (void)cmd;
#endif
}

//应用侧再挂一层(状态机)。为空表示只打印不转发。
static at_line_handler_t uart1_line_hook = NULL;


#if APP_LOG_LEVEL < 1
static u8 at_line_is_fail(at_line_type_t type)
{
    return (type == AT_LINE_ERROR || type == AT_LINE_CME_ERROR ||
            type == AT_LINE_CMS_ERROR || type == AT_LINE_OVERFLOW) ? 1 : 0;
}
#endif  //APP_LOG_LEVEL < 1


static void uart1_line_handle(at_line_type_t type, const char *line)
{
#if APP_LOG_LEVEL >= 1
    printf("[LINE] %s \"%s\"\r\n", at_line_type_name(type), line);
#else
    //级别 0: 只留失败行。正常流程那些 OK/CEREG/MQTTURC 行在这个级别没有价值,
    //每行都要占主循环的时间; 但模块明确说"不行"的那几行必须留着 —— 级别 0 的意义
    //就是"平时不出声、出事才出声", 连它都不打就等于蒙着眼跑。
    if (at_line_is_fail(type)) {
        printf("[LINE] %s \"%s\"\r\n", at_line_type_name(type), line);
    }
#endif

    if (uart1_line_hook != NULL) {
        uart1_line_hook(type, line);    //同步转过去 —— 那边只该改标志位(见 mqtt_client.h)
    }
}

//把解析层挂上。放在 uart1_init() 之前是保守做法, 不是硬要求 —— 真正的要求是
//赶在第一次 uart1_rx_pump() 之前。完整道理见 at_parser.h 里 at_parser_init() 的注释。
void uart1_parser_attach(void)
{
    at_parser_init(uart1_line_handle);
}

void uart1_line_hook_set(at_line_handler_t hook)
{
    uart1_line_hook = hook;
}


void uart1_rx_pump(void)
{
    u8  buf[UART1_AT_CHUNK];
    u16 len;

    for (;;) {
        len = uart1_read(buf, UART1_AT_CHUNK);
        if (len == 0) {
            break;
        }
        uart1_forward(buf, len);
        at_parser_feed(buf, len);
    }
}


void uart1_at_test(void)
{
    u16 cnt;
    u16 idx;

    printf("uart1 at test: wait %dms for module boot\r\n", UART1_AT_BOOT_MS);

    //模块上电后要几秒才认 AT。这段时间只收不发, 顺便把模块的开机信息打出来。
    for (cnt = 0; cnt < UART1_AT_BOOT_MS / UART1_AT_POLL_MS; cnt++) {
        WDT_CLR();
        uart1_rx_pump();
        delay_ms(UART1_AT_POLL_MS);
    }

    //把整张表连序号打一遍, 方便对着挑 —— 以后往表里加指令, 这里不用改
    printf("cmd table (%d items):\r\n", (int)UART1_AT_CMD_CNT);
    for (idx = 0; idx < (u16)UART1_AT_CMD_CNT; idx++) {
        printf("  [%d] \"", (int)idx);
        uart1_print_escaped(uart1_at_cmds[idx]);
        printf("\"\r\n");
    }

    //只发选中的那一条。序号写超了就退回第 0 条, 免得越界读到表外面去
    idx = UART1_AT_SEND_IDX;
    if (idx >= (u16)UART1_AT_CMD_CNT) {
        idx = 0;
        printf("UART1_AT_SEND_IDX=%d out of range, fallback to [0]\r\n", (int)UART1_AT_SEND_IDX);
    }
    printf("send start:\r\n");
    uart1_print_cmd(uart1_at_cmds[idx]);

    cnt = 0;
    while (1) {
        WDT_CLR();

        //1) 模块回什么就转发什么
        uart1_rx_pump();

        //2) 到点了就把这一条再发一遍
        if (++cnt >= UART1_AT_SEND_MS / UART1_AT_POLL_MS) {
            cnt = 0;
            uart1_send_str(uart1_at_cmds[idx]);
            uart1_print_cmd(uart1_at_cmds[idx]);
        }

        delay_ms(UART1_AT_POLL_MS);
    }
}


typedef struct {
    const char *cmd;
    u16 wait_ms;
} uart1_link_step_t;


static const uart1_link_step_t uart1_link_steps[] = {
    {"AT\r",                                  500},    //能应答
    {"AT+CPIN?\r",                            500},    //SIM: 要回 "+CPIN: READY"
    {"AT+CEREG?\r",                           500},    //注网: 第二个数 1=已注册, 5=漫游
    {"AT+CSQ\r",                              500},    //信号: 第一个数 0~31 越大越好, 99=没信号
    {"AT+MIPCALL=1,1\r",                    10000},    //激活PDP拿IP: 要回 "+MIPCALL: 1,1,\"10.x.x.x\""
    
    {"AT\r",                                15000},
    {"AT+MQTTSTATE=0\r",                    2000},    //查询确认。注意这儿的编号和上面不是一套: 2=连接成功
};
#define UART1_LINK_STEP_CNT     (sizeof(uart1_link_steps) / sizeof(uart1_link_steps[0]))


static void uart1_wait(u16 ms)
{
    u16 i;

    for (i = 0; i < ms / UART1_AT_POLL_MS; i++) {
        WDT_CLR();
        uart1_rx_pump();
        delay_ms(UART1_AT_POLL_MS);
    }
}


void uart1_link_test(void)
{
    u16 i;

    printf("uart1 link test: wait %dms for module boot\r\n", UART1_AT_BOOT_MS);
    uart1_wait(UART1_AT_BOOT_MS);

    printf("run sequence (%d steps), loops forever:\r\n", (int)UART1_LINK_STEP_CNT);

    while (1) {
        for (i = 0; i < (u16)UART1_LINK_STEP_CNT; i++) {
            uart1_send_str(uart1_link_steps[i].cmd);
            uart1_print_cmd(uart1_link_steps[i].cmd);
            uart1_wait(uart1_link_steps[i].wait_ms);
        }
    }
}
