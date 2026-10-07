#include "include.h"
#include "port_spi_slave.h"

#if SPI_PROTO_MODE
#include "spi_proto.h"
#include "mqtt_client.h"
#else

//---------------------------------------------------------------------
static const u8 spi_slave_tx[] = { 0xA1, 0xB2, 0xC3, 0xD4 };
#define SPI_SLAVE_TX_LEN    (sizeof(spi_slave_tx) / sizeof(spi_slave_tx[0]))


#define SPI_SLAVE_MAX_FRAME     256

#define SPI_SLAVE_LOG_BYTES     16


#define SPI_SLAVE_POLL_BURST    200


#define SPI_SLAVE_RING_SIZE     512


#define SPI_SLAVE_IRQ_IDLE_MS   1


#if SPI_SLAVE_IRQ_EN
#if SPI_SLAVE_IRQ_PR
#define SPI_SLAVE_ISR_DECL      AT(.com_text.isr) FIQ
#else
#define SPI_SLAVE_ISR_DECL      AT(.com_text.isr)
#endif
#endif

//---------------------------------------------------------------------

static u8  spi_slave_tx_idx;                        //下一个要回的是 spi_slave_tx 里第几个。
                                                    //帧内由 spi_slave_svc() 推进, **帧尾由主循环
                                                    //归零**(见 drain() 里"回包对齐"那段)
static u8  spi_slave_frame[SPI_SLAVE_MAX_FRAME];    //本帧收到的字节(只在主循环里动)
static u32 spi_slave_len;                           //本帧已经攒了几个字节(只在主循环里动)

static u32 spi_slave_frame_cnt;                     //收到的帧数(**累计**, 不清零)
static u32 spi_slave_byte_cnt;                      //收到的字节数(**累计**)。和上一行配对看:
                                                    //字节在涨而帧数不涨 = 切帧坏了, 两个都不涨 = 主机停了
static u32 spi_slave_frame_ovf;                     //超长丢掉了几帧(累计, 不清零)
static u16 spi_slave_last_len;                      //上一帧的长度, 只为了打日志

static u8  spi_slave_cs_low_seen;

static volatile u8  spi_slave_ring[SPI_SLAVE_RING_SIZE];
static volatile u16 spi_slave_ring_w;               //中断写
static volatile u16 spi_slave_ring_r;               //主循环写
static volatile u32 spi_slave_ring_drop;            //环满丢掉的字节数
static u32 spi_slave_realign_skip;                  //"帧尾没对齐上"的次数(累计)。见 drain()


static u32 spi_slave_logged;                        //已经打过的帧数, 和 frame_cnt 比
static u32 spi_slave_log_idle_at;                   //上一次"有帧"的时刻, 用来判"多久没动静了"


static u32 spi_slave_taken;                         //已经交给上云的帧数, 和 frame_cnt 比


static void spi_slave_svc(void)
{
    u8 rx;

    rx = (u8)SPI1BUF;                                       //先读走收到的, 再动别的
    SPI1CPND = BIT(16);                                     //清完成标志

   
    spi_slave_tx_idx++;
    if (spi_slave_tx_idx >= (u8)SPI_SLAVE_TX_LEN) {
        spi_slave_tx_idx = 0;
    }
    SPI1BUF = spi_slave_tx[spi_slave_tx_idx];

  
    if ((u16)(spi_slave_ring_w - spi_slave_ring_r) >= SPI_SLAVE_RING_SIZE) {
        spi_slave_ring_drop++;
    } else {
        spi_slave_ring[spi_slave_ring_w & (SPI_SLAVE_RING_SIZE - 1)] = rx;
       
        spi_slave_ring_w++;
    }
}

#if SPI_SLAVE_IRQ_EN

SPI_SLAVE_ISR_DECL
void spi_slave_isr(void)
{
    
    if (SPI1CON & BIT(16)) {
        spi_slave_svc();
    }
}
#endif  //SPI_SLAVE_IRQ_EN

#if !SPI_SLAVE_IRQ_EN

static u8 spi_slave_poll(void)
{
    if (!(SPI1CON & BIT(16))) {
        return 0;
    }
    spi_slave_svc();
    return 1;
}
#endif  //!SPI_SLAVE_IRQ_EN

//开机调一次。**放在所有入口函数之后** —— 中断版要挂 spi_slave_isr, 它定义在上面。
void spi_slave_init(void)
{
    CLKGAT1 |= BIT(12);                                     //打开 SPI1 时钟, 否则下面寄存器全是死的

    //引脚组和主机一样, 只清 [7:4] 再填, 不动 TMR5PWM/CLKOMAP 那些位。
    FUNCMCON1 = (FUNCMCON1 & ~(0xF << 4)) | SPI1MAP_G5;

    GPIOFFEN |= BIT(3) | BIT(2) | BIT(1);                   //三根 SPI 脚切功能 IO
    GPIOFDE  |= BIT(3) | BIT(2) | BIT(1);                   //F 口 DE 被 bsp_io_init() 清成 0 了
    GPIOFDIR |=  BIT(3);                                    //SCK  入 —— 时钟是主机给的
    GPIOFDIR |=  BIT(2);                                    //DI   入 —— 主机发来的从这根进来
    GPIOFDIR &= ~BIT(1);                                    //DO   出 —— 本机要回的从这根出去
    GPIOFPD  |=  BIT(3) | BIT(2);                           //两根输入给弱下拉, 主机没驱动时电平才是定的

  
    SPI_CS_INIT_IN();

   
    SPI1CON = BIT(4) | BIT(1) | BIT(0);

   
    spi_slave_tx_idx      = 0;
    spi_slave_len         = 0;
    spi_slave_last_len    = 0;
    spi_slave_frame_cnt   = 0;
    spi_slave_byte_cnt    = 0;
    spi_slave_frame_ovf   = 0;
    spi_slave_ring_w      = 0;
    spi_slave_ring_r      = 0;
    spi_slave_ring_drop   = 0;
    spi_slave_cs_low_seen = 0;
    spi_slave_realign_skip = 0;
   
    spi_slave_logged       = 0;
    spi_slave_taken        = 0;
    spi_slave_log_idle_at  = co_tick_get();

   
    SPI1CPND = BIT(16);                     //清掉可能挂着的旧 pending, 否则下面一开中断就立刻进一次
    SPI1BUF = spi_slave_tx[0];

#if SPI_SLAVE_IRQ_EN
  
    sys_irq_init(IRQ_SPI_VECTOR, SPI_SLAVE_IRQ_PR, spi_slave_isr);
    SPI1CON |= BIT(7);
#endif

   
    printf("spi SLAVE: SCK=PF3 MOSI=PF2 MISO=PF1 CS=PE3\r\n");
    printf("funcmcon1=%08x con=%08x reply=%02x%02x%02x%02x\r\n",
           (unsigned)FUNCMCON1, (unsigned)SPI1CON,
           (int)spi_slave_tx[0], (int)spi_slave_tx[1],
           (int)spi_slave_tx[2], (int)spi_slave_tx[3]);
#if SPI_SLAVE_IRQ_EN
    printf("slave mode: IRQ, pr=%d, ring=%d, maxframe=%d\r\n",
           SPI_SLAVE_IRQ_PR, (int)SPI_SLAVE_RING_SIZE, (int)SPI_SLAVE_MAX_FRAME);
#else
    printf("slave mode: POLL, burst=%d, ring=%d, maxframe=%d\r\n",
           (int)SPI_SLAVE_POLL_BURST, (int)SPI_SLAVE_RING_SIZE,
           (int)SPI_SLAVE_MAX_FRAME);
#endif
}


u16 spi_slave_drain(void)
{
    u16 n = 0;
    u8  b;

    //CS 低 = 主机正在发。**这一笔是给"CS 到底接上了没有"留的证据**: 空闲时读到的 cs=1
    //什么都说明不了(空脚被内部上拉也是高), 只有真的见它低过才算数。累计, 不清零。
    if (!SPI_CS_IS_HIGH()) {
        spi_slave_cs_low_seen = 1;
    }

    while (spi_slave_ring_r != spi_slave_ring_w) {
        b = spi_slave_ring[spi_slave_ring_r & (SPI_SLAVE_RING_SIZE - 1)];
        spi_slave_ring_r++;
        n++;

       
        if (spi_slave_len < (u32)SPI_SLAVE_MAX_FRAME) {
            spi_slave_frame[spi_slave_len] = b;
        }
        if (spi_slave_len <= (u32)SPI_SLAVE_MAX_FRAME) {
            spi_slave_len++;
        }
    }

   
    if (spi_slave_len && SPI_CS_IS_HIGH() && (spi_slave_ring_r == spi_slave_ring_w)) {
        if (spi_slave_len > (u32)SPI_SLAVE_MAX_FRAME) {
            spi_slave_frame_ovf++;          //比缓冲还长, 这帧没留下来
        } else {
            spi_slave_frame_cnt++;          //一帧到手, 长度就是 spi_slave_len
        }
        //len 到 SPI_SLAVE_MAX_FRAME+1 就表示"这帧比缓冲还长、已经丢了", 日志里一眼认得出。
        spi_slave_last_len = (u16)spi_slave_len;
        spi_slave_len      = 0;

     
        if (!(SPI1CON & BIT(16))) {
            spi_slave_tx_idx = 0;
            SPI1BUF          = spi_slave_tx[0];     //下一帧的第 1 个字节 = A1
        } else {
            spi_slave_realign_skip++;
        }
    }

   
    spi_slave_byte_cnt += n;

    return n;
}


u16 spi_slave_frame_take(const u8 **buf, u32 *seq)
{
    if (spi_slave_frame_cnt == spi_slave_taken) {
        return 0;
    }

    spi_slave_taken = spi_slave_frame_cnt;
    *buf            = spi_slave_frame;
    *seq            = spi_slave_frame_cnt;

    return spi_slave_last_len;
}


void spi_slave_log(void)
{
    u32 i;                          //扫 rx 用的游标

  
    if (spi_slave_frame_cnt != spi_slave_logged) {
        spi_slave_logged = spi_slave_frame_cnt;

        //游标是这一行自己的, 不是外面哪个循环留下的 —— 从 0 开始扫。
        i = 0;

       
        APP_LOG("[SLAVE] len=%d rx=", (int)spi_slave_last_len);
        while (i < (u32)SPI_SLAVE_LOG_BYTES && i < spi_slave_last_len) {
            APP_LOG("%02x ", (int)spi_slave_frame[i]);
            i++;
        }
        if (spi_slave_last_len > (u32)SPI_SLAVE_LOG_BYTES) {
            APP_LOG(".. ");
        } else if (spi_slave_last_len == 0) {
            //正常到不了这儿(切出一帧时 len 至少是 1)。留着是防"哪天 drain 的判据被
            //改动、放出一个 len=0 的帧进来" —— 那时会打出一行残的, 而不是一行缺的。
            APP_LOG("(none) ");
        }
        APP_LOG("tot=%d byt=%d ovf=%d cs=%d csL=%d drop=%d rs=%d\r\n",
                (int)spi_slave_frame_cnt, (int)spi_slave_byte_cnt,
                (int)spi_slave_frame_ovf,
                (int)SPI_CS_IS_HIGH(), (int)spi_slave_cs_low_seen,
                (int)spi_slave_ring_drop, (int)spi_slave_realign_skip);

        //刚有帧, "还在等"那句的时刻往后推 —— 这样它是"距上一帧多久", 不是"距开机多久"。
        spi_slave_log_idle_at = co_tick_get();
    }
   
    else if ((u32)(co_tick_get() - spi_slave_log_idle_at) >= SPI_SLAVE_IDLE_MS) {
        //+= 而不是 =co_tick_get(): 按整周期推进, 提示的时刻才不会随循环快慢一路往后漂。
        spi_slave_log_idle_at += SPI_SLAVE_IDLE_MS;
        APP_LOG("[SLAVE] (waiting %dms, no frame) tot=%d byt=%d cs=%d csL=%d drop=%d\r\n",
                SPI_SLAVE_IDLE_MS, (int)spi_slave_frame_cnt,
                (int)spi_slave_byte_cnt, (int)SPI_CS_IS_HIGH(),
                (int)spi_slave_cs_low_seen, (int)spi_slave_ring_drop);
    }
}


void spi_slave_test(void)
{
    spi_slave_init();

    while (1) {
#if SPI_SLAVE_IRQ_EN
      
        spi_slave_drain();
        delay_ms(SPI_SLAVE_IRQ_IDLE_MS);
#else
       
        u32 i;
        for (i = 0; i < SPI_SLAVE_POLL_BURST; i++) {
            spi_slave_poll();
        }
        spi_slave_drain();
#endif
        WDT_CLR();

        spi_slave_log();
    }
}
#endif /* SPI_PROTO_MODE == 0, demo echo */

#if SPI_PROTO_MODE

/* 关中断助手必须单独成函数留在 SRAM。同文件里的 Flash 函数会把 static 函数内联进去。 */
#define AT_SPI __attribute__((section(".com_text.spi"), noinline))

/*
 * 中断只收发字节（proto_rx_byte / proto_commit，放在 .com_text.isr）。
 * 校验、命令、MQTT 都在主循环 spi_slave_drain() 里做。
 * 以前 proto_svc / proto_finish 在 Flash，中断一调用就 Halt（IRQ in Flash）。
 * 关中断之后仍在 Flash 里取指会 Halt（GIE-DIS in Flash）。因此凡是
 * GLOBAL_INT_DISABLE 到 GLOBAL_INT_RESTORE 之间要执行的代码，都放在
 * .com_text.spi，并且在恢复中断之后才返回 Flash。
 * 回复装进 tx[] 之后拉 PHY_INT，主机应等这根线再开下一帧。
 */
#define DOWN_SLOTS  2
#define DOWN_BYTES  54

static u8  tx[SPI_FRAME_SIZE];
static u8  rx_q[2][SPI_FRAME_SIZE];
static volatile u8  rx_fill;
static volatile u16 rx_n;
static volatile u8  rx_ready;
static volatile u8  rx_ready_idx;
static volatile u16 rx_ready_n;
static volatile u8  tx_pos;
static volatile u8  tx_cmd;
static volatile u8  cs_irq_ok;

static spi_bulk_asm_t bulk;

static u8  down_q[DOWN_SLOTS][DOWN_BYTES];
static u8  down_len[DOWN_SLOTS];
static u8  down_r;
static u8  down_w;
static u8  down_n;

static u8  cfg_mem[16];
static u8  cfg_len;

static volatile u32 st_ok;
static volatile u32 st_short;
static volatile u32 st_crc;
static volatile u32 st_fmt;
static volatile u32 st_drop;

static volatile u8  log_pend;
static volatile u8  log_cmd;
static volatile u8  log_err;
static volatile u16 log_seq;
static volatile u16 log_len;

#define IMG_TIMEOUT_MS  500

static u8  img_buf[SPI_IMG_MAX + 1];
static u8  img_armed;
static u8  img_id;
static u16 img_len;
static u16 img_crc;
static u16 img_seq;
static volatile u8 img_mode;
static volatile u8 img_done;
static volatile u8 img_abort;
static volatile u8 img_saw_low;
static u32 img_t0;

AT_SPI
static void proto_arm_int(void)
{
    if (tx_cmd || down_n)
        PHY_INT_HIGH();
    else
        PHY_INT_LOW();
}

/* 装 tx[] 的时候 SPI 中断正在把 tx[] 移出去。关中断到恢复必须整段留在 SRAM。 */
AT_SPI
static void crit_tx_install(const u8 *src, u8 cmd)
{
    GLOBAL_INT_DISABLE();
    memcpy(tx, src, SPI_FRAME_SIZE);
    tx_cmd = cmd;
    tx_pos = 0;
    SPI1BUF = tx[0];
    proto_arm_int();
    GLOBAL_INT_RESTORE();
}

AT_SPI
static void crit_drop(void)
{
    GLOBAL_INT_DISABLE();
    st_drop++;
    GLOBAL_INT_RESTORE();
}

AT_SPI
static void crit_rearm_tx(void)
{
    GLOBAL_INT_DISABLE();
    tx_pos = 0;
    SPI1BUF = tx[0];
    proto_arm_int();
    GLOBAL_INT_RESTORE();
}

static void proto_load(const spi_frame_t *f)
{
    spi_frame_t empty;
    u8 tmp[SPI_FRAME_SIZE];
    u8 cmd;

    if (spi_frame_encode(f, tmp) != 0) {
        memset(&empty, 0, sizeof(empty));
        empty.version = SPI_VERSION;
        spi_frame_encode(&empty, tmp);
        cmd = 0;
    } else {
        cmd = f->cmd;
    }
    crit_tx_install(tmp, cmd);
}

static void proto_mark(u8 cmd, u16 seq, u16 len, u8 err)
{
    log_cmd = cmd;
    log_seq = seq;
    log_len = len;
    log_err = err;
    log_pend = 1;
}

static void proto_ok(u8 cmd, u16 seq, const u8 *data, u16 len)
{
    spi_frame_t f;

    memset(&f, 0, sizeof(f));
    f.version = SPI_VERSION;
    f.cmd = (u8)(cmd | SPI_CMD_RSP);
    f.seq = seq;
    if (len > SPI_PAYLOAD_MAX)
        len = SPI_PAYLOAD_MAX;
    f.len = len;
    if (len && data)
        memcpy(f.data, data, len);
    proto_mark(f.cmd, seq, f.len, 0);
    proto_load(&f);
}

static void proto_fail(u16 seq, u8 err)
{
    spi_frame_t f;

    memset(&f, 0, sizeof(f));
    f.version = SPI_VERSION;
    f.cmd = SPI_CMD_ERR;
    f.seq = seq;
    f.len = 1;
    f.data[0] = err;
    proto_mark(SPI_CMD_ERR, seq, 1, err);
    proto_load(&f);
}

static void proto_empty(void)
{
    spi_frame_t f;

    memset(&f, 0, sizeof(f));
    f.version = SPI_VERSION;
    proto_load(&f);
}

static void proto_put_be16(u8 *p, u32 v)
{
    if (v > 0xFFFF)
        v = 0xFFFF;
    p[0] = (u8)(v >> 8);
    p[1] = (u8)v;
}

static void proto_status(u16 seq)
{
    u8 link = 0;
    u8 up = 0;
    u8 rssi = 0xFF;
    u8 ber = 0xFF;
    u8 data[16];

    mqtt_link_status(&link, &up, &rssi, &ber);
    memset(data, 0, sizeof(data));
    data[0] = link;
    data[1] = up;
    data[2] = rssi;
    data[3] = ber;
    proto_put_be16(data + 4, st_ok);
    proto_put_be16(data + 6, st_short);
    proto_put_be16(data + 8, st_crc);
    proto_put_be16(data + 10, st_fmt);
    proto_put_be16(data + 12, st_drop);
    data[14] = down_n;
    data[15] = mqtt_pub_busy() ? 1 : 0;
    proto_ok(SPI_CMD_STATUS, seq, data, sizeof(data));
}

static void proto_publish(const u8 *data, u16 len, u8 from_bulk, u16 seq, u8 req)
{
    char topic[SPI_TOPIC_MAX + 1];
    const u8 *pl = 0;
    u16 plen = 0;
    u8 err = SPI_ERR_PARAM;

    if (mqtt_pub_busy()) {
        proto_fail(seq, SPI_ERR_BUSY);
        return;
    }
    if (spi_pub_parse(data, len, topic, (u16)sizeof(topic), &pl, &plen, &err) != 0) {
        if (from_bulk)
            spi_bulk_asm_release(&bulk);
        proto_fail(seq, err);
        return;
    }
    if (!mqtt_pub_message(topic, pl, plen, from_bulk)) {
        proto_fail(seq, SPI_ERR_BUSY);
        return;
    }
    if (from_bulk)
        bulk.held = 1;
    proto_ok(req, seq, 0, 0);
}

AT_SPI
static void img_hw_byte(void)
{
    img_mode = 0;
    SPI1CON = BIT(4) | BIT(1) | BIT(0);
    SPI1CPND = BIT(16);
    SPI1CON |= BIT(7);
}

AT_SPI
static void crit_img_kick(u16 len)
{
    GLOBAL_INT_DISABLE();
    img_done = 0;
    img_abort = 0;
    img_saw_low = 0;
    img_mode = 1;
    SPI1CON &= ~BIT(7);
    SPI1CPND = BIT(16);
    SPI1CON = BIT(4) | BIT(1) | BIT(0);
    SPI1DMAADR = DMA_ADR(img_buf);
    SPI1DMACNT = len;
    SPI1CON |= BIT(7);
    PHY_INT_HIGH();
    GLOBAL_INT_RESTORE();
}

AT_SPI
static u8 crit_img_take(void)
{
    u8 bad;

    GLOBAL_INT_DISABLE();
    bad = (img_abort && !img_done) ? 1 : 0;
    if (img_done && !img_saw_low)
        bad = 1;
    img_hw_byte();
    GLOBAL_INT_RESTORE();
    return bad;
}

static void img_result(u16 seq, u8 status)
{
    u8 d[4];

    d[0] = status;
    d[1] = img_id;
    d[2] = (u8)(img_len >> 8);
    d[3] = (u8)img_len;
    proto_ok(SPI_CMD_IMG, seq, d, 4);
}

static void img_dma_start(void)
{
    crit_img_kick(img_len);
    img_t0 = co_tick_get();
    proto_mark(SPI_CMD_IMG, img_seq, img_len, 0);
}

static void img_finish(void)
{
    u8 bad;
    u16 got;

    bad = crit_img_take();
    if (bad) {
        crit_drop();
        proto_fail(img_seq, SPI_ERR_IMG);
        return;
    }
    got = spi_crc16(img_buf, img_len);
    if (got != img_crc) {
        st_crc++;
        img_result(img_seq, SPI_IMG_CRC);
        return;
    }
    img_result(img_seq, SPI_IMG_OK);
}

static void img_on_cmd(const spi_frame_t *in)
{
    spi_img_hdr_t h;
    u8 err;
    u8 ack[4];

    if (img_mode) {
        proto_fail(in->seq, SPI_ERR_BUSY);
        return;
    }
    err = SPI_ERR_PARAM;
    if (spi_img_parse(in->data, in->len, &h, &err) != 0) {
        proto_fail(in->seq, err);
        return;
    }
    if (h.sub == SPI_IMG_ARM) {
        img_id = h.id;
        img_len = h.len;
        img_crc = h.crc;
        img_armed = 1;
        ack[0] = SPI_IMG_OK;
        ack[1] = img_id;
        ack[2] = (u8)(img_len >> 8);
        ack[3] = (u8)img_len;
        proto_ok(SPI_CMD_IMG, in->seq, ack, 4);
        return;
    }
    if (!img_armed || h.id != img_id) {
        proto_fail(in->seq, SPI_ERR_PARAM);
        return;
    }
    img_armed = 0;
    img_seq = in->seq;
    img_dma_start();
}

static void proto_on_frame(const u8 *frm)
{
    spi_frame_t in;
    int dec;
    int rc;
    u8 err;
    u8 n;

    if (bulk.held && !mqtt_pub_busy())
        spi_bulk_asm_release(&bulk);

    dec = spi_frame_decode(frm, &in);
    if (dec != SPI_DEC_OK) {
        if (dec == SPI_DEC_CRC)
            st_crc++;
        else
            st_fmt++;
        proto_mark(0, 0, 0, (dec == SPI_DEC_CRC) ? 2 : 3);
        proto_empty();
        return;
    }

    st_ok++;
    switch (in.cmd) {
    case SPI_CMD_PING:
        proto_ok(SPI_CMD_PING, in.seq, 0, 0);
        break;
    case SPI_CMD_STATUS:
        proto_status(in.seq);
        break;
    case SPI_CMD_PUB:
        proto_publish(in.data, in.len, 0, in.seq, SPI_CMD_PUB);
        break;
    case SPI_CMD_CFG:
        n = (in.len > sizeof(cfg_mem)) ? (u8)sizeof(cfg_mem) : (u8)in.len;
        if (n)
            memcpy(cfg_mem, in.data, n);
        cfg_len = n;
        {
            u8 ack[2];
            ack[0] = 0;
            ack[1] = cfg_len;
            proto_ok(SPI_CMD_CFG, in.seq, ack, 2);
        }
        break;
    case SPI_CMD_DOWN:
        if (down_n == 0) {
            proto_ok(SPI_CMD_DOWN, in.seq, 0, 0);
        } else {
            u8 slot = down_r;
            proto_ok(SPI_CMD_DOWN, in.seq, down_q[slot], down_len[slot]);
            down_r = (u8)((down_r + 1) % DOWN_SLOTS);
            down_n--;
        }
        break;
    case SPI_CMD_BULK:
        err = SPI_ERR_BULK;
        rc = spi_bulk_asm_push(&bulk, in.data, in.len, &err);
        if (rc < 0) {
            crit_drop();
            proto_fail(in.seq, err);
            break;
        }
        if (rc == SPI_BULK_DONE) {
            proto_publish(bulk.buf, bulk.len, 1, in.seq, SPI_CMD_BULK);
            break;
        }
        proto_ok(SPI_CMD_BULK, in.seq, 0, 0);
        break;
    case SPI_CMD_IMG:
        img_on_cmd(&in);
        break;
    default:
        proto_fail(in.seq, SPI_ERR_BAD_CMD);
        break;
    }
}

static void proto_finish_buf(const u8 *frm, u16 n)
{
    if (n == 0)
        return;
    if (n != SPI_FRAME_SIZE) {
        if (n < SPI_FRAME_SIZE)
            st_short++;
        else
            crit_drop();
        proto_mark(0, 0, n, (n < SPI_FRAME_SIZE) ? 1 : 4);
        if (tx_pos < SPI_FRAME_SIZE) {
            crit_rearm_tx();
        } else {
            proto_empty();
        }
        return;
    }
    proto_on_frame(frm);
}

AT(.com_text.isr)
static void proto_commit(void)
{
    u16 n;

    n = rx_n;
    if (n == 0)
        return;
    if (rx_ready) {
        st_drop++;
        rx_n = 0;
        return;
    }
    rx_ready_n = n;
    rx_ready_idx = rx_fill;
    rx_ready = 1;
    rx_fill ^= 1;
    rx_n = 0;
}

AT(.com_text.isr)
static void proto_rx_byte(void)
{
    u8 b;
    u8 first;
    u16 n;

    b = (u8)SPI1BUF;
    SPI1CPND = BIT(16);

    n = rx_n;
    first = (n == 0) ? 1 : 0;
    if (n < SPI_FRAME_SIZE)
        rx_q[rx_fill][n] = b;
    if (n < 0xFFFE)
        rx_n = (u16)(n + 1);
    if (first && tx_cmd)
        PHY_INT_LOW();

    if (tx_pos < (SPI_FRAME_SIZE - 1)) {
        tx_pos++;
        SPI1BUF = tx[tx_pos];
    } else {
        if (tx_pos < 0xFF)
            tx_pos++;
        SPI1BUF = 0;
    }

    if (!cs_irq_ok && rx_n == SPI_FRAME_SIZE)
        proto_commit();
}

AT(.com_text.isr)
static void img_isr_pend(void)
{
    if (SPI1CON & BIT(16)) {
        SPI1CPND = BIT(16);
        img_done = 1;
    }
}

AT(.com_text.isr)
static void spi_cs_rise_isr(void)
{
    GLOBAL_INT_DISABLE();
    if (img_mode) {
        img_isr_pend();
        if (SPI_CS_IS_HIGH() && !img_done)
            img_abort = 1;
        GLOBAL_INT_RESTORE();
        return;
    }
    if (SPI1CON & BIT(16))
        proto_rx_byte();
    if (SPI_CS_IS_HIGH())
        proto_commit();
    GLOBAL_INT_RESTORE();
}

AT(.com_text.isr)
void spi_slave_isr(void)
{
    if (img_mode) {
        GLOBAL_INT_DISABLE();
        img_isr_pend();
        GLOBAL_INT_RESTORE();
        return;
    }
    if (!(SPI1CON & BIT(16)))
        return;
    GLOBAL_INT_DISABLE();
    proto_rx_byte();
    if (SPI_CS_IS_HIGH() && rx_n)
        proto_commit();
    GLOBAL_INT_RESTORE();
}

AT_SPI
static u8 crit_down_reserve(u8 *slot)
{
    GLOBAL_INT_DISABLE();
    if (down_n >= DOWN_SLOTS) {
        st_drop++;
        GLOBAL_INT_RESTORE();
        return 0;
    }
    *slot = down_w;
    down_w = (u8)((down_w + 1) % DOWN_SLOTS);
    GLOBAL_INT_RESTORE();
    return 1;
}

AT_SPI
static void crit_down_publish(void)
{
    GLOBAL_INT_DISABLE();
    down_n++;
    PHY_INT_HIGH();
    GLOBAL_INT_RESTORE();
}

AT_SPI
void spi_slave_down_push(const u8 *buf, u16 len)
{
    u8 tmp[DOWN_BYTES];
    u16 n;
    u8 slot;

    if (!buf || len == 0)
        return;
    n = len;
    if (n > DOWN_BYTES)
        n = DOWN_BYTES;
    memcpy(tmp, buf, n);
    if (!crit_down_reserve(&slot))
        return;
    memcpy(down_q[slot], tmp, n);
    down_len[slot] = (u8)n;
    crit_down_publish();
}

void spi_slave_init(void)
{
    spi_frame_t empty;

    CLKGAT1 |= BIT(12);
    FUNCMCON1 = (FUNCMCON1 & ~(0xF << 4)) | SPI1MAP_G5;

    GPIOFFEN |= BIT(3) | BIT(2) | BIT(1);
    GPIOFDE  |= BIT(3) | BIT(2) | BIT(1);
    GPIOFDIR |=  BIT(3);
    GPIOFDIR |=  BIT(2);
    GPIOFDIR &= ~BIT(1);
    GPIOFPD  |=  BIT(3) | BIT(2);

    SPI_CS_INIT_IN();
    PHY_INT_INIT();
    PHY_RST_INIT();

    SPI1CON = BIT(4) | BIT(1) | BIT(0);

    memset(&bulk, 0, sizeof(bulk));
    rx_n = 0;
    rx_fill = 0;
    rx_ready = 0;
    rx_ready_idx = 0;
    rx_ready_n = 0;
    tx_cmd = 0;
    st_ok = st_short = st_crc = st_fmt = st_drop = 0;
    down_r = down_w = down_n = 0;

    memset(&empty, 0, sizeof(empty));
    empty.version = SPI_VERSION;
    proto_load(&empty);

    SPI1CPND = BIT(16);
    sys_irq_init(IRQ_SPI_VECTOR, SPI_SLAVE_IRQ_PR, spi_slave_isr);
    SPI1CON |= BIT(7);

    cs_irq_ok = extab_user_isr_set(IO_PE3, RISE_EDGE, IOUD_SEL_PU, spi_cs_rise_isr) ? 1 : 0;

    printf("spi SLAVE proto: SCK=PF3 MOSI=PF2 MISO=PF1 CS=PE3 INT=PB5 RST=PA4\r\n");
    printf("frame=64 mode=%d cs_irq=%d\r\n", SPI_PROTO_MODE, (int)cs_irq_ok);
}

AT_SPI
static u8 crit_peek_rx(u8 *idx, u16 *n_out)
{
    GLOBAL_INT_DISABLE();
    if (!rx_ready) {
        GLOBAL_INT_RESTORE();
        return 0;
    }
    *idx = rx_ready_idx;
    *n_out = rx_ready_n;
    GLOBAL_INT_RESTORE();
    return 1;
}

AT_SPI
static void crit_release_rx(void)
{
    GLOBAL_INT_DISABLE();
    rx_ready = 0;
    GLOBAL_INT_RESTORE();
}

u16 spi_slave_drain(void)
{
    u8 local[SPI_FRAME_SIZE];
    u16 n;
    u16 copy;
    u8 idx;

    if (!PHY_RST_IS_HIGH()) {
        printf("PHY_RST low, soft reset\r\n");
        WDT_RST();
    }
    if (img_mode) {
        if (!SPI_CS_IS_HIGH())
            img_saw_low = 1;
        if (!img_done && !img_abort &&
            (u32)(co_tick_get() - img_t0) >= IMG_TIMEOUT_MS)
            img_abort = 1;
        if (img_done || img_abort) {
            img_finish();
            return 1;
        }
        return 0;
    }
    if (!crit_peek_rx(&idx, &n))
        return 0;
    copy = n;
    if (copy > SPI_FRAME_SIZE)
        copy = SPI_FRAME_SIZE;
    /* ready 仍为 1 时中断不会改这一槽。 */
    memcpy(local, rx_q[idx], copy);
    crit_release_rx();

    proto_finish_buf(local, n);
    return 1;
}

u16 spi_slave_frame_take(const u8 **buf, u32 *seq)
{
    (void)buf;
    (void)seq;
    return 0;
}

void spi_slave_log(void)
{
    if (!log_pend)
        return;
    log_pend = 0;
    APP_LOG("[SPI] cmd=%02x seq=%u len=%u err=%u ok=%u short=%u crc=%u fmt=%u drop=%u down=%u\r\n",
            (unsigned)log_cmd, (unsigned)log_seq, (unsigned)log_len, (unsigned)log_err,
            (unsigned)st_ok, (unsigned)st_short, (unsigned)st_crc, (unsigned)st_fmt,
            (unsigned)st_drop, (unsigned)down_n);
}

void spi_slave_test(void)
{
    spi_slave_init();
    while (1) {
        spi_slave_drain();
        delay_ms(1);
        WDT_CLR();
        spi_slave_log();
    }
}

#endif /* SPI_PROTO_MODE */
