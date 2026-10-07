#include "include.h"
#include "mqtt_client.h"
#include "port_uart1.h"
#include "at_parser.h"
#include "spi_proto.h"


#define MQTT_TOPIC      "watch/ab5682c/data"


#define MQTT_PUB_QOS    0


#define MQTT_PUB_MIN_MS 300

#define MQTT_PUB_ACK_MS 3000    //发出后多久没等到 +MQTTPUB: 回执就记一笔(只记录, 不影响下一轮)
#define MQTT_BOOT_WAIT_MS 4000  //第一包 AT 前先等模组开机。这期间 UART1 保持 115200。


#define MQTT_PUB_FRAME_LEN  32


typedef enum {
    MS_BOOT = 0,        //等模块应答(发 AT)
    MS_SIM,             //等 SIM 就绪(AT+CPIN?)
    MS_REG,             //等注网(AT+CEREG?)
    MS_PDP,             //等 PDP 拿到 IP(AT+MIPCALL=1,1)
    MS_MQTTCONN,        //发 MQTTCONN, 等 +MQTTURC 的连接结果
    MS_MQTTCHECK,       //用 AT+MQTTSTATE 复核一遍
    MS_READY,           //连上了。注意这不是终态: 从这里开始**有新帧就发**(Step 4)
    MS_FAIL,            //放弃(明确不该重试, 或者重试次数用完)
} mqtt_state_t;

//每个"要发命令"的状态配一条。顺序必须和上面 mqtt_state_t 的前 6 个一致。
typedef struct {
    const char *cmd;            //发什么
    u16         timeout_ms;     //发出去多久没结果算超时
    u8          send_max;       //含第一次, 最多发几次
} mqtt_step_t;

static const mqtt_step_t mqtt_steps[] = {
    //[MS_BOOT] 模块上电要几秒才认 AT, 这几秒里它一句话都不会回, 所以次数给多点把
    //  开机那段盖住 —— 一旦回 OK 或者自己报了 +MATREADY 就立刻走, 不会白等满。
    [MS_BOOT]      = {"AT\r",                2000,  5},
    [MS_SIM]       = {"AT+CPIN?\r",          1000,  3},
    //[MS_REG] 注网是要等的: 查到"正在搜索"也算有回应, 得接着查。所以次数给到 30,
    //  也就是最多盯 60 秒。每 2 秒查一次不会打扰模块。
    [MS_REG]       = {"AT+CEREG?\r",         2000, 30},
    [MS_PDP]       = {"AT+MIPCALL=1,1\r",   10000,  3},
    //[MS_MQTTCONN] 只发一次。这个模块自己会重连(conn 状态 1 就是"正在重连"), 我们再重发
    //  只会收到"已经连接"的报错, 白白搅乱日志; 而且等不到 URC 说明问题不在"重发"这一层。
    //  超时时间给得比别的长, 就是留给模块自己重连。
    [MS_MQTTCONN]  = {MQTT_CMD_CONN,        20000,  1},
    //[MS_MQTTCHECK] 复核。conn=0 已经说明连上了, 这里要是 10 秒内都查不到"连接成功",
    //  那确实有不一致, 停下来报出来比硬说成功强。
    [MS_MQTTCHECK] = {"AT+MQTTSTATE=0\r",    2000,  5},
};

//状态机当前的样子
static struct {
    mqtt_state_t step;          //在哪一步
    bool    got;                //这一步的成功条件成立了
    bool    resp_seen;          //这一步期间收到过"相关的那类回话"(哪怕内容不合格)
    bool    err_seen;           //收到过 +CME/+CMS ERROR
    bool    reject;             //服务器明确拒绝(conn=5), 别重试
    u8      sent_cnt;           //这一步已经发了几次
    u32     sent_at;            //上一次发出去的时刻(tick)
} mqtt_st;


static struct {
    u32  seq;               //自增序号, 也是 payload 里的计数
    u32  sent_at;           //上一条发出去的时刻(tick)
    bool first;             //还没发过第一条 —— 连上就发。**去掉心跳之后这是唯一的"链路自证"**
    bool waiting_ack;       //发出去了, 在等 +MQTTPUB: 回执
    bool acked;             //回执到了, 等着主循环把它打进日志(见 mqtt_pub_ack)
    u32  ack_mid;           //回执里的 <mid>, 只为了和模块日志对上
} mqtt_pub;

#if !SPI_PROTO_MODE
static struct {
    u8   buf[MQTT_PUB_FRAME_LEN];   //帧的**开头一段**(最多 MQTT_PUB_FRAME_LEN 字节)
    u16  n;                         //buf 里实际存了几个(≤ MQTT_PUB_FRAME_LEN)
    u16  len;                       //这一帧**真实**的长度(从机报的), 可能比 n 大
    u32  seq;                       //这是**从机收到的第几帧**(不是"交了几次"), 打进 payload 的 f=
    bool has;                       //一帧都没收到过时是 false —— 那时还用老的 "n=" 格式
    bool pending;                   //有新帧还没发出去 —— mqtt_pub_step() 看见它就立刻发
                                    //(这是"从机收到就马上上云"的那个触发信号, 见 mqtt_pub_step)
} mqtt_frm;
#endif

#if SPI_PROTO_MODE
#define MQTT_DOWN_TOPIC     "watch/ab5682c/down"
#define MQTT_CSQ_MS         10000

static struct {
    char topic[SPI_TOPIC_MAX + 1];
    u8   small[SPI_PAYLOAD_MAX];
    const u8 *ptr;
    u16  len;
    volatile u8 pending;
    u8   from_bulk;
} mqtt_raw;

static u8  mqtt_sub_sent;
static u32 mqtt_csq_at;
static u8  mqtt_rssi = 0xFF;
static u8  mqtt_ber  = 0xFF;
#endif

static const char *mqtt_state_name(mqtt_state_t s)
{
    switch (s) {
    case MS_BOOT:       return "BOOT";
    case MS_SIM:        return "SIM";
    case MS_REG:        return "REG";
    case MS_PDP:        return "PDP";
    case MS_MQTTCONN:   return "MQTT_CONN";
    case MS_MQTTCHECK:  return "MQTT_CHECK";
    case MS_READY:      return "READY";
    case MS_FAIL:       return "FAIL";
    default:            return "?";
    }
}


static const char *find_char(const char *s, char c)
{
    while (*s != '\0') {
        if (*s == c) {
            return s;
        }
        s++;
    }
    return NULL;
}


static bool line_has(const char *s, const char *sub)
{
    while (*s != '\0') {
        const char *a = s;
        const char *b = sub;
        while (*b != '\0' && *a == *b) {
            a++;
            b++;
        }
        if (*b == '\0') {
            return true;
        }
        s++;
    }
    return false;
}


static bool cereg_ok(const char *line)
{
    const char *p = find_char(line, ',');      //第一个逗号, 后面就是 <stat>
    if (p == NULL) {
        return false;
    }
    p++;
    while (*p == ' ') {
        p++;
    }
    return (*p == '1' || *p == '5');
}


static bool mipcall_ok(const char *line)
{
    const char *p = find_char(line, '"');
    return (p != NULL && p[1] >= '0' && p[1] <= '9');
}


static void conn_urc(const char *line)
{
    const char *p = line;
    const char *last = NULL;
    u8 commas = 0;

    //一路找到最后一个逗号, 顺带数一下有几个
    while ((p = find_char(p, ',')) != NULL) {
        last = p + 1;
        commas++;
        p++;
    }
   
    if (commas < 2) {
        return;
    }
    while (*last == ' ') {
        last++;
    }
    //先确认结尾真是个数字再往下看 last[1] —— 这一步不能省: 万一这一行正好以逗号结尾,
    //last 指的就是字符串结尾的 '\0', 直接读 last[1] 就跑到缓冲区外面去了。
    if (*last < '0' || *last > '9') {
        return;
    }
    //后面还要跟个非数字才算数, 否则 "255" 会被当成 "2"、前面的 "50" 会被当成 "5"
    if (last[1] >= '0' && last[1] <= '9') {
        return;
    }
    if (*last == '0') {
        mqtt_st.got = true;
    } else if (*last == '5') {
        mqtt_st.reject = true;
    }
}

//+MQTTSTATE: <状态> —— 注意这套编号和上面的 conn 不是一套, 别混!
//1=正在连接或重连  2=连接成功  3=连接断开
static bool mqttstate_ok(const char *line)
{
    const char *p = find_char(line, ':');
    if (p == NULL) {
        return false;
    }
    p++;
    while (*p == ' ') {
        p++;
    }
    //和 conn_urc 同理: 后面要跟个非数字才算, 否则 "22" 会被当成 "2"。
    //(有效状态只有 1/2/3, 但留这种口子没好处。)注意短路: *p 为 '\0' 时后面的 p[1] 不会读。
    return (*p == '2' && !(p[1] >= '0' && p[1] <= '9'));
}

//---------------------------------------------------------------------
//状态机内部动作
//---------------------------------------------------------------------

static void mqtt_send(const char *cmd)
{
    uart1_send_str(cmd);
    uart1_print_cmd(cmd);
}

//进到某个状态。清掉上一步留下的一切 —— 这一步一定要做, 否则上一步残留的 got 会让
//新状态一步都不等就直接放行。
static void mqtt_enter(mqtt_state_t s)
{
    //级别 1 起: 状态迁移是"正常流程"的骨架, 平时盯的就是这几行。级别 0 不打。
    APP_LOG("[MQTT] -> %s\r\n", mqtt_state_name(s));

    mqtt_st.step      = s;
    mqtt_st.got       = false;
    mqtt_st.resp_seen = false;
    mqtt_st.err_seen  = false;
    mqtt_st.reject    = false;
    mqtt_st.sent_cnt  = 0;
    mqtt_st.sent_at   = 0;

    if (s == MS_READY) {
        //报"有帧才发、最快多快"这件事。**别再写成一个固定周期** —— 那正是这次要改掉的旧行为,
        //写成周期会让人以为"不管有没有数据都得等这么久"。
        APP_LOG("[MQTT] MQTT connected. publish to \"%s\": on new frame only, >=%dms apart, qos=%d\r\n",
                MQTT_TOPIC, MQTT_PUB_MIN_MS, MQTT_PUB_QOS);
        APP_LOG("[MQTT] (payload: n=pub count f=frame ordinal l=len hex -- check broker side)\r\n");

        //发布节奏从现在起算。seq 从 0 开始, 第一条发出去就是 1。
        mqtt_pub.seq         = 0;
        mqtt_pub.sent_at     = 0;
        mqtt_pub.first       = true;    //第一条不等周期, 连上就发
        mqtt_pub.waiting_ack = false;
        mqtt_pub.acked       = false;
        mqtt_pub.ack_mid     = 0;
    }
}

static void mqtt_advance(void)
{
    mqtt_enter((mqtt_state_t)(mqtt_st.step + 1));
}

static void mqtt_fail(const char *why)
{
    //**用 APP_LOG_ERR: 任何级别都打**。上云失败是级别 0 唯一必须留下的东西 ——
    //板子装到现场、日志关掉了, 出事时就靠这两行知道卡在哪一步、为什么。
    //(所以第一行里带 mqtt_state_name(mqtt_st.step): 没它只知道失败了, 不知道败在哪。)
    APP_LOG_ERR("[MQTT] FAIL at %s: %s\r\n", mqtt_state_name(mqtt_st.step), why);
    APP_LOG_ERR("[MQTT] state machine halted, no more retry. Reset to restart.\r\n");
    mqtt_st.step = MS_FAIL;
}


static void mqtt_pub_ack(const char *line)
{
    const char *p = find_char(line, ',');   //第一个逗号后面就是 <mid>
    u32 mid = 0;

    mqtt_pub.waiting_ack = false;
    mqtt_pub.acked       = true;

    if (p == NULL) {
        mqtt_pub.ack_mid = 0;
        return;
    }
    p++;
    //mid 是数字, 遇到逗号(或者行尾)就停。u32 装得下, 不做防溢出判断。
    while (*p >= '0' && *p <= '9') {
        mid = mid * 10 + (u32)(*p - '0');
        p++;
    }
    mqtt_pub.ack_mid = mid;
}

#if SPI_PROTO_MODE

#define MQTT_DOWN_CAP       54

u8 mqtt_pub_busy(void)
{
    return mqtt_raw.pending ? 1 : 0;
}

u8 mqtt_pub_message(const char *topic, const u8 *payload, u16 len, u8 from_bulk)
{
    u16 i;

    if (mqtt_raw.pending || !topic)
        return 0;
    if (!from_bulk && len > SPI_PAYLOAD_MAX)
        return 0;
    if (from_bulk && len > SPI_BULK_MAX)
        return 0;
    if (len && !payload)
        return 0;

    for (i = 0; topic[i] != '\0' && i < SPI_TOPIC_MAX; i++)
        mqtt_raw.topic[i] = topic[i];
    if (topic[i] != '\0')
        return 0;
    mqtt_raw.topic[i] = '\0';

    if (from_bulk) {
        mqtt_raw.ptr = payload;
    } else {
        if (len)
            memcpy(mqtt_raw.small, payload, len);
        mqtt_raw.ptr = mqtt_raw.small;
    }
    mqtt_raw.len = len;
    mqtt_raw.from_bulk = from_bulk;
    mqtt_raw.pending = 1;
    return 1;
}

void mqtt_link_status(u8 *link, u8 *mqtt_up, u8 *rssi, u8 *ber)
{
    u8 step = 0;

    switch (mqtt_st.step) {
    case MS_BOOT:      step = 0; break;
    case MS_SIM:       step = 1; break;
    case MS_REG:       step = 2; break;
    case MS_PDP:       step = 3; break;
    case MS_MQTTCONN:
    case MS_MQTTCHECK: step = 4; break;
    case MS_READY:     step = 5; break;
    case MS_FAIL:      step = 6; break;
    default:           step = 0; break;
    }
    if (link)
        *link = step;
    if (mqtt_up)
        *mqtt_up = (mqtt_st.step == MS_READY) ? 1 : 0;
    if (rssi)
        *rssi = mqtt_rssi;
    if (ber)
        *ber = mqtt_ber;
}

static void mqtt_csq_parse(const char *line)
{
    const char *p = find_char(line, ':');
    u16 rssi = 0;
    u16 ber = 0;

    if (p == NULL)
        return;
    p++;
    while (*p == ' ')
        p++;
    if (*p < '0' || *p > '9')
        return;
    while (*p >= '0' && *p <= '9') {
        rssi = (u16)(rssi * 10 + (u16)(*p - '0'));
        p++;
    }
    if (*p != ',')
        return;
    p++;
    while (*p == ' ')
        p++;
    while (*p >= '0' && *p <= '9') {
        ber = (u16)(ber * 10 + (u16)(*p - '0'));
        p++;
    }
    mqtt_rssi = (rssi > 255) ? 255 : (u8)rssi;
    mqtt_ber = (ber > 255) ? 255 : (u8)ber;
}

static void mqtt_down_capture(const char *line)
{
    u8 buf[MQTT_DOWN_CAP];
    uint16_t n = 0;

    if (spi_mqtt_urc_publish(line, buf, MQTT_DOWN_CAP, &n) != 0)
        return;
    if (n)
        spi_slave_down_push(buf, n);
}

static void mqtt_raw_send(void)
{
    char prefix[96];
    int n;
    const u8 *payload;
    u16 len;

    payload = mqtt_raw.ptr;
    len = mqtt_raw.len;
    mqtt_raw.pending = 0;

    n = snprintf(prefix, sizeof(prefix),
                 "AT+MQTTPUB=0,\"%s\",%d,0,0,%u,\"",
                 mqtt_raw.topic, MQTT_PUB_QOS, (unsigned)len);
    if (n < 0 || n >= (int)sizeof(prefix)) {
        APP_LOG_ERR("[MQTT] PUB raw prefix failed\r\n");
        mqtt_pub.sent_at = co_tick_get();
        return;
    }

    APP_LOG("[MQTT] PUB raw topic=%s len=%u\r\n", mqtt_raw.topic, (unsigned)len);
    uart1_send((const u8 *)prefix, (u16)n);
    if (len && payload)
        uart1_send(payload, len);
    uart1_send_str("\"\r");

    mqtt_pub.sent_at = co_tick_get();
    mqtt_pub.waiting_ack = true;
}

#endif

#if !SPI_PROTO_MODE
static u16 mqtt_hex(const u8 *src, u16 n, char *dst)
{
    static const char hexd[] = "0123456789abcdef";
    u16 i;

    for (i = 0; i < n; i++) {
        *dst++ = hexd[src[i] >> 4];
        *dst++ = hexd[src[i] & 0x0F];
    }

    return (u16)(n * 2);
}


void mqtt_pub_frame(const u8 *buf, u16 len, u32 seq)
{
    u16 n = len;

    if (n > (u16)MQTT_PUB_FRAME_LEN) {
        n = (u16)MQTT_PUB_FRAME_LEN;
    }

    if (n) {
        memcpy(mqtt_frm.buf, buf, n);
    }

    mqtt_frm.n   = n;
    mqtt_frm.len = len;
    mqtt_frm.seq = seq;
    mqtt_frm.has = true;

    //**这就是"收到就上云"的那个开关** —— 下一轮 mqtt_pub_step() 看见它, 只要离上一条
    //够 MQTT_PUB_MIN_MS 就立刻发 —— **不用等任何周期, 现在根本没有周期可等**。
    mqtt_frm.pending = true;
}


static void mqtt_pub_send(void)
{
    
    static char payload[128];
    static char cmd[192];
    int len;

    mqtt_pub.seq++;

   
    mqtt_frm.pending = false;

    if (mqtt_frm.has) {
        int prefix = snprintf(payload, sizeof(payload), "n=%d f=%d l=%d ",
                              (int)mqtt_pub.seq, (int)mqtt_frm.seq, (int)mqtt_frm.len);

        //长度直接取 snprintf 的返回值, 不用再 strlen 一遍。顺带判截断。
        if (prefix < 0 || prefix >= (int)sizeof(payload)) {
            len = -1;
        } else {
            len = prefix + (int)mqtt_hex(mqtt_frm.buf, mqtt_frm.n, payload + prefix);

           
            payload[len] = '\0';

            if (mqtt_frm.n < mqtt_frm.len) {
                payload[len++] = '.';       //截断了 —— 必须留个记号
                payload[len++] = '.';
                payload[len]   = '\0';
            }
        }
    } else {
        
        len = snprintf(payload, sizeof(payload), "n=%d", (int)mqtt_pub.seq);
        if (len < 0 || len >= (int)sizeof(payload)) {
            len = -1;
        }
    }

    if (len > 0) {
       
        if (snprintf(cmd, sizeof(cmd),
                     "AT+MQTTPUB=0,\"%s\",%d,0,0,%d,\"%s\"\r",
                     MQTT_TOPIC, MQTT_PUB_QOS, len, payload) >= (int)sizeof(cmd)) {
            len = -1;
        }
    }

    if (len < 0) {
       
        APP_LOG_ERR("[MQTT] PUB build failed (payload or cmd too long), seq=%d -- skipped\r\n",
                    (int)mqtt_pub.seq);
        mqtt_pub.sent_at = co_tick_get();
        return;
    }

    mqtt_send(cmd);

    mqtt_pub.sent_at     = co_tick_get();
    mqtt_pub.waiting_ack = true;
}
#endif


#if UART1_IPR_SWITCH_EN
#define IPR_WAIT_MS     1000

//0 还没发; 1 等 IPR=目标 的 OK(115200); 2 等 AT 的 OK(目标速率);
//3 等 IPR=115200 的 OK(目标速率); 4 等 AT 的 OK(115200); 5 结束。
static u8 ipr_st;
static u8 ipr_ok;
static u8 ipr_err;
static u32 ipr_uart_baud = UART1_BAUD_DEFAULT;
static u32 boot_wait_at;
static u8  boot_waited;
static u8  boot_fast;

static void ipr_send(const char *cmd, u32 now, u8 next)
{
    ipr_ok = 0;
    ipr_err = 0;
    mqtt_send(cmd);
    mqtt_pub.sent_at = now;
    ipr_st = next;
}

static void ipr_local_baud(u32 baud)
{
    uart1_set_baud(baud);
    at_parser_reset();
    uart1_rx_flush();
    ipr_uart_baud = baud;
    delay_ms(20);
}

//返回 1 表示切换还没做完, 调用方先别发别的 AT。
static u8 ipr_switch_busy(u32 now)
{
    char cmd[24];

    if (ipr_st >= 5)
        return 0;
    if (mqtt_pub.waiting_ack)
        return 1;

    if (ipr_st == 0) {
        printf("[IPR] before: %u, set %u\r\n",
               (unsigned)ipr_uart_baud, (unsigned)UART1_IPR_TARGET);
        snprintf(cmd, sizeof(cmd), "AT+IPR=%u\r", (unsigned)UART1_IPR_TARGET);
        ipr_send(cmd, now, 1);
        return 1;
    }

    if (ipr_st == 1) {
        if (ipr_ok) {
            ipr_local_baud(UART1_IPR_TARGET);
            printf("[IPR] local %u, probe AT\r\n", (unsigned)UART1_IPR_TARGET);
            ipr_send("AT\r", co_tick_get(), 2);
            return 1;
        }
        if (ipr_err || (u32)(now - mqtt_pub.sent_at) >= IPR_WAIT_MS) {
            printf("[IPR] set failed, stay %u\r\n", (unsigned)UART1_BAUD_DEFAULT);
            ipr_st = 5;
            return 0;
        }
        return 1;
    }

    if (ipr_st == 2) {
        if (ipr_ok) {
            printf("[IPR] after: up at %u\r\n", (unsigned)UART1_IPR_TARGET);
            ipr_st = 5;
            return 0;
        }
        if (!ipr_err && (u32)(now - mqtt_pub.sent_at) < IPR_WAIT_MS)
            return 1;
        printf("[IPR] probe fail, revert to %u\r\n", (unsigned)UART1_BAUD_DEFAULT);
        snprintf(cmd, sizeof(cmd), "AT+IPR=%u\r", (unsigned)UART1_BAUD_DEFAULT);
        ipr_send(cmd, now, 3);
        return 1;
    }

    if (ipr_st == 3) {
        if (!ipr_ok && !ipr_err && (u32)(now - mqtt_pub.sent_at) < IPR_WAIT_MS)
            return 1;
        ipr_local_baud(UART1_BAUD_DEFAULT);
        printf("[IPR] local %u, probe AT\r\n", (unsigned)UART1_BAUD_DEFAULT);
        ipr_send("AT\r", co_tick_get(), 4);
        return 1;
    }

    if (ipr_ok) {
        printf("[IPR] after: restored %u\r\n", (unsigned)UART1_BAUD_DEFAULT);
        ipr_st = 5;
        return 0;
    }
    if (!ipr_err && (u32)(now - mqtt_pub.sent_at) < IPR_WAIT_MS)
        return 1;
    printf("[IPR] restore failed, module may stay at %u\r\n",
           (unsigned)UART1_IPR_TARGET);
    ipr_st = 5;
    return 0;
}
#endif

static void mqtt_pub_step(void)
{
    u32 now = co_tick_get();

    //上一条的回执到了 —— 打印放在这儿, 不放 mqtt_pub_ack() 里(理由见那个函数)
    if (mqtt_pub.acked) {
        mqtt_pub.acked = false;
        APP_LOG("[MQTT] PUB n=%d acked, mid=%d\r\n",
                (int)mqtt_pub.seq, (int)mqtt_pub.ack_mid);
    }

   
    if (mqtt_pub.waiting_ack && (u32)(now - mqtt_pub.sent_at) >= MQTT_PUB_ACK_MS) {
     
        APP_LOG_ERR("[MQTT] PUB n=%d: no +MQTTPUB ack within %dms\r\n",
                    (int)mqtt_pub.seq, MQTT_PUB_ACK_MS);
        mqtt_pub.waiting_ack = false;
    }

#if SPI_PROTO_MODE
    if (!mqtt_sub_sent && !mqtt_raw.pending && !mqtt_pub.waiting_ack) {
        mqtt_send("AT+MQTTSUB=0,\"" MQTT_DOWN_TOPIC "\",0\r");
        mqtt_sub_sent = 1;
        mqtt_pub.sent_at = now;
        mqtt_csq_at = now;
        return;
    }
    if (mqtt_raw.pending) {
        if ((u32)(now - mqtt_pub.sent_at) < MQTT_PUB_MIN_MS)
            return;
        mqtt_raw_send();
        return;
    }
    if (!mqtt_pub.waiting_ack && (u32)(now - mqtt_csq_at) >= MQTT_CSQ_MS) {
        mqtt_send("AT+CSQ\r");
        mqtt_csq_at = now;
    }
    return;
#else
    if (mqtt_frm.pending) {
      
        if ((u32)(now - mqtt_pub.sent_at) < MQTT_PUB_MIN_MS) {
            return;
        }
    } else {
        if (!mqtt_pub.first) {
            return;
        }
    }

    mqtt_pub.first = false;

    mqtt_pub_send();
#endif
}


static void mqtt_line_handle(at_line_type_t type, const char *line)
{
#if UART1_IPR_SWITCH_EN
    if (ipr_st >= 1 && ipr_st <= 4 && line != NULL &&
        (type == AT_LINE_OK || type == AT_LINE_ERROR ||
         type == AT_LINE_CME_ERROR || type == AT_LINE_CMS_ERROR ||
         line_has(line, "+IPR:"))) {
        printf("[IPR] %s\r\n", line);
        if (type == AT_LINE_OK)
            ipr_ok = 1;
        else if (type == AT_LINE_ERROR || type == AT_LINE_CME_ERROR ||
                 type == AT_LINE_CMS_ERROR)
            ipr_err = 1;
    }
#endif
    switch (type) {
   
    case AT_LINE_OK:
        if (mqtt_st.step == MS_BOOT) {
            mqtt_st.got = true;
        }
        break;

   
    case AT_LINE_MATREADY:
        if (mqtt_st.step == MS_BOOT) {
            mqtt_st.got = true;
        }
        break;

    case AT_LINE_CPIN:
        if (mqtt_st.step != MS_SIM) {
            break;
        }
        mqtt_st.resp_seen = true;
        if (line_has(line, "READY")) {
            mqtt_st.got = true;
        }
        break;

    case AT_LINE_CEREG:
        if (mqtt_st.step != MS_REG) {
            break;
        }
        mqtt_st.resp_seen = true;
        if (cereg_ok(line)) {
            mqtt_st.got = true;
        }
        break;

    case AT_LINE_MIPCALL:
        if (mqtt_st.step != MS_PDP) {
            break;
        }
        mqtt_st.resp_seen = true;
        if (mipcall_ok(line)) {
            mqtt_st.got = true;
        }
        break;

    case AT_LINE_MQTTURC:
        if (mqtt_st.step != MS_MQTTCONN) {
#if SPI_PROTO_MODE
            if (mqtt_st.step == MS_READY)
                mqtt_down_capture(line);
#endif
            break;
        }
        mqtt_st.resp_seen = true;
        conn_urc(line);
        break;

    //"+MQTTSTATE:"(复核那步的) 和 "+MQTTPUB:"(发布回执) 都归到 AT_LINE_MQTT 这一类 ——
    //解析层是按 "+MQTT" 前缀认的, 分不出这俩。所以这一个 case 里要按"现在在哪一步"分开处理。
    case AT_LINE_CSQ:
#if SPI_PROTO_MODE
        mqtt_csq_parse(line);
#endif
        break;

    case AT_LINE_MQTT:
        if (mqtt_st.step == MS_MQTTCHECK) {
            mqtt_st.resp_seen = true;
            if (mqttstate_ok(line)) {
                mqtt_st.got = true;
            }
        } else if (mqtt_st.step == MS_READY && line_has(line, "+MQTTPUB:")) {
            mqtt_pub_ack(line);
        }
        break;

    //设备侧/网络侧报错。记下来只为把失败原因说得准一点(比如没接天线时 MIPCALL 会回
    //+CME ERROR: 100), 判断本身还是靠超时。
    case AT_LINE_CME_ERROR:
    case AT_LINE_CMS_ERROR:
        mqtt_st.err_seen = true;
        break;

    default:
        break;
    }
}

//---------------------------------------------------------------------
//主循环侧 —— 发送、超时、重试、状态迁移都在这儿
//---------------------------------------------------------------------

void mqtt_task(void)
{
    const mqtt_step_t *sp;
    u32 now;

    //MS_FAIL: 终态, 什么都不做(等复位)
    if (mqtt_st.step == MS_FAIL) {
        return;
    }

    if (mqtt_st.step == MS_READY) {
        mqtt_pub_step();
        return;
    }

    sp = &mqtt_steps[mqtt_st.step];
    now = co_tick_get();

    //第一包 AT 之前先等模组开机。UART1 仍是 115200，不在这里切波特率。
    if (mqtt_st.step == MS_BOOT && mqtt_st.sent_cnt == 0 && !boot_waited) {
        if (boot_wait_at == 0) {
            boot_wait_at = now;
            printf("[MQTT] BOOT wait %ums at %u\r\n",
                   MQTT_BOOT_WAIT_MS, (unsigned)UART1_BAUD_DEFAULT);
            return;
        }
        if ((u32)(now - boot_wait_at) < MQTT_BOOT_WAIT_MS)
            return;
        boot_waited = 1;
        at_parser_reset();
        uart1_rx_flush();
    }

    //这一步还没发过 —— 先发
    if (mqtt_st.sent_cnt == 0) {
        if (mqtt_st.step == MS_BOOT) {
            at_parser_reset();
            uart1_rx_flush();
        }
        mqtt_send(sp->cmd);
        mqtt_st.sent_cnt = 1;
        mqtt_st.sent_at  = now;
        return;
    }

    //条件成立 —— BOOT 的 OK 之后先切波特率，再走下一步
    if (mqtt_st.got) {
#if UART1_IPR_SWITCH_EN
        if (mqtt_st.step == MS_BOOT && ipr_switch_busy(now))
            return;
#endif
        mqtt_advance();
        return;
    }

    //服务器明确拒绝 —— 重试没用, 直接停
    if (mqtt_st.reject) {
        mqtt_fail("server rejected (conn state 5): check protocol version / client id / "
                  "user / password -- this is not a signal problem");
        return;
    }

    //超时
    now = co_tick_get();
    if ((u32)(now - mqtt_st.sent_at) < sp->timeout_ms) {
        return;
    }

    if (mqtt_st.sent_cnt >= sp->send_max) {
#if UART1_IPR_SWITCH_EN
        //只复位了 MCU 时，模组可能还停在上次的 921600。115200 的 AT 会看到杂字节。
        if (mqtt_st.step == MS_BOOT && !boot_fast) {
            boot_fast = 1;
            printf("[IPR] 115200 no OK, try %u\r\n", (unsigned)UART1_IPR_TARGET);
            ipr_local_baud(UART1_IPR_TARGET);
            mqtt_st.sent_cnt = 0;
            mqtt_st.got = false;
            mqtt_st.err_seen = false;
            mqtt_st.resp_seen = false;
            return;
        }
        if (mqtt_st.step == MS_BOOT && boot_fast) {
            printf("[IPR] %u no OK either, back to %u\r\n",
                   (unsigned)UART1_IPR_TARGET, (unsigned)UART1_BAUD_DEFAULT);
            ipr_local_baud(UART1_BAUD_DEFAULT);
        }
#endif
        mqtt_fail(mqtt_st.err_seen ? "out of retries, and +CME/+CMS ERROR was seen"
                                   : "out of retries, expected result never arrived");
        return;
    }

    
    APP_LOG("[MQTT] %s: timeout %dms, resend %d/%d%s\r\n",
            mqtt_state_name(mqtt_st.step), (int)sp->timeout_ms,
            (int)mqtt_st.sent_cnt + 1, (int)sp->send_max,
            mqtt_st.resp_seen ? "" : "  [module never replied]");
    mqtt_send(sp->cmd);
    mqtt_st.sent_cnt++;
    mqtt_st.sent_at = now;
}

//---------------------------------------------------------------------
void mqtt_client_init(void)
{
    //解析层本身, 以及"解析出来的行交给谁"
    uart1_parser_attach();

    uart1_line_hook_set(mqtt_line_handle);

    mqtt_enter(MS_BOOT);
}
