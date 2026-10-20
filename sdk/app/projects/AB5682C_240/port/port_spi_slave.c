#include "include.h"
#include "port_spi_slave.h"

#if SPI_PROTO_MODE
#include "spi_proto.h"
#include "port_pt.h"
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
 * 中断收发字节（proto_rx_byte / proto_commit，放在 .com_text.isr）。
 * STATUS/XFER/BLK_UP/CTRL 仍在主循环 spi_slave_drain() 里做。
 * BLK_DN 在 CS 上升沿的 SRAM 快路里做完：环顶满时主循环会被 UART 拖住，
 * ARM 回复若等 drain，主机的 GO 已经超时发出。
 * 以前 proto_svc / proto_finish 在 Flash，中断一调用就 Halt（IRQ in Flash）。
 * 关中断之后仍在 Flash 里取指会 Halt（GIE-DIS in Flash）。因此凡是
 * GLOBAL_INT_DISABLE 到 GLOBAL_INT_RESTORE 之间要执行的代码，都放在
 * .com_text.spi，并且在恢复中断之后才返回 Flash。快路本身也整段在 SRAM。
 * 回复装进 tx[] 之后拉 PHY_INT，主机应等这根线再开下一帧。DMA 武装期间 INT 保持低。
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
static volatile u8  rx_discard;
static volatile u8  rx_lost;

/* 停等只留上一帧。序号相等就重放这一份，不相等就是新帧。 */
static u8  last_on;
static u16 last_seq;
static u8  last_rep[SPI_FRAME_SIZE];
static u32 session_id;
static u8  idem_pend;
static u8  idem_pend_cmd;
static u16 idem_pend_seq;

static volatile u8 img_mode;
static volatile u8 img_done;
static volatile u8 img_abort;

/* 块异常或外设重置时预装的 0xFF BAD_FRAME。init 里编码，ISR 里只拷贝。 */
static u8 fallback_frm[SPI_FRAME_SIZE];
/* 快路认领到的那一帧。fast_busy 挡住重入，所以不用栈上再放一份。 */
static u8 fast_frm[SPI_FRAME_SIZE];
static spi_frame_t fast_in;
static volatile u8 fast_busy;

AT_SPI
static void proto_arm_int(void)
{
    /* 仅当本帧回复已在 tx[]、且当前不是 DMA。下行非空不能单独拉高。 */
    if (tx_cmd && !pt_dma_active())
        PHY_INT_HIGH();
    else
        PHY_INT_LOW();
}

static void proto_ok(u8 cmd, u16 seq, const u8 *data, u16 len);
static void proto_load(const spi_frame_t *f);
static void proto_mark(u8 cmd, u16 seq, u16 len, u8 err);

void spi_slave_reply(u8 cmd, u16 seq, const u8 *data, u16 len)
{
    proto_ok(cmd, seq, data, len);
}

void spi_slave_reply_err(u16 seq, const u8 *data, u16 len)
{
    spi_frame_t f;
    memset(&f, 0, sizeof f);
    f.version = SPI_VERSION;
    f.cmd = SPI_CMD_ERR;
    f.seq = seq;
    if (len > SPI_PAYLOAD_MAX)
        len = SPI_PAYLOAD_MAX;
    f.len = len;
    if (len && data)
        memcpy(f.data, data, len);
    proto_mark(SPI_CMD_ERR, seq, f.len, data ? data[0] : 0);
    proto_load(&f);
}

/*
 * pr=1 时 sys_irq_init 置 PICCON bit2。GLOBAL_INT_DISABLE 只清 bit0，
 * 挡不住这条 FIQ。改 tx[] / SPI1BUF 前先关 SPI1CON bit7，离开时按原值恢复，
 * 开机尚未开中断时不会在这里被提前打开。
 */
AT_SPI
static u32 spi_byte_irq_mask(void)
{
    u32 ie;

    ie = SPI1CON & BIT(7);
    SPI1CON &= ~BIT(7);
    return ie;
}

AT_SPI
static void spi_byte_irq_unmask(u32 ie)
{
    SPI1CON |= ie;
}

/* 装 tx[] 的时候 SPI 中断正在把 tx[] 移出去。关中断到恢复必须整段留在 SRAM。 */
AT_SPI
static void crit_tx_install(const u8 *src, u8 cmd)
{
    u32 spi_ie;

    GLOBAL_INT_DISABLE();
    spi_ie = spi_byte_irq_mask();
    memcpy(tx, src, SPI_FRAME_SIZE);
    tx_cmd = cmd;
    tx_pos = 0;
    SPI1BUF = tx[0];
    proto_arm_int();
    spi_byte_irq_unmask(spi_ie);
    GLOBAL_INT_RESTORE();
}

AT_SPI
void spi_slave_reply_fast(u8 wire_cmd, u16 seq, const u8 *data, u16 len)
{
    u8 tmp[SPI_FRAME_SIZE];

    if (len > SPI_PAYLOAD_MAX)
        len = SPI_PAYLOAD_MAX;
    if (spi_frame_encode_sram(wire_cmd, seq, data, len, tmp) != 0)
        return;
    crit_tx_install(tmp, wire_cmd);
}

AT_SPI
static void crit_drop(void)
{
    GLOBAL_INT_DISABLE();
    st_drop++;
    GLOBAL_INT_RESTORE();
}

static void idem_save(u8 cmd, u16 seq, const u8 *encoded)
{
    (void)cmd;
    memcpy(last_rep, encoded, SPI_FRAME_SIZE);
    last_seq = seq;
    last_on = 1;
}

static u8 last_replay(u16 seq)
{
    if (!last_on || !spi_seq_is_retry(last_seq, seq))
        return 0;
    crit_tx_install(last_rep, last_rep[3]);
    return 1;
}

/* 这一帧没有另装回复（ARMGO 成功）。把当前 MISO 记成该 seq 的重发内容。 */
AT_SPI
static void last_capture(u16 seq)
{
    u32 spi_ie;

    GLOBAL_INT_DISABLE();
    spi_ie = spi_byte_irq_mask();
    memcpy(last_rep, tx, SPI_FRAME_SIZE);
    last_seq = seq;
    last_on = 1;
    spi_byte_irq_unmask(spi_ie);
    GLOBAL_INT_RESTORE();
}

AT_SPI
static void fast_note_seq(u16 seq)
{
    if (!(last_on && last_seq == seq))
        last_capture(seq);
}

AT_SPI
static void fast_bad(u8 reason, u16 seq)
{
    u8 b[12];
    u32 v;

    b[0] = SPI_ERR_BAD_FRAME;
    b[1] = reason;
    b[2] = 0;
    b[3] = SPI_FRAME_SIZE;
    v = st_short;
    if (v > 0xFFFF)
        v = 0xFFFF;
    b[4] = (u8)(v >> 8);
    b[5] = (u8)v;
    v = st_crc;
    if (v > 0xFFFF)
        v = 0xFFFF;
    b[6] = (u8)(v >> 8);
    b[7] = (u8)v;
    v = st_fmt;
    if (v > 0xFFFF)
        v = 0xFFFF;
    b[8] = (u8)(v >> 8);
    b[9] = (u8)v;
    v = st_drop;
    if (v > 0xFFFF)
        v = 0xFFFF;
    b[10] = (u8)(v >> 8);
    b[11] = (u8)v;
    spi_slave_reply_fast(SPI_CMD_ERR, seq, b, 12);
    fast_note_seq(seq);
}

/* 调用方已经把这一帧从双缓冲拿出来，并且 fast_busy=1。GIE 是开的。 */
AT_SPI
static void fast_dispatch(const u8 *frm)
{
    int dec;
    u8 reason;
    u16 seq;

    dec = spi_frame_decode_sram(frm, &fast_in);
    if (dec != SPI_DEC_OK) {
        if (dec == SPI_DEC_CRC) {
            st_crc++;
            reason = 2;
        } else {
            st_fmt++;
            reason = 3;
        }
        seq = 0;
        if (frm[0] == SPI_MAGIC0 && frm[1] == SPI_MAGIC1 && frm[2] == SPI_VERSION)
            seq = spi_get_be16(frm + 4);
        pt_fast_note_decode(dec);
        log_cmd = 0;
        log_seq = seq;
        log_len = SPI_FRAME_SIZE;
        log_err = reason;
        log_pend = 1;
        fast_bad(reason, seq);
        return;
    }
    if (last_on && last_seq == fast_in.seq) {
        crit_tx_install(last_rep, last_rep[3]);
        return;
    }
    pt_fast_note_decode(SPI_DEC_OK);
    pt_fast_blk_dn(&fast_in);
    fast_note_seq(fast_in.seq);
}

/* 只认领完整的 BLK_DN。其它命令留给 drain。返回 1 表示本帧已独占。 */
AT_SPI
static u8 fast_take_blk(void)
{
    u32 spi_ie;
    u8 idx;
    u16 i;

    spi_ie = spi_byte_irq_mask();
    GLOBAL_INT_DISABLE();
    if (fast_busy || pt_dma_active() || !rx_ready || rx_ready_n != SPI_FRAME_SIZE) {
        GLOBAL_INT_RESTORE();
        spi_byte_irq_unmask(spi_ie);
        return 0;
    }
    idx = rx_ready_idx;
    if (rx_q[idx][3] != SPI_CMD_BLK_DN) {
        GLOBAL_INT_RESTORE();
        spi_byte_irq_unmask(spi_ie);
        return 0;
    }
    for (i = 0; i < SPI_FRAME_SIZE; i++)
        fast_frm[i] = rx_q[idx][i];
    rx_ready = 0;
    fast_busy = 1;
    GLOBAL_INT_RESTORE();
    spi_byte_irq_unmask(spi_ie);
    return 1;
}

AT_SPI
static void spi_slave_fast_blk_dn(void)
{
    u8 n;

    for (n = 0; n < 2; n++) {
        if (fast_busy || pt_dma_active() || !rx_ready)
            return;
        if (!fast_take_blk())
            return;
        fast_dispatch(fast_frm);
        fast_busy = 0;
    }
}

void spi_slave_idem_clear(void)
{
    last_on = 0;
    last_seq = 0;
    idem_pend = 0;
}

u32 spi_slave_session(void)
{
    return session_id;
}

void spi_slave_session_set(u32 id)
{
    session_id = id;
}

/* 新会话的 FLUSH 必须真正执行，即使序号碰巧等于上一帧。 */
static int flush_new_session(const spi_frame_t *in)
{
    u32 sid;

    if (in->cmd != SPI_CMD_CTRL || in->len < 1 || in->data[0] != SPI_CTRL_FLUSH)
        return 0;
    sid = spi_flush_session_id(in->data, in->len);
    return spi_session_is_new(session_id, sid);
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
    if (idem_pend && f->seq == idem_pend_seq)
        idem_save(idem_pend_cmd, idem_pend_seq, tmp);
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
    idem_pend_cmd = cmd;
    idem_pend_seq = seq;
    idem_pend = 1;
    proto_mark(f.cmd, seq, f.len, 0);
    proto_load(&f);
    idem_pend = 0;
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

static u16 sat_u16(u32 v)
{
    if (v > 0xFFFF)
        return 0xFFFF;
    return (u16)v;
}

static void proto_put_be16_local(u8 *p, u16 v)
{
    p[0] = (u8)(v >> 8);
    p[1] = (u8)v;
}

/* 全新组一帧 0xFF BAD_FRAME。不读上一拍的 tx[]，也不记入幂等表。 */
static void proto_bad_frame(u8 reason, u16 wire_n, u16 seq)
{
    spi_frame_t f;

    memset(&f, 0, sizeof f);
    f.version = SPI_VERSION;
    f.cmd = SPI_CMD_ERR;
    f.seq = seq;
    f.len = 12;
    f.data[0] = SPI_ERR_BAD_FRAME;
    f.data[1] = reason;
    proto_put_be16_local(f.data + 2, wire_n);
    proto_put_be16_local(f.data + 4, sat_u16(st_short));
    proto_put_be16_local(f.data + 6, sat_u16(st_crc));
    proto_put_be16_local(f.data + 8, sat_u16(st_fmt));
    proto_put_be16_local(f.data + 10, sat_u16(st_drop));
    idem_pend = 0;
    proto_load(&f);
}

static void proto_put_be16(u8 *p, u32 v)
{
    if (v > 0xFFFF)
        v = 0xFFFF;
    p[0] = (u8)(v >> 8);
    p[1] = (u8)v;
}

/* v1 命令已删除，见 port_pt.c */

static u16 frame_seq_of(const u8 *frm)
{
    if (frm[0] != SPI_MAGIC0 || frm[1] != SPI_MAGIC1 || frm[2] != SPI_VERSION)
        return 0;
    return (u16)((frm[4] << 8) | frm[5]);
}

static void proto_on_frame(const u8 *frm)
{
    spi_frame_t in;
    int dec;
    u8 reason;
    u16 seq;

    dec = spi_frame_decode(frm, &in);
    if (dec != SPI_DEC_OK) {
        if (dec == SPI_DEC_CRC) {
            st_crc++;
            reason = 2;
        } else if (dec == SPI_DEC_LEN) {
            st_fmt++;
            reason = 3;
        } else {
            st_fmt++;
            reason = 3;
        }
        seq = frame_seq_of(frm);
        pt_note_decode(dec);
        proto_mark(0, seq, SPI_FRAME_SIZE, reason);
        proto_bad_frame(reason, SPI_FRAME_SIZE, seq);
        return;
    }

    /* 会话号 0 或与当前不同：不当重发。会话内只看序号相不相等。 */
    if (!flush_new_session(&in) && last_replay(in.seq))
        return;

    pt_note_decode(SPI_DEC_OK);
    idem_pend_cmd = in.cmd;
    idem_pend_seq = in.seq;
    idem_pend = 1;
    if (in.cmd == SPI_CMD_PING)
        proto_ok(SPI_CMD_PING, in.seq, 0, 0);
    else
        pt_on_frame(&in);
    idem_pend = 0;
    if (!(last_on && spi_seq_is_retry(last_seq, in.seq)))
        last_capture(in.seq);
}

static void proto_finish_buf(const u8 *frm, u16 n)
{
    u8 reason;
    u16 seq;

    if (n == 0)
        return;
    if (n != SPI_FRAME_SIZE) {
        if (n < SPI_FRAME_SIZE) {
            st_short++;
            reason = 1;
        } else {
            crit_drop();
            reason = 4;
        }
        seq = 0;
        if (n >= 6)
            seq = frame_seq_of(frm);
        proto_mark(0, seq, n, reason);
        pt_dma_note_bad();
        proto_bad_frame(reason, n, seq);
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
        rx_lost = 1;
        rx_n = 0;
        return;
    }
    rx_ready_n = n;
    rx_ready_idx = rx_fill;
    rx_ready = 1;
    rx_fill ^= 1;
    rx_n = 0;
}

/* 调用方已经关掉 SPI 字节中断。把 MISO 装回一帧完整 BAD_FRAME，PHY_INT 保持低。 */
AT_SPI
static void spi_slave_preload_fallback(void)
{
    memcpy(tx, fallback_frm, SPI_FRAME_SIZE);
    tx_pos = 0;
    tx_cmd = SPI_CMD_ERR;
    SPI1BUF = tx[0];
    PHY_INT_LOW();
}

/* 调用方已经关中断。 */
AT_SPI
void spi_slave_dma_discard_rx(void)
{
    (void)SPI1BUF;
    SPI1CPND = BIT(16);
    rx_n = 0;
    rx_discard = 0;
    spi_slave_preload_fallback();
}

AT_SPI
void spi_slave_hw_reset(void)
{
    GLOBAL_INT_DISABLE();
    (void)spi_byte_irq_mask();
    SPI1DMACNT = 0;
    SPI1CON = 0;
    SPI1CPND = BIT(16);
    (void)SPI1BUF;
    SPI1CPND = BIT(16);
    SPI1CON = BIT(4) | BIT(1) | BIT(0);
    rx_n = 0;
    rx_ready = 0;
    rx_discard = 0;
    rx_lost = 0;
    spi_slave_preload_fallback();
    SPI1CON |= BIT(7);
    GLOBAL_INT_RESTORE();
}

AT(.com_text.isr)
static void proto_rx_byte(void)
{
    u8 b;
    u8 first;
    u16 n;

    b = (u8)SPI1BUF;
    SPI1CPND = BIT(16);
    if (rx_discard) {
        rx_n = 0;
        rx_discard = 0;
        if (SPI_CS_IS_HIGH())
            return;
    }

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
    u32 spi_ie;

    GLOBAL_INT_DISABLE();
    spi_ie = spi_byte_irq_mask();
    if (pt_dma_active()) {
        pt_dma_on_cs(SPI_CS_IS_HIGH() ? 1 : 0, 1);
        spi_byte_irq_unmask(spi_ie);
        GLOBAL_INT_RESTORE();
        return;
    }
    if (img_mode) {
        img_isr_pend();
        if (SPI_CS_IS_HIGH() && !img_done)
            img_abort = 1;
        spi_byte_irq_unmask(spi_ie);
        GLOBAL_INT_RESTORE();
        return;
    }
    if (SPI1CON & BIT(16))
        proto_rx_byte();
    if (SPI_CS_IS_HIGH())
        proto_commit();
    spi_byte_irq_unmask(spi_ie);
    GLOBAL_INT_RESTORE();
    if (rx_ready)
        spi_slave_fast_blk_dn();
}

AT(.com_text.isr) FIQ
void spi_slave_isr(void)
{
    u32 spi_ie;

    spi_ie = spi_byte_irq_mask();
    if (pt_dma_active()) {
        GLOBAL_INT_DISABLE();
        pt_dma_on_cs(SPI_CS_IS_HIGH() ? 1 : 0, 0);
        GLOBAL_INT_RESTORE();
        spi_byte_irq_unmask(spi_ie);
        return;
    }
    if (img_mode) {
        GLOBAL_INT_DISABLE();
        img_isr_pend();
        GLOBAL_INT_RESTORE();
        spi_byte_irq_unmask(spi_ie);
        return;
    }
    if (!(SPI1CON & BIT(16))) {
        spi_byte_irq_unmask(spi_ie);
        if (rx_ready)
            spi_slave_fast_blk_dn();
        return;
    }
    GLOBAL_INT_DISABLE();
    proto_rx_byte();
    if (SPI_CS_IS_HIGH() && rx_n)
        proto_commit();
    GLOBAL_INT_RESTORE();
    spi_byte_irq_unmask(spi_ie);
    if (rx_ready)
        spi_slave_fast_blk_dn();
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

    spi_crc16_sram_init();
    pt_init();
    fast_busy = 0;
    rx_n = 0;
    rx_fill = 0;
    rx_ready = 0;
    rx_ready_idx = 0;
    rx_ready_n = 0;
    tx_cmd = 0;
    st_ok = st_short = st_crc = st_fmt = st_drop = 0;
    rx_discard = 0;
    rx_lost = 0;
    idem_pend = 0;
    last_on = 0;
    last_seq = 0;
    session_id = 0;

    memset(&empty, 0, sizeof(empty));
    empty.version = SPI_VERSION;
    empty.cmd = SPI_CMD_ERR;
    empty.seq = 0;
    empty.len = 12;
    empty.data[0] = SPI_ERR_BAD_FRAME;
    empty.data[1] = 4;
    if (spi_frame_encode(&empty, fallback_frm) != 0)
        memset(fallback_frm, 0, sizeof fallback_frm);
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

u8 spi_slave_frame_pending(void)
{
    return rx_ready;
}

u16 spi_slave_drain(void)
{
    u8 local[SPI_FRAME_SIZE];
    u16 n;
    u16 copy;
    u8 idx;

    /* ISR 没赶上的 BLK_DN 不要排在 UART 后面。 */
    spi_slave_fast_blk_dn();
    pt_poll();
    if (!PHY_RST_IS_HIGH()) {
        printf("PHY_RST low, soft reset\r\n");
        {
            WDT_RST();
        }
    }
    spi_slave_fast_blk_dn();
    if (!crit_peek_rx(&idx, &n)) {
        if (rx_lost) {
            rx_lost = 0;
            proto_bad_frame(4, 0, 0);
        }
        return 0;
    }
    copy = n;
    if (copy > SPI_FRAME_SIZE)
        copy = SPI_FRAME_SIZE;
    /* ready 仍为 1 时中断不会改这一槽。 */
    memcpy(local, rx_q[idx], copy);
    crit_release_rx();

    proto_finish_buf(local, n);
    if (rx_lost) {
        rx_lost = 0;
        proto_bad_frame(4, 0, 0);
    }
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
    static u8 have;
    static u8 last_cmd;
    static u8 last_err;
    static u16 last_seq;
    static u16 last_len;
    static u16 skip;
    static u32 last_ms;
    u8 cmd;
    u8 err;
    u16 seq;
    u16 len;
    u32 now;

    if (!log_pend)
        return;
    cmd = log_cmd;
    seq = log_seq;
    len = log_len;
    err = log_err;
    log_pend = 0;
    /* 正常应答不打：每帧一行约 90 字节，1.5Mbaud 上约 0.6ms，主循环被拖慢，回复来不及装。
       只留解码失败（cmd=0，短帧/CRC/格式）和错误应答（0xFF / err!=0）。 */
    if (cmd != 0 && cmd != SPI_CMD_ERR && err == 0)
        return;
    now = co_tick_get();
    if (have && cmd == last_cmd && seq == last_seq && len == last_len && err == last_err &&
        (u32)(now - last_ms) < 1000) {
        if (skip != 0xFFFF)
            skip++;
        return;
    }
    if (skip) {
        APP_LOG("[SPI] suppressed %u\r\n", (unsigned)skip);
        skip = 0;
    }
    last_cmd = cmd;
    last_err = err;
    last_seq = seq;
    last_len = len;
    have = 1;
    last_ms = now;
    APP_LOG("[SPI] cmd=%02x seq=%u len=%u err=%u ok=%u short=%u crc=%u fmt=%u drop=%u down=%u\r\n",
            (unsigned)cmd, (unsigned)seq, (unsigned)len, (unsigned)err,
            (unsigned)st_ok, (unsigned)st_short, (unsigned)st_crc, (unsigned)st_fmt,
            (unsigned)st_drop, (unsigned)pt_uart_rx_bytes());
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
