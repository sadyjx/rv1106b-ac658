#include "port_pt.h"
#include "port_spi_slave.h"
#include "port_uart1.h"

/* 下行环放 .disp（NOLOAD）。SRAM 余量是主栈，环不进 .bss，扩环不吃 remain。
   GUI_EN=0 时 .disp.* 被丢掉，60KB 显示 RAM 只被上下行环占用。
   上行 16KB。下行物理缓冲 32KB：16+32=48KB / 60KB，再大的 2 次幂放不下。
   索引是自由递增的 u16，下标用 PT_RX_MASK，物理大小必须是 2 的幂。
   65536 只能被 2 的幂整除，所以不能改成 24KB / 40KB。
   spi_flow 的 ack / 窗口用 int16_t 距离。两个游标相差正好 32768 时，
   这个距离会变成 -32768，ACK 和窗口判断会反。可用字节因此停在 32767，
   物理缓冲仍是 32768，永远留 1 字节。40KB 整段仍装不下，主机必须边到边抽。
   DMA 写 SRAM 里的 dn_bounce。一块尽量装下一整包 MIPRD（4096 正文加帧头），
   所以中转是 4224 而不是 2048。仍在 .bss，不进 .disp 环。
   spi_blk_dn_dma_len 把长度收成 32 的倍数，4224 能让一次 DMA 到 4192。
   STATUS [11..12] 写的是可用容量 PT_RX_CAP（32767），主机门闩按这个值算空闲。 */
#define PT_RX_SIZE      32768
#define PT_RX_MASK      (PT_RX_SIZE - 1)
#define PT_RX_CAP       (PT_RX_SIZE - 1)
_Static_assert((PT_RX_SIZE & (PT_RX_SIZE - 1)) == 0, "PT_RX_SIZE must be power of two");
_Static_assert(PT_RX_CAP == 32767, "usable cap must stay inside the signed window");
_Static_assert(PT_RX_CAP < PT_RX_SIZE, "leave one byte so occupancy never reaches 32768");
#define PT_DN_BOUNCE    4224
_Static_assert(PT_DN_BOUNCE > 4096, "dn_bounce must cover one 4096 MIPRD");
_Static_assert(PT_DN_BOUNCE < 8192, "dn_bounce eats the main stack");
/* 1 也是同一条字节管。代传参数未定，见 docs/softap-4g-whitelist-proxy.md。 */
_Static_assert(PT_SOFTAP_PROXY == 0 || PT_SOFTAP_PROXY == 1,
               "PT_SOFTAP_PROXY is 0 (ship) or 1 (reserved, same byte pipe)");
/* 上行环 16KB。SRAM 余量是主栈（约 0xF64），再加大 BSS 会吃栈。
   环放 .disp（显示 RAM，CPU 可读写）。SPI1 只有一个 DMA 地址，
   主机一次 CS 把整块打完，不能在主循环里再踢第二段 DMA，所以
   DMA 先写入下面的 SRAM 中转，CRC 通过后才拆进环（可跨尾）。 */
#define PT_TX_CAP       16384
#define PT_TX_MASK      (PT_TX_CAP - 1)
#define PT_TX_BOUNCE    2048
#define PT_BOOT_MS      4000
#define PT_HS_RETRY_MS  1000
#define PT_DMA_MS       500
#define PT_CS_LOW_MS    100
/* GO 之后 CS 仍是高。这么久还没见到本块的 CS 下降，才中止。 */
#define PT_DMA_START_MS 100
#define PT_SPI_IDLE_MS  20
#define PT_BAD_MAX      8

/* 单调时基。co_tick_get() 用蓝牙时钟（28 位、312.5 us 一跳），返回的毫秒数在
   2^28 x 0.3125 = 83886080 ms（约 23.3 h；这块板上 658 的钟慢约 7.7%，按真实时间约 25.2 h）
   回绕到 0，不是 u32 的 49.7 天。直接拿它算 (u32)(now - t0)，回绕那一刻差值会变成接近 2^32
   的数，超时全部误判；STATUS 的开机秒数也会归零，主机看到开机时长倒退就当 658 重启了、去复位它
   （4G 断 10~15 s）。pt_ms() 把它接成单调的毫秒数：每次累加和上次读数的差，读数变小就当回绕，
   补上 PT_TICK_WRAP_MS。结果是 u32，约 49.7 天才回绕，(u32) 减法在那里本来就对。
   和 co_tick_get 一样在 Flash，只在主循环里调（中断里不能调，也不能并发调），
   两次调用的间隔远小于 23 h。 */
#define PT_TICK_WRAP_MS 83886080u
static u32 tick_raw_last;
static u32 tick_ms;
static u32 tick_ms_wraps;   /* tick_ms 的 u32 回绕次数，只给开机秒数用 */

u32 pt_ms(void)
{
    u32 raw = co_tick_get();
    u32 d;
    u32 next;

    if (raw >= tick_raw_last)
        d = raw - tick_raw_last;
    else    /* 回绕。上次读数若已超过假定的回绕点，就只按 raw 算，最多少计这一小段。 */
        d = raw + (tick_raw_last < PT_TICK_WRAP_MS ? PT_TICK_WRAP_MS - tick_raw_last : 0u);
    tick_raw_last = raw;
    next = tick_ms + d;
    if (next < tick_ms)
        tick_ms_wraps++;
    tick_ms = next;
    return next;
}

/* 开机秒数（STATUS 的 uptime_s）。用 64 位，不随 tick_ms 的 49.7 天回绕。 */
u32 pt_uptime_s(void)
{
    u32 lo = pt_ms();
    u64 ms = ((u64)tick_ms_wraps << 32) | lo;
    return (u32)(ms / 1000u);
}
#define PT_HINT_DEF     256
#define PT_UART_BUDGET  256
#define PT_UART_IDLE_MS 8
#define RX_DN_IDX_INVALID 0xFFFFu

#define AT_SPI __attribute__((section(".com_text.spi"), noinline))
#define AT_ISR __attribute__((section(".com_text.isr"), noinline))

/* 链接脚本绝对符号，地址就是数值。和 print_comm_info 同一算法。 */
extern u32 __sram_size, __comm_size, __bss_size;

AT_SPI
static void dma_hw_byte(void);

static u8  rx_mem[PT_RX_SIZE] AT(.pt.rxring);
static u8  dn_bounce[PT_DN_BOUNCE] __attribute__((aligned(4)));
static u8  tx_bounce[PT_TX_BOUNCE] __attribute__((aligned(4)));
static u8  tx_mem[PT_TX_CAP] AT(.pt.txring);
static volatile u16 rx_w;
static volatile u16 rx_r;
/* finish_dma emit 后的下一字节物理下标；ARM 优先用它，避免 rx_base/rx_r 与 rx_next 短暂错位。 */
static u16 rx_dn_phys = RX_DN_IDX_INVALID;
/* 这一块 ARM 已经按 dn_arm_off/dn_arm_pos 抄进 dn_bounce。GO 之前和 DMA 期间
   XFER 不能再把这段从环里发出去，否则 finish 按 dma_len 再提交会跳过缝。 */
static u8  dn_armed;
static u8  dn_arm_valid;
static u16 dn_arm_pos;
static u16 dn_arm_off;
static u8  dn_arm_wait;
static u32 dn_arm_t0;
/* BLK_DN 诊断环（仅记录，不改数据路径）。 */
typedef struct {
    u16 rx_r;
    u16 rx_w;
    u16 rx_base;
    u16 rx_next;
    u16 rx_ack;
    u16 rx_unsent;
    u16 ring_used;
    u16 arm_idx;
    u16 rx_dn_phys_snap;
    u16 rx_idx_u16;
    u8  idx_use_dn;
    u8  idx_match;
    u16 blen;
    u16 arm_crc;
    u16 emit_start;
    u16 emit_len;
} pt_dn_diag_t;
static pt_dn_diag_t dn_diag[SPI_DN_DIAG_SLOTS];
static u8 dn_diag_head;
static u8 dn_diag_count;
static u16 dn_last_emit_start;
static u16 dn_last_emit_len;
static volatile u32 uart_rx_bytes;
static volatile u32 uart_isr_n;
static volatile u32 uart_poll_n;
static u8  uart_raw[8];
static u8  uart_raw_n;
static u8  modem_pwr_once;
static u16 tx_w;
static u16 tx_commit;
static u16 tx_uart;

static spi_flow_t flow;
static u8  flags;
static u8  modem_state;
static u32 uart_baud;
static u16 blk_hint = PT_HINT_DEF;
/* c_uart：一片里读到的最大字节数，经 STATUS 的 uart_err 带出来。
   c_uart_cap：片数预算用尽且 bit9 仍置的次数，STATUS [48..49]。
   c_uart_slices：一次排干实际走过的最大片数，STATUS [52]。 */
static u16 c_ok, c_size, c_crc, c_fmt, c_rx_drop, c_uart, c_uart_cap;
static u8  c_uart_slices;
static u16 c_blk_ok, c_blk_fail, c_rewind, c_hs_fail;
static u16 c_spi_reset, c_blk_abort;
static u32 boot_at;

/* XFER / BLK_DN 下行流水诊断环（只记录，不改数据路径），CTRL sub 10 读。
   kind 1=XFER 已处理 3=BLK_DN ARM 4=BLK_DN DMA 发完 5=FLUSH 清 RX。
   fl bit0 回退 bit1 BLK_DN 从 ack 重启 bit2 偏移错 bit3 ack!=处理前 rx_next bit4 带数据。
   next1：XFER/ARM 为处理 ack 之后、发数据之前的 rx_next（即本帧 rx_off）；DMA 发完为发完后的 rx_next。
   内容不变的空闲 XFER 并进上一条（rep 计数），40 条才能盖住几秒的卡顿。 */
#define XD_SLOTS 40
typedef struct {
    u16 seq;
    u16 ack;
    u16 base0;
    u16 next0;
    u16 next1;
    u16 e1;
    u16 e2;
    u16 end;
    u16 rep;
    u16 n;
    u8  hist;
    u8  kind;
    u8  fl;
    u8  pad;
} pt_xd_t;
static pt_xd_t xd[XD_SLOTS];
static u8  xd_head;
static u8  xd_count;
static u16 xd_total;

AT_SPI
static void xd_push(u8 kind, u16 seq, u16 ack, u16 base0, u16 next0, u16 next1, u16 e1, u16 e2, u8 hist, u8 fl,
                    u16 n)
{
    pt_xd_t *e;

    xd_total++;
    if (kind == 1 && n == 0 && !(fl & 1) && xd_count) {
        e = &xd[(u8)((xd_head + XD_SLOTS - 1) % XD_SLOTS)];
        if (e->kind == 1 && e->n == 0 && e->ack == ack && e->next0 == next0 && e->next1 == next1 &&
            e->end == flow.rx_end && e->fl == fl && e->hist == hist) {
            if (e->rep != 0xFFFF)
                e->rep++;
            e->seq = seq;
            return;
        }
    }
    e        = &xd[xd_head];
    e->seq   = seq;
    e->ack   = ack;
    e->base0 = base0;
    e->next0 = next0;
    e->next1 = next1;
    e->e1    = e1;
    e->e2    = e2;
    e->end   = flow.rx_end;
    e->rep   = 0;
    e->n     = n;
    e->hist  = hist;
    e->kind  = kind;
    e->fl    = fl;
    e->pad   = 0;
    xd_head  = (u8)((xd_head + 1) % XD_SLOTS);
    if (xd_count < XD_SLOTS)
        xd_count++;
}

static void xd_fill(const pt_xd_t *e, u8 *o)
{
    spi_put_be16(o + 0, e->seq);
    spi_put_be16(o + 2, e->ack);
    spi_put_be16(o + 4, e->base0);
    spi_put_be16(o + 6, e->next0);
    spi_put_be16(o + 8, e->next1);
    spi_put_be16(o + 10, e->e1);
    spi_put_be16(o + 12, e->e2);
    spi_put_be16(o + 14, e->end);
    spi_put_be16(o + 16, e->rep);
    spi_put_be16(o + 18, e->n);
    o[20] = e->hist;
    o[21] = e->kind;
    o[22] = e->fl;
    o[23] = 0;
}

static volatile u8 dma_on;
static volatile u8 dma_done;
static volatile u8 dma_abort;
/* 1：本块开始之后 CS 已抬高且 DMA 收完。2：开始之后 CS 已抬高但没收完，或超时。 */
static volatile u8 dma_exit;
/* 已经见过本块 CS 下降，或 SPI1DMACNT 比写入值小。GO 后的空闲高电平不算。 */
static volatile u8 dma_started;
static volatile u16 dma_prog;
static volatile u8 dma_cnt_ok;
static u8  dma_dir;
static u8  dma_id;
static u16 dma_len;
static u16 dma_crc;
static u16 dma_seq;
static u8 *dma_ptr;
static u32 dma_t0;
/* 1：GO 在快路里武装了 DMA，时基还没盖上。盖上之前不能用旧的 dma_t0 判超时。 */
static volatile u8 dma_t0_pend;
static u8  armed;
static u8  arm_id;
static u16 arm_len;
static u16 arm_crc;
static u8  prev_id;
static u8  prev_st = SPI_BLK_ST_NONE;
static u8  hs_ok;
static u8  hs_step;
static u32 hs_at;
static u8  baud_pending;
static u32 baud_target;
static u8  cs_hold;
static u8  cs_fired;
static u32 cs_t0;
static u8  cs_idle_mark;
static u32 cs_idle_t0;
static u8  bad_n;
static u8  reset_req;
static u8  go_up_on;
static u16 go_up_seq;
static u8  go_dn_on;
static u16 go_dn_seq;
static u16 dma_hold;
static u8  ring_gen;
static u8  dma_gen;

#if PT_BLK_DN_PAD
static u8 dn_pad_mem[PT_RX_SIZE];
#endif

static u16 tx_used(void)
{
    return (u16)(tx_commit - tx_uart);
}

static u16 tx_free(void)
{
    u16 used = tx_used();
    used = (u16)(used + dma_hold);
    if (used >= PT_TX_CAP)
        return 0;
    return (u16)(PT_TX_CAP - used);
}

static void tx_put(const u8 *p, u16 n)
{
    u16 i;
    for (i = 0; i < n; i++)
        tx_mem[(tx_w + i) & PT_TX_MASK] = p[i];
    tx_w = (u16)(tx_w + n);
    tx_commit = tx_w;
}

/* CRC 已经通过。按环尾 / 环头两段写入，不碰 tx_commit。 */
static void tx_copy_wrap(const u8 *p, u16 n)
{
    u16 idx = (u16)(tx_commit & PT_TX_MASK);
    u16 tail = (u16)(PT_TX_CAP - idx);

    if (n <= tail) {
        memcpy(tx_mem + idx, p, n);
        return;
    }
    memcpy(tx_mem + idx, p, tail);
    memcpy(tx_mem, p + tail, (size_t)(n - tail));
}

/* 硬件 FIFO 大约 16 字节，不是更深：旧的 +16 就是提前清 CPND 时整段留在缓冲里。
   cb422a15 上 uart_err 峰值刚好 16，uart_cap=3746：一片读满后 bit9 仍置。
   921600 一个字节约 11µs，读完 16 字节的过程里又会进来新的，所以不是 bit9 粘死
   （粘死的话每次非空排干都会触顶，前 3620 字节目也不会是齐的）。
   一片 16。bit9 还在就再来一片，最多 4 片（64 字节）。片与片之间若 CS 已拉低就停，
   避免抄环排干盖过主机已经开始的下一帧。bit9 落到再由 uart1_poll_rx_cap 写一次 CPND。
   预算用尽且 bit9 仍置才计 c_uart_cap。DMA 字节中断不走这里。 */
#define PT_UART_SLICE      16
#define PT_UART_SLICE_MAX  4
#define PT_SPI_UART_DMA_CAP 1

/* 溢出发生时 CPU 在哪。0 空闲，1 SPI DMA，2 抄环，3 CRC。
   UART 中断里只加计数、抄游标，不调 pt_ms（它和 co_tick_get 都在 Flash）。 */
#define PT_PH_IDLE  0
#define PT_PH_DMA   1
#define PT_PH_COPY  2
#define PT_PH_CRC   3
#define PT_WL_N     16

static volatile u8 pt_phase;
static u16 c_drop_ph[4];
static u16 c_ucap_ph[4];
static u16 peak_used, peak_unsent;
static u8  fd_valid, fd_phase, fd_tick_pend;
static u32 fd_tick;
static u16 fd_rx_w, fd_rx_r, fd_base, fd_next, fd_end, fd_blk;
static u8  fu_valid, fu_phase, fu_tick_pend;
static u32 fu_tick;
static u16 fu_rx_w, fu_rx_r, fu_base, fu_next, fu_end, fu_blk;

typedef struct {
    u32 tick;
    u16 rx_w;
    u16 rx_r;
    u16 rx_base;
    u16 rx_next;
    u16 rx_end;
    u8  phase;
    u8  kind;
} pt_wl_t;

static pt_wl_t wl[PT_WL_N];
static u8 wl_head, wl_count;
static u32 wl_last;

static void ovf_clear(void)
{
    u8 i;

    pt_phase = PT_PH_IDLE;
    for (i = 0; i < 4; i++) {
        c_drop_ph[i] = 0;
        c_ucap_ph[i] = 0;
    }
    peak_used = peak_unsent = 0;
    fd_valid = fd_phase = fd_tick_pend = 0;
    fd_tick = 0;
    fd_rx_w = fd_rx_r = fd_base = fd_next = fd_end = fd_blk = 0;
    fu_valid = fu_phase = fu_tick_pend = 0;
    fu_tick = 0;
    fu_rx_w = fu_rx_r = fu_base = fu_next = fu_end = fu_blk = 0;
    wl_head = wl_count = 0;
    wl_last = 0;
}

static void wl_push(u32 tick, u8 phase, u8 kind)
{
    pt_wl_t *e;

    e = &wl[wl_head];
    e->tick = tick;
    e->rx_w = rx_w;
    e->rx_r = rx_r;
    e->rx_base = flow.rx_base;
    e->rx_next = flow.rx_next;
    e->rx_end = flow.rx_end;
    e->phase = phase;
    e->kind = kind;
    wl_head = (u8)((wl_head + 1) % PT_WL_N);
    if (wl_count < PT_WL_N)
        wl_count++;
}

AT_ISR
static void dma_cs_finish(u8 cs_high);

AT_ISR
static void spi_uart_drain_one(void)
{
    u8 n;

    n = uart1_poll_rx_cap(PT_SPI_UART_DMA_CAP);
    if (n > c_uart)
        c_uart = n;
}

/* 预算用尽且 bit9 仍置：交给 uart1_rx_clear_sticky。计数不是 0 它不会 CRXPND。 */
#define PT_UART_DRAIN_MAX  2

/* stop_on_cs：抄环/CRC 在 SPI FIQ 里。CS 已经再次拉低就不要再排，把 CPU 还给从机。 */
AT_ISR
static void spi_uart_drain_slices(u8 stop_on_cs)
{
    u8 slice;
    u8 used;
    u8 n;

    used = 0;
    for (slice = 0; slice < PT_UART_DRAIN_MAX; slice++) {
        if (slice != 0 && stop_on_cs) {
            if (dma_on)
                dma_cs_finish(SPI_CS_IS_HIGH() ? 1 : 0);
            if (!SPI_CS_IS_HIGH())
                break;
        }
        if (!(UART1CON & BIT(9)) && ((UART1CON >> 11) & 7) == 0)
            break;
        n = uart1_poll_rx_cap(PT_UART_SLICE);
        used++;
        if (n > c_uart)
            c_uart = n;
        if (n < PT_UART_SLICE || !(UART1CON & BIT(9)))
            break;
    }
    if (used > c_uart_slices)
        c_uart_slices = used;
    if (used == PT_UART_DRAIN_MAX && (UART1CON & BIT(9))) {
        u8 ph = pt_phase;
        uart1_rx_clear_sticky();
        if (ph > PT_PH_CRC)
            ph = PT_PH_IDLE;
        if (c_uart_cap != 0xFFFF)
            c_uart_cap++;
        if (c_ucap_ph[ph] != 0xFFFF)
            c_ucap_ph[ph]++;
        if (!fu_valid) {
            fu_valid = 1;
            fu_phase = ph;
            fu_tick_pend = 1;
            fu_rx_w = rx_w;
            fu_rx_r = rx_r;
            fu_base = flow.rx_base;
            fu_next = flow.rx_next;
            fu_end = flow.rx_end;
            fu_blk = c_blk_ok;
        }
    }
}

/* pos / snap_w / snap_r 都是自由递增的 u16。start 不在 [snap_r, snap_w] 时返回 0。 */
AT_SPI
static u16 dn_unread(u32 pos, u16 snap_w, u16 snap_r)
{
    u16 start = (u16)pos;
    u16 span = (u16)(snap_w - snap_r);

    if ((u16)(start - snap_r) > span)
        return 0;
    return (u16)(snap_w - start);
}

/* 一片 16 字节，和 UART FIFO 一样长。片间排干，排干时相位是空闲。
   下标碰到快照写指针就停。抄的过程里新进来的字节留给下一块。
   ARM 在 SPI FIQ 里跑，UART IRQ 进不来。保持寄存器/FIFO 要在每个字节之后排，
   否则一次长 MIPRD 跨多块 BLK_DN 时，缝上丢掉的几十个字节会把后面的
   CRLF OK CRLF / +MIPURC 提前挤进声明长度。主机 CRC 对的是 bounce，缺口在抄环时已经在。 */
AT_SPI
static u16 dn_copy_slice(u8 *dst, u32 pos, u16 n, u16 snap_w, u16 snap_r)
{
    u16 i;
    u16 lim;

    lim = dn_unread(pos, snap_w, snap_r);
    if (n > lim)
        n = lim;
    if (n > PT_UART_SLICE)
        n = PT_UART_SLICE;
    pt_phase = PT_PH_COPY;
    for (i = 0; i < n; i++) {
        u16 at = (u16)((u16)pos + i);
        if ((u16)(at - snap_r) >= (u16)(snap_w - snap_r))
            break;
        dst[i] = rx_mem[(pos + i) & PT_RX_MASK];
        (void)uart1_poll_rx_cap(1);
    }
    pt_phase = PT_PH_IDLE;
    spi_uart_drain_slices(1);
    return i;
}

/* 边抄边算 CRC。每片 16 字节：抄、CRC、排干。没有第二趟整段 CRC。 */
AT_SPI
static u16 dn_copy_crc(u8 *dst, u32 pos, u16 n, u16 snap_w, u16 snap_r, u16 *crc)
{
    u16 done = 0;
    u16 c = *crc;
    u16 lim = dn_unread(pos, snap_w, snap_r);

    if (n > lim)
        n = lim;
    pt_phase = PT_PH_IDLE;
    spi_uart_drain_slices(1);
    while (done < n) {
        u16 chunk = (u16)(n - done);
        u16 got;
        if (chunk > PT_UART_SLICE)
            chunk = PT_UART_SLICE;
        got = dn_copy_slice(dst + done, pos + done, chunk, snap_w, snap_r);
        if (!got)
            break;
        pt_phase = PT_PH_CRC;
        c = spi_crc16_sram(c, dst + done, got);
        pt_phase = PT_PH_IDLE;
        spi_uart_drain_slices(1);
        done = (u16)(done + got);
        if (got < chunk)
            break;
    }
    *crc = c;
    pt_phase = PT_PH_IDLE;
    return done;
}

AT_SPI
static u16 dn_crc_slices(const u8 *p, u16 n)
{
    u16 crc = 0xFFFF;
    u16 off = 0;

    while (off < n) {
        u16 chunk = (u16)(n - off);
        if (chunk > PT_UART_SLICE)
            chunk = PT_UART_SLICE;
        pt_phase = PT_PH_CRC;
        crc = spi_crc16_sram(crc, p + off, chunk);
        pt_phase = PT_PH_IDLE;
        spi_uart_drain_slices(1);
        off = (u16)(off + chunk);
    }
    pt_phase = PT_PH_IDLE;
    return crc;
}

AT_SPI
static void sync_rx_end(void)
{
    flow.rx_end = (u16)(flow.rx_base + (u16)(rx_w - rx_r));
}

AT_SPI
static u32 rx_idx_u32(u16 stream_off)
{
    return (u32)rx_r + (u32)(u16)(stream_off - flow.rx_base);
}

AT_SPI
AT_SPI
static void dn_arm_clear(void)
{
    dn_armed = 0;
    dn_arm_valid = 0;
    dn_arm_wait = 0;
}

static void rx_drop_prefix(u16 old_base)
{
    u16 n = (u16)(flow.rx_base - old_base);
    /* 释放前缀只移动 rx_r。下一块要发的物理下标不变，不能把 rx_dn_phys 清掉，
       否则下一次 ARM 会按可能已经超前的逻辑游标重算，把缝上的字节跳过。 */
    rx_r = (u16)(rx_r + n);
}

AT_SPI
static void dn_diag_clear(void)
{
    dn_diag_head  = 0;
    dn_diag_count = 0;
    dn_last_emit_start = 0;
    dn_last_emit_len     = 0;
}

AT_SPI
static void dn_diag_note_emit(u16 start, u16 len)
{
    dn_last_emit_start = start;
    dn_last_emit_len   = len;
}

AT_SPI
static void dn_diag_push_arm(u16 rx_ack, u32 pos, u16 blen, u16 arm_crc)
{
    pt_dn_diag_t *e;
    u32 idx_calc;
    u8 use_dn;

    if (blen == 0)
        return;
    e = &dn_diag[dn_diag_head];
    e->rx_r            = rx_r;
    e->rx_w            = rx_w;
    e->rx_base         = flow.rx_base;
    e->rx_next         = flow.rx_next;
    e->rx_ack          = rx_ack;
    e->rx_unsent       = spi_flow_rx_unsent(&flow);
    e->ring_used       = (u16)(rx_w - rx_r);
    e->arm_idx         = (u16)pos;
    e->rx_dn_phys_snap = rx_dn_phys;
    idx_calc           = rx_idx_u32(flow.rx_next);
    e->rx_idx_u16      = (u16)idx_calc;
    use_dn             = (rx_dn_phys != RX_DN_IDX_INVALID) ? 1 : 0;
    e->idx_use_dn      = use_dn;
    e->idx_match       = (pos == idx_calc) ? 1 : 0;
    if (use_dn && pos == (u32)rx_dn_phys)
        e->idx_match = 1;
    e->blen       = blen;
    e->arm_crc    = arm_crc;
    e->emit_start = dn_last_emit_start;
    e->emit_len   = dn_last_emit_len;
    dn_diag_head  = (u8)((dn_diag_head + 1) % SPI_DN_DIAG_SLOTS);
    if (dn_diag_count < SPI_DN_DIAG_SLOTS)
        dn_diag_count++;
}

/* out 须 >= 32 字节。slot: 0=最新，1=次新…；0xFF=摘要。 */
AT_SPI
static u8 dn_diag_fill(u8 slot, u8 *out)
{
    u8 idx;
    const pt_dn_diag_t *e;

    if (!out)
        return 0;
    if (slot == 0xFF) {
        spi_put_be16(out + 0, dn_diag_count);
        out[2] = dn_diag_head;
        out[3] = 0;
        spi_put_be16(out + 4, dn_last_emit_start);
        spi_put_be16(out + 6, dn_last_emit_len);
        return 8;
    }
    if (dn_diag_count == 0)
        return 0;
    if (slot >= dn_diag_count)
        slot = (u8)(dn_diag_count - 1);
    idx = (u8)((dn_diag_head + SPI_DN_DIAG_SLOTS - 1 - slot) % SPI_DN_DIAG_SLOTS);
    e   = &dn_diag[idx];
    spi_put_be16(out + 0, e->rx_r);
    spi_put_be16(out + 2, e->rx_w);
    spi_put_be16(out + 4, e->rx_base);
    spi_put_be16(out + 6, e->rx_next);
    spi_put_be16(out + 8, e->rx_ack);
    spi_put_be16(out + 10, e->rx_unsent);
    spi_put_be16(out + 12, e->ring_used);
    spi_put_be16(out + 14, e->arm_idx);
    spi_put_be16(out + 16, e->rx_dn_phys_snap);
    spi_put_be16(out + 18, e->rx_idx_u16);
    out[20] = e->idx_use_dn;
    out[21] = e->idx_match;
    out[22] = slot;
    out[23] = idx;
    spi_put_be16(out + 24, e->blen);
    spi_put_be16(out + 26, e->arm_crc);
    spi_put_be16(out + 28, e->emit_start);
    spi_put_be16(out + 30, e->emit_len);
    return 32;
}

AT_ISR
void pt_uart_isr_hit(void)
{
    uart_isr_n++;
}

AT_ISR
void pt_uart_rx(const u8 *buf, u16 len)
{
    u16 i;
    uart_rx_bytes += len;
    for (i = 0; i < len && uart_raw_n < 8; i++)
        uart_raw[uart_raw_n++] = buf[i];
    for (i = 0; i < len; i++) {
        if ((u16)(rx_w - rx_r) >= PT_RX_CAP) {
            u8 ph = pt_phase;
            if (ph > PT_PH_CRC)
                ph = PT_PH_IDLE;
            if (c_rx_drop != 0xFFFF)
                c_rx_drop++;
            if (c_drop_ph[ph] != 0xFFFF)
                c_drop_ph[ph]++;
            if (!fd_valid) {
                fd_valid = 1;
                fd_phase = ph;
                fd_tick_pend = 1;
                fd_rx_w = rx_w;
                fd_rx_r = rx_r;
                fd_base = flow.rx_base;
                fd_next = flow.rx_next;
                fd_end = flow.rx_end;
                fd_blk = c_blk_ok;
            }
            flags = (u8)(flags | SPI_FL_RX_OVF);
            continue;
        }
        rx_mem[rx_w & PT_RX_MASK] = buf[i];
        rx_w++;
    }
}

u32 pt_uart_rx_bytes(void)
{
    return uart_rx_bytes;
}

AT_ISR
u8 pt_dma_active(void)
{
    return dma_on;
}

/* 踢 DMA 时读回的计数若不等于长度，说明这个寄存器不能用来判断消耗，就不用。 */
AT_SPI
static u8 dma_count_moved(void)
{
    if (!dma_cnt_ok)
        return 0;
    return (u16)SPI1DMACNT != dma_prog;
}

AT_ISR
static void dma_cs_finish(u8 cs_high)
{
    if (!dma_started)
        return;
    /* 块已经开始。PHY_INT 拉低，等真正的回复装好再拉高。 */
    PHY_INT_LOW();
    if (SPI1CON & BIT(16)) {
        SPI1CPND = BIT(16);
        dma_done = 1;
    }
    if (!cs_high)
        return;
    if (!dma_done)
        dma_abort = 1;
    if (!dma_exit)
        dma_exit = dma_done ? 1 : 2;
    dma_hw_byte();
}

AT_ISR
void pt_dma_on_cs(u8 cs_high, u8 edge)
{
    if (!dma_on)
        return;
    /* GO 之后 CS 本来就是高。没见过本块的下降、计数也没动，就还停在 armed。
       先看 CS，再排 UART。1MHz 一拍约 8µs；以前在采样 CS 之后、判断之前
       最多读 64 字 UART，上升沿落在排空里。完成标志被清掉后不再进中断，
       dma_on 停住，PHY_INT 一直为低。主机改发控制帧时从机还在 DMA，MISO 为 0。 */
    if (!dma_started) {
        if (edge || !cs_high || dma_count_moved())
            dma_started = 1;
    }
    dma_cs_finish(cs_high);
    /* 921600 一字节约 11µs。每拍只收 1 字节，短于 SPI 这一拍。 */
    spi_uart_drain_one();
    if (!dma_on || dma_exit || !dma_started)
        return;
    if (!SPI_CS_IS_HIGH())
        return;
    dma_cs_finish(1);
}

/* proto_arm_int 在关中断时调用。sync_rx_end / spi_flow_rx_unsent 在 Flash，不能再调。 */
AT_SPI
u8 pt_want_int(void)
{
    u16 end;

    end = (u16)(flow.rx_base + (u16)(rx_w - rx_r));
    flow.rx_end = end;
    return (u16)(end - flow.rx_next) ? 1 : 0;
}

static void reply(u8 cmd, u16 seq, const u8 *data, u16 len)
{
    spi_slave_reply(cmd, seq, data, len);
}

static void reply_err(u16 seq, const u8 *data, u16 len)
{
    spi_slave_reply_err(seq, data, len);
}

static void err_code(u16 seq, u8 code)
{
    u8 b = code;
    reply_err(seq, &b, 1);
}

static void err_off(u16 seq)
{
    u8 b[5];
    b[0] = SPI_ERR_OFFSET;
    spi_put_be16(b + 1, flow.tx_expect);
    spi_put_be16(b + 3, flow.rx_base);
    reply_err(seq, b, 5);
}

static u8 xfer_flags(void)
{
    u8 f = flags;
    if (modem_state == 3)
        f = (u8)(f | SPI_FL_MODEM_READY);
    else
        f = (u8)(f & (u8)~SPI_FL_MODEM_READY);
    if (tx_free() < SPI_XFER_TX_MAX)
        f = (u8)(f | SPI_FL_TX_FULL);
    if (spi_flow_rx_unsent(&flow) >= blk_hint)
        f = (u8)(f | SPI_FL_RX_BLK);
    return f;
}

static void on_xfer(const spi_frame_t *in)
{
    uint16_t tx_off, rx_ack, dlen, skip, take;
    const uint8_t *pl;
    uint8_t err = SPI_ERR_PARAM;
    int is_short = 0;
    int rewind = 0;
    u8 out[SPI_PAYLOAD_MAX];
    u16 nsend;
    u16 unsent;
    u16 xd_base0, xd_next0, xd_e1, xd_e2;
    u8  xd_hist;

    if (spi_xfer_parse(in->data, in->len, &tx_off, &rx_ack, &pl, &dlen, &err) != 0) {
        err_code(in->seq, err);
        return;
    }
    sync_rx_end();
    xd_base0 = flow.rx_base;
    xd_next0 = flow.rx_next;
    xd_e1    = flow.e1;
    xd_e2    = flow.e2;
    xd_hist  = flow.hist;
    /* 下行块从 ARM 抄进 bounce 到 finish_dma 提交，这段字节只走 DMA。
       中间插进来的 XFER 再 emit 一次的话，finish 按 dma_len 从新的 rx_next
       往前加，缝上的字节不会出现在任何一块里，MIPRD 声明长度里就会见到 OK/URC。 */
    if (dn_armed || (dma_on && dma_dir == 2)) {
        u8 out[SPI_XFER_RX_HDR];
        u16 unsent;

        if (!dma_on) {
            spi_flow_tx_plan(&flow, tx_off, dlen, tx_free(), &skip, &take, &is_short);
            if (take)
                tx_put(pl + skip, take);
            spi_flow_tx_commit(&flow, take);
        } else if (dlen) {
            is_short = 1;
        }
        sync_rx_end();
        unsent = spi_flow_rx_unsent(&flow);
        out[0] = xfer_flags();
        if (is_short)
            out[0] = (u8)(out[0] | SPI_FL_TX_SHORT);
        spi_put_be16(out + 1, flow.tx_expect);
        spi_put_be16(out + 3, flow.rx_next);
        spi_put_be16(out + 5, unsent);
        xd_push(1, in->seq, rx_ack, xd_base0, xd_next0, flow.rx_next, xd_e1, xd_e2, xd_hist, 0, 0);
        reply(SPI_CMD_XFER, in->seq, out, SPI_XFER_RX_HDR);
        return;
    }
    {
        u16 old_base = flow.rx_base;
        if (spi_flow_rx_ack(&flow, rx_ack, &rewind) != 0) {
            xd_push(1, in->seq, rx_ack, xd_base0, xd_next0, flow.rx_next, xd_e1, xd_e2, xd_hist, 0x04, 0);
            err_off(in->seq);
            return;
        }
        rx_drop_prefix(old_base);
    }
    if (rewind)
        c_rewind = (u16)(c_rewind + 1);
    if (!dma_on) {
        spi_flow_tx_plan(&flow, tx_off, dlen, tx_free(), &skip, &take, &is_short);
        if (take)
            tx_put(pl + skip, take);
        spi_flow_tx_commit(&flow, take);
    } else if (dlen) {
        is_short = 1;
    }
    sync_rx_end();
    unsent = spi_flow_rx_unsent(&flow);
    nsend = unsent > SPI_XFER_RX_MAX ? SPI_XFER_RX_MAX : unsent;
    out[0] = xfer_flags();
    if (is_short)
        out[0] = (u8)(out[0] | SPI_FL_TX_SHORT);
    if (rewind)
        out[0] = (u8)(out[0] | SPI_FL_RX_REWIND);
    spi_put_be16(out + 1, flow.tx_expect);
    spi_put_be16(out + 3, flow.rx_next);
    {
        u16 i;
        u32 pos = rx_idx_u32(flow.rx_next);
        if (nsend && rx_dn_phys == RX_DN_IDX_INVALID)
            rx_dn_phys = (u16)pos;
        for (i = 0; i < nsend; i++)
            out[7 + i] = rx_mem[(pos + i) & PT_RX_MASK];
    }
    xd_push(1, in->seq, rx_ack, xd_base0, xd_next0, flow.rx_next, xd_e1, xd_e2, xd_hist,
            (u8)((rewind ? 0x01 : 0) | (rewind == 2 ? 0x20 : 0) | (rx_ack != xd_next0 ? 0x08 : 0) |
                 (nsend ? 0x10 : 0)), nsend);
    spi_flow_rx_emit(&flow, nsend, nsend ? 1 : 0);
    if (nsend && rx_dn_phys != RX_DN_IDX_INVALID)
        rx_dn_phys = (u16)(rx_dn_phys + nsend);
    spi_put_be16(out + 5, spi_flow_rx_unsent(&flow));
    reply(SPI_CMD_XFER, in->seq, out, (u16)(SPI_XFER_RX_HDR + nsend));
}

static void on_status(const spi_frame_t *in)
{
    u8 b[SPI_STATUS_LEN];
    u8 fl;
    u32 up;

    if (in->len > 1) {
        err_code(in->seq, SPI_ERR_BAD_LEN);
        return;
    }
    sync_rx_end();
    fl = xfer_flags();
    memset(b, 0, sizeof b);
    b[0] = SPI_VERSION;
    b[1] = fl;
    b[2] = modem_state;
    spi_put_be32(b + 3, uart_baud);
    spi_put_be16(b + 7, spi_flow_rx_used(&flow));
    spi_put_be16(b + 9, spi_flow_rx_unsent(&flow));
    spi_put_be16(b + 11, PT_RX_CAP);
    spi_put_be16(b + 13, tx_used());
    spi_put_be16(b + 15, PT_TX_CAP);
    spi_put_be16(b + 17, c_ok);
    spi_put_be16(b + 19, c_size);
    spi_put_be16(b + 21, c_crc);
    spi_put_be16(b + 23, c_fmt);
    spi_put_be16(b + 25, c_rx_drop);
    spi_put_be16(b + 27, c_uart);
    spi_put_be16(b + 29, c_blk_ok);
    spi_put_be16(b + 31, c_blk_fail);
    spi_put_be16(b + 33, c_rewind);
    spi_put_be16(b + 35, c_hs_fail);
    spi_put_be32(b + 37, (u32)PT_FW_BUILD);
    spi_put_be16(b + 44, c_spi_reset);
    spi_put_be16(b + 46, c_blk_abort);
    spi_put_be16(b + 48, c_uart_cap);
    b[50] = PT_UART_SLICE;
    b[51] = PT_UART_SLICE_MAX;
    b[52] = c_uart_slices;
    up = pt_uptime_s();
    if (up > 0xFFFFFF)
        up = 0xFFFFFF;
    b[41] = (u8)(up >> 16);
    b[42] = (u8)(up >> 8);
    b[43] = (u8)up;
    if (in->len == 1 && (in->data[0] & 1))
        flags = (u8)(flags & (u8)~(SPI_FL_RX_OVF | SPI_FL_UART_ERR));
    reply(SPI_CMD_STATUS, in->seq, b, SPI_STATUS_LEN);
}

/* 控制帧第 64 拍会把 SPI1BUF 写成 0。第一次切到发送 DMA 时这个字节会被丢掉，
   从第二次起它占掉 DMACNT 的第一拍：主机看到块以 0x00 开头，并且少最后一个数据字节。
   关掉模块再读空 BUF，让每次都从 DMA 地址的第一字节开始。 */
AT_SPI
static void dma_tx_flush(void)
{
    SPI1CON = 0;
    SPI1CPND = BIT(16);
    (void)SPI1BUF;
    SPI1CPND = BIT(16);
}

/* 脉冲空转在 SPI FIQ 里，普通 UART IRQ 插不进来。这里不能靠中断收数。
   硬件 FIFO 约 16 字节，460800 下大约 0.35ms 就满；空转连续数毫秒时，
   多出来的字节被硬件丢掉，到不了软件环，rx_drop 也不涨。
   空转次数不能砍：主机把 200us–50ms 的高电平认成武装脉冲。
   512 次远短于 0.35ms（整段 80000 次大约 1–6ms），到点就把 FIFO 搬进环。 */
AT_SPI
static void dma_kick_drain_uart(void)
{
    u8 i;
    u8 n;

    for (i = 0; i < 4; i++) {
        n = uart1_poll_rx_cap(PT_UART_SLICE);
        if (n > c_uart)
            c_uart = n;
        if (n < PT_UART_SLICE)
            break;
    }
}

AT_SPI
static void dma_kick(u8 *ptr, u16 len, u8 rxsel)
{
    GLOBAL_INT_DISABLE();
    SPI1CON &= ~BIT(7);
    dma_done = 0;
    dma_abort = 0;
    dma_exit = 0;
    dma_started = 0;
    dma_on = 1;
    if (!rxsel)
        dma_tx_flush();
    else
        SPI1CPND = BIT(16);
    SPI1CON = (rxsel ? BIT(4) : 0) | BIT(1) | BIT(0);
    SPI1DMAADR = DMA_ADR(ptr);
    SPI1DMACNT = len;
    dma_prog = len;
    dma_cnt_ok = ((u16)SPI1DMACNT == len) ? 1 : 0;
    dma_started = 0;
    SPI1CPND = BIT(16);
    SPI1CON |= BIT(7);
    pt_phase = PT_PH_DMA;
    GLOBAL_INT_RESTORE();
    /* 武装脉冲（与控制帧 INT 区分）：
       控制帧首字节把 PHY_INT 拉低；回复装好后拉高并保持，直到下一帧首字节。
       DMA 寄存器写完之后这里打一段高脉冲再拉低。主机看到「升高后在数毫秒内回落」
       才发 BLK 突发。未看到脉冲就拉 CS，上升沿仍走 dma_abort（dma_started==0）。
       脉冲结束后 INT 保持低，避免主机把 DMA 等待当成「控制回复已就绪」。
       176MHz 下空转约 1–3ms，短于回复粘高（主机把 ≥50ms 的高当成回复）。
       空转期间 UART IRQ 进不来，必须主动排 FIFO，见 dma_kick_drain_uart。 */
    PHY_INT_HIGH();
    dma_kick_drain_uart();
    {
        volatile u32 n;
        for (n = 0; n < 80000u; n++) {
            if ((n & 511u) == 511u)
                dma_kick_drain_uart();
        }
    }
    dma_kick_drain_uart();
    if (dma_on && !dma_started)
        PHY_INT_LOW();
}

/* 调用方已经关中断，或本函数自己先关掉字节中断。
   写 SPI1DMACNT 才会启动 DMA；这里写 0 把它停掉，再回到 RXSEL 逐字节。
   MISO 先预装 BAD_FRAME，PHY_INT 保持低，等真正的回复装好再拉高。 */
AT_SPI
static void dma_hw_byte(void)
{
    pt_phase = PT_PH_IDLE;
    dma_on = 0;
    SPI1CON &= ~BIT(7);
    SPI1DMACNT = 0;
    SPI1CPND = BIT(16);
    SPI1CON = BIT(4) | BIT(1) | BIT(0);
    SPI1CPND = BIT(16);
    dma_done = 0;
    dma_abort = 0;
    spi_slave_dma_discard_rx();
    SPI1CON |= BIT(7);
}

AT_SPI
static void dma_stop_byte(void)
{
    GLOBAL_INT_DISABLE();
    dma_hw_byte();
    GLOBAL_INT_RESTORE();
}

/* 总超时仍停在 DMA：收完按成功收尾，没收完按中止。两种都走 dma_hw_byte。 */
AT_SPI
static void dma_timeout_exit(void)
{
    GLOBAL_INT_DISABLE();
    if (!dma_on) {
        GLOBAL_INT_RESTORE();
        return;
    }
    if (!dma_done)
        dma_abort = 1;
    if (!dma_exit)
        dma_exit = dma_done ? 1 : 2;
    dma_hw_byte();
    GLOBAL_INT_RESTORE();
}

/* CS 低超时：没收完就中止并 dma_hw_byte。已经收完的留给 CS 上升或总超时。 */
AT_SPI
static void dma_force(void)
{
    u8 stop;

    GLOBAL_INT_DISABLE();
    stop = 0;
    if (dma_on && !dma_done) {
        dma_abort = 1;
        if (!dma_exit)
            dma_exit = 2;
        dma_hw_byte();
    } else if (!dma_on) {
        stop = 1;
    }
    GLOBAL_INT_RESTORE();
    if (stop)
        dma_stop_byte();
}

AT_SPI
static void spi_recover(void)
{
    dma_on = 0;
    dma_done = 0;
    dma_abort = 0;
    dma_exit = 0;
    dma_started = 0;
    if (c_spi_reset != 0xFFFF)
        c_spi_reset++;
    spi_slave_hw_reset();
}

AT_SPI
void pt_dma_note_bad(void)
{
    GLOBAL_INT_DISABLE();
    if (bad_n < 255)
        bad_n++;
    if (bad_n < PT_BAD_MAX) {
        GLOBAL_INT_RESTORE();
        return;
    }
    bad_n = 0;
    spi_recover();
    GLOBAL_INT_RESTORE();
}

/* 块已经开始后 CS 仍空闲停在 DMA，或字节中断被关。
   GO 后还在等主机拉低 CS 时不重置，那一档由 100 ms 超时走 dma_hw_byte。 */
AT_SPI
static void spi_idle_recover(void)
{
    GLOBAL_INT_DISABLE();
    if (dma_on && !dma_started) {
        GLOBAL_INT_RESTORE();
        return;
    }
    if (dma_on || !(SPI1CON & BIT(7)))
        spi_recover();
    GLOBAL_INT_RESTORE();
}

/* 采样 CS。下降只打标记并拉低 PHY_INT；上升只有在已经开始之后才结束 DMA。 */
AT_SPI
static void dma_poll_cs(void)
{
    u8 high;

    GLOBAL_INT_DISABLE();
    if (dma_on) {
        high = SPI_CS_IS_HIGH() ? 1 : 0;
        pt_dma_on_cs(high, 0);
    }
    GLOBAL_INT_RESTORE();
}

/* GO 后 100 ms 仍没见到 CS 下降、计数也没动：完整退出，主循环再记 blk_abort。 */
AT_SPI
static void dma_abort_not_started(void)
{
    GLOBAL_INT_DISABLE();
    if (!dma_on || dma_started || dma_exit) {
        GLOBAL_INT_RESTORE();
        return;
    }
    if (!SPI_CS_IS_HIGH() || dma_count_moved()) {
        pt_dma_on_cs(SPI_CS_IS_HIGH() ? 1 : 0, 0);
        GLOBAL_INT_RESTORE();
        return;
    }
    dma_abort = 1;
    if (!dma_exit)
        dma_exit = 2;
    dma_hw_byte();
    GLOBAL_INT_RESTORE();
}

AT_SPI
static u8 dma_take_exit(void)
{
    u8 exit;

    GLOBAL_INT_DISABLE();
    exit = dma_exit;
    dma_exit = 0;
    GLOBAL_INT_RESTORE();
    return exit;
}

static void result_up(u8 status)
{
    u8 b[7];
    b[0] = SPI_BLK_PHASE_RESULT;
    b[1] = status;
    b[2] = dma_id;
    spi_put_be16(b + 3, dma_len);
    spi_put_be16(b + 5, flow.tx_expect);
    prev_id = dma_id;
    prev_st = status;
    reply(SPI_CMD_BLK_UP, dma_seq, b, 7);
}

static void finish_abort(void)
{
    c_blk_fail++;
    if (c_blk_abort != 0xFFFF)
        c_blk_abort++;
    dma_hold = 0;
    armed = 0;
    dn_arm_clear();
    err_code(dma_seq, SPI_ERR_BLK);
}

static void finish_dma(void)
{
    u8 exit;
    u8 status;
    u16 got;

    exit = dma_take_exit();
    if (exit == 2) {
        finish_abort();
        return;
    }
    if (exit == 0) {
        /* CS 还没按「先下降再上升」结束。没到总超时就继续等，避免提前拆掉 DMA。
           快路 GO 还没盖上时基时，旧的 dma_t0 不能拿来判这一块。 */
        if (dma_t0_pend || !dma_on || (u32)(pt_ms() - dma_t0) < PT_DMA_MS)
            return;
        if (dma_t0_pend || !dma_on)
            return;
        dma_timeout_exit();
        exit = dma_take_exit();
        if (exit == 2) {
            finish_abort();
            return;
        }
        if (exit != 1)
            return;
    }
    if (dma_dir == 1) {
        /* FLUSH 把环清掉之后，这块不能再提交，否则偏移和指针会错开。 */
        if (dma_gen != ring_gen) {
            dma_hold = 0;
            armed = 0;
            finish_abort();
            return;
        }
        got = spi_crc16(tx_bounce, dma_len);
        if (got == dma_crc) {
            tx_copy_wrap(tx_bounce, dma_len);
            tx_w = (u16)(tx_commit + dma_len);
            tx_commit = tx_w;
            dma_hold = 0;
            spi_flow_tx_commit(&flow, dma_len);
            status = SPI_BLK_ST_OK;
            c_blk_ok++;
        } else {
            dma_hold = 0;
            status = SPI_BLK_ST_CRC;
            c_blk_fail++;
        }
        result_up(status);
        armed = 0;
        return;
    }
    {
        u16 start;

        if (dn_arm_valid)
            flow.rx_next = spi_dn_commit_off(flow.rx_base, flow.rx_next, dn_arm_off);
        start = flow.rx_next;
        dn_diag_note_emit(start, dma_len);
        spi_flow_rx_emit(&flow, dma_len, 1);
        sync_rx_end();
        xd_push(4, dma_seq, 0, flow.rx_base, start, flow.rx_next, flow.e1, flow.e2, flow.hist, 0x10, dma_len);
        if (dn_arm_valid)
            rx_dn_phys = (u16)(dn_arm_pos + dma_len);
        else if (rx_dn_phys == RX_DN_IDX_INVALID)
            rx_dn_phys = (u16)(rx_idx_u32(start) + dma_len);
        else
            rx_dn_phys = (u16)(rx_dn_phys + dma_len);
        dn_arm_clear();
    }
    {
        u8 b[7];
        b[0] = SPI_BLK_PHASE_RESULT;
        b[1] = SPI_BLK_ST_OK;
        b[2] = dma_id;
        spi_put_be16(b + 3, flow.rx_next - dma_len);
        spi_put_be16(b + 5, dma_len);
        reply(SPI_CMD_BLK_DN, dma_seq, b, 7);
    }
    c_blk_ok++;
    armed = 0;
}

static void on_blk_up(const spi_frame_t *in)
{
    u8 sub, id;
    u16 tx_off, blen, crc;
    u16 space;
    u8 b[9];

    if (in->len < 1) {
        err_code(in->seq, SPI_ERR_BAD_LEN);
        return;
    }
    sub = in->data[0];
    if (sub == SPI_BLK_GO) {
        if (in->len < 2) {
            err_code(in->seq, SPI_ERR_BAD_LEN);
            return;
        }
        id = in->data[1];
        if (!armed || id != arm_id) {
            u8 e[2];
            e[0] = SPI_ERR_BLK;
            e[1] = id;
            reply_err(in->seq, e, 2);
            return;
        }
        if (go_up_on && in->seq == go_up_seq)
            return;
        if (dma_on || tx_free() < arm_len) {
            u8 e[3];
            e[0] = SPI_ERR_BUSY;
            spi_put_be16(e + 1, tx_free());
            reply_err(in->seq, e, 3);
            return;
        }
        go_up_on = 1;
        go_up_seq = in->seq;
        dma_id = id;
        dma_len = arm_len;
        dma_crc = arm_crc;
        dma_seq = in->seq;
        dma_dir = 1;
        dma_hold = arm_len;
        dma_gen = ring_gen;
        dma_ptr = tx_bounce;
        dma_t0 = pt_ms();
        dma_t0_pend = 0;
        dma_kick(dma_ptr, dma_len, 1);
        return;
    }
    if (sub == SPI_BLK_ARMGO) {
        /* ARM+GO 合一帧：校验同 ARM，过了立刻按 GO 武装 DMA，省一拍控制帧。
           成功时不装回复。dma_kick 在 DMA 就绪后打 PHY_INT 高脉冲再拉低，
           主机凭这枚脉冲决定何时突发（不是 xfer-delay，也不是 INT 连续低）。
           块结果仍由 finish_dma 装进 MISO，随下一帧控制帧带回。拒绝路径
           （BUSY/OFFSET/TOO_BIG）装回复并把 INT 拉高保持。同一 seq 重发被
           go_up_seq 挡住。未武装时 CS 升起仍记中止。 */
        if (in->len < 8) {
            err_code(in->seq, SPI_ERR_BAD_LEN);
            return;
        }
        if (go_up_on && in->seq == go_up_seq)
            return;
        id = in->data[1];
        tx_off = spi_get_be16(in->data + 2);
        blen = spi_get_be16(in->data + 4);
        crc = spi_get_be16(in->data + 6);
        if (blen == 0 || blen > SPI_BLK_MAX) {
            err_code(in->seq, SPI_ERR_TOO_BIG);
            return;
        }
        if (tx_off != flow.tx_expect) {
            err_off(in->seq);
            return;
        }
        if (dma_on || tx_free() < blen) {
            u8 e[3];
            e[0] = SPI_ERR_BUSY;
            spi_put_be16(e + 1, tx_free());
            reply_err(in->seq, e, 3);
            return;
        }
        armed = 1;
        arm_id = id;
        arm_len = blen;
        arm_crc = crc;
        go_up_on = 1;
        go_up_seq = in->seq;
        dma_id = id;
        dma_len = blen;
        dma_crc = crc;
        dma_seq = in->seq;
        dma_dir = 1;
        dma_hold = blen;
        dma_gen = ring_gen;
        dma_ptr = tx_bounce;
        dma_t0 = pt_ms();
        dma_t0_pend = 0;
        dma_kick(dma_ptr, dma_len, 1);
        return;
    }
    if (sub != SPI_BLK_ARM || in->len < 8) {
        err_code(in->seq, SPI_ERR_BAD_LEN);
        return;
    }
    id = in->data[1];
    tx_off = spi_get_be16(in->data + 2);
    blen = spi_get_be16(in->data + 4);
    crc = spi_get_be16(in->data + 6);
    if (blen == 0 || blen > SPI_BLK_MAX) {
        err_code(in->seq, SPI_ERR_TOO_BIG);
        return;
    }
    if (tx_off != flow.tx_expect) {
        err_off(in->seq);
        return;
    }
    if (dma_on) {
        u8 e[3];
        e[0] = SPI_ERR_BUSY;
        spi_put_be16(e + 1, tx_free());
        reply_err(in->seq, e, 3);
        return;
    }
    space = tx_free();
    if (blen > space) {
        u8 e[3];
        e[0] = SPI_ERR_BUSY;
        spi_put_be16(e + 1, space);
        reply_err(in->seq, e, 3);
        return;
    }
    armed = 1;
    arm_id = id;
    arm_len = blen;
    arm_crc = crc;
    b[0] = SPI_BLK_PHASE_ARM;
    b[1] = SPI_BLK_ST_OK;
    b[2] = id;
    spi_put_be16(b + 3, blen);
    spi_put_be16(b + 5, flow.tx_expect);
    b[7] = prev_id;
    b[8] = prev_st;
    reply(SPI_CMD_BLK_UP, in->seq, b, 9);
}

AT_SPI
static void dn_reply(u8 wire, u16 seq, const u8 *data, u16 len)
{
    spi_slave_reply_fast(wire, seq, data, len);
}

AT_SPI
static void dn_err(u16 seq, const u8 *data, u16 len)
{
    dn_reply(SPI_CMD_ERR, seq, data, len);
}

AT_SPI
static void dn_err_code(u16 seq, u8 code)
{
    dn_err(seq, &code, 1);
}

AT_SPI
static void dn_err_off(u16 seq)
{
    u8 b[5];

    b[0] = SPI_ERR_OFFSET;
    spi_put_be16(b + 1, flow.tx_expect);
    spi_put_be16(b + 3, flow.rx_base);
    dn_err(seq, b, 5);
}

/* CS 快路和 drain 共用。不能调用 Flash 上的 reply/err_code/spi_crc16/pt_ms。 */
AT_SPI
void pt_fast_blk_dn(const spi_frame_t *in)
{
    u8 sub, id;
    u16 rx_ack, max_len, blen;
    int rewind = 0;
    u8 b[11];
    u32 pos;
    u16 xd_base0, xd_next0, xd_e1, xd_e2;
    u8  xd_hist, xd_fl = 0;

    if (!in)
        return;
    if (in->len < 1) {
        dn_err_code(in->seq, SPI_ERR_BAD_LEN);
        return;
    }
    sub = in->data[0];
    if (sub == SPI_BLK_GO) {
        if (in->len < 2) {
            dn_err_code(in->seq, SPI_ERR_BAD_LEN);
            return;
        }
        id = in->data[1];
        if (!armed || id != arm_id || arm_len == 0) {
            u8 e[2];
            e[0] = SPI_ERR_BLK;
            e[1] = id;
            dn_err(in->seq, e, 2);
            return;
        }
        if (go_dn_on && in->seq == go_dn_seq)
            return;
        go_dn_on = 1;
        go_dn_seq = in->seq;
        dma_id = id;
        dma_len = arm_len;
        dma_seq = in->seq;
        dma_dir = 2;
        /* pt_ms 在 Flash。先挡住用旧时基的超时，主循环再盖上 dma_t0。 */
        dma_t0_pend = 1;
#if PT_BLK_DN_PAD
        dn_pad_mem[0] = 0xA5;
        pos = (rx_dn_phys != RX_DN_IDX_INVALID) ? (u32)rx_dn_phys : rx_idx_u32(flow.rx_next);
        {
            u16 left = arm_len;
            u32 p = pos;
            u8 *d = dn_pad_mem + 1;
            while (left) {
                u16 n = dn_copy_slice(d, p, left, rx_w, rx_r);
                if (!n)
                    break;
                d += n;
                p += n;
                left = (u16)(left - n);
            }
        }
        dma_ptr = dn_pad_mem;
        dma_kick(dma_ptr, (u16)(arm_len + 1), 0);
#else
        dma_ptr = dn_bounce;
        dma_kick(dma_ptr, arm_len, 0);
#endif
        return;
    }
    if (sub != SPI_BLK_ARM || in->len < 6) {
        dn_err_code(in->seq, SPI_ERR_BAD_LEN);
        return;
    }
    id = in->data[1];
    rx_ack = spi_get_be16(in->data + 2);
    max_len = spi_get_be16(in->data + 4);
    if (max_len == 0 || max_len > SPI_BLK_MAX) {
        dn_err_code(in->seq, SPI_ERR_TOO_BIG);
        return;
    }
    if ((dma_on && dma_dir == 2) || (armed && arm_len > 0)) {
        u8 e[2];
        e[0] = SPI_ERR_BUSY;
        e[1] = id;
        dn_err(in->seq, e, 2);
        return;
    }
    sync_rx_end();
    xd_base0 = flow.rx_base;
    xd_next0 = flow.rx_next;
    xd_e1    = flow.e1;
    xd_e2    = flow.e2;
    xd_hist  = flow.hist;
    {
        u16 old_base = flow.rx_base;
        if (spi_flow_rx_ack(&flow, rx_ack, &rewind) != 0) {
            xd_push(3, in->seq, rx_ack, xd_base0, xd_next0, flow.rx_next, xd_e1, xd_e2, xd_hist, 0x04, max_len);
            dn_err_off(in->seq);
            return;
        }
        rx_drop_prefix(old_base);
    }
    if (rewind)
        rx_dn_phys = RX_DN_IDX_INVALID;
    /* §7.1: block starts at the host ack, not only when ack==rx_next.
       XFER keeps go-back-N (continue from rx_next unless ack < E2). BLK_DN
       is an explicit cursor: ack in [rx_base, rx_next] restarts the emit
       point so a host sitting behind the frontier can still pull. Ack ahead
       of rx_next already failed in spi_flow_rx_ack. Ack behind rx_base is
       gone from the ring. BUSY above blocks a second ARM while DMA runs. */
    if (!spi_flow_rx_blk_window(&flow, rx_ack)) {
        xd_push(3, in->seq, rx_ack, xd_base0, xd_next0, flow.rx_next, xd_e1, xd_e2, xd_hist, 0x04, max_len);
        dn_err_off(in->seq);
        return;
    }
    if ((int16_t)(rx_ack - flow.rx_next) < 0) {
        spi_flow_rx_restart(&flow, rx_ack);
        rx_dn_phys = RX_DN_IDX_INVALID;
        xd_fl = 0x02;
    }
    xd_push(3, in->seq, rx_ack, xd_base0, xd_next0, flow.rx_next, xd_e1, xd_e2, xd_hist,
            (u8)(xd_fl | (rewind ? 0x01 : 0) | (rx_ack != xd_next0 ? 0x08 : 0)), max_len);
    {
        u32 logical;
        u16 snap_w, snap_r, avail, got;

        /* 写指针和 rx_end 用同一次快照。分开读时未发计数可以大于写指针前的字节。 */
        GLOBAL_INT_DISABLE();
        snap_w = rx_w;
        snap_r = rx_r;
        flow.rx_end = (u16)(flow.rx_base + (u16)(snap_w - snap_r));
        GLOBAL_INT_RESTORE();
        logical = (u32)snap_r + (u32)(u16)(flow.rx_next - flow.rx_base);
        /* 低 15 位相同不算同一下标：差 32768 会从上一圈起抄。比较用完整 u16。
           物理游标落在窗口里、并且比逻辑游标更靠读指针时，逻辑游标已经跳过缝。
           只在拉回后仍 >= rx_base 时重发这段，避免把 OK/URC 当成上一块的正文。 */
        if (rx_dn_phys != RX_DN_IDX_INVALID && rx_dn_phys != (u16)logical) {
            u16 span = (u16)(snap_w - snap_r);
            u16 dp = (u16)(rx_dn_phys - snap_r);
            u16 dl = (u16)((u16)logical - snap_r);
            u16 gap = (u16)(dl - dp);
            u16 back;

            if (dp <= span && dl <= span && dp < dl && gap <= 96) {
                back = (u16)(flow.rx_next - gap);
                if ((int16_t)(back - flow.rx_base) >= 0) {
                    spi_flow_rx_restart(&flow, back);
                    logical = (u32)snap_r + (u32)(u16)(flow.rx_next - flow.rx_base);
                } else {
                    rx_dn_phys = RX_DN_IDX_INVALID;
                }
            } else {
                rx_dn_phys = RX_DN_IDX_INVALID;
            }
        }
        pos = (rx_dn_phys != RX_DN_IDX_INVALID) ? (u32)rx_dn_phys : logical;
        blen = spi_flow_rx_unsent(&flow);
        if (blen > max_len)
            blen = max_len;
        avail = dn_unread(pos, snap_w, snap_r);
        if (avail == 0 && (u16)pos != (u16)logical) {
            rx_dn_phys = RX_DN_IDX_INVALID;
            pos = logical;
            avail = dn_unread(pos, snap_w, snap_r);
        }
        /* 460800 约 50ms 只进 2304 字节。未发计数若大于写指针前的字节，
           请求 4096 会把上一圈抄进本块。对齐只缩短，放在钳位之后。 */
        if (blen > avail)
            blen = avail;
        if (blen > (PT_DN_BOUNCE - 1))
            blen = (u16)(PT_DN_BOUNCE - 1);
        blen = spi_blk_dn_dma_len(blen);
        got = 0;
        arm_crc = 0xFFFF;
        if (blen)
            got = dn_copy_crc(dn_bounce, pos, blen, snap_w, snap_r, &arm_crc);
        if (got < blen)
            blen = spi_blk_dn_dma_len(got);
        if (blen && blen < got)
            arm_crc = dn_crc_slices(dn_bounce, blen);
    }
    if (blen == 0) {
        b[0] = SPI_BLK_PHASE_ARM;
        b[1] = SPI_BLK_ST_EMPTY;
        b[2] = id;
        spi_put_be16(b + 3, rx_ack);
        spi_put_be16(b + 5, 0);
        spi_put_be16(b + 7, 0);
        spi_put_be16(b + 9, 0);
        dn_reply((u8)(SPI_CMD_BLK_DN | SPI_CMD_RSP), in->seq, b, 11);
        armed = 0;
        return;
    }
    armed = 1;
    arm_id = id;
    arm_len = blen;
    dn_armed = 1;
    dn_arm_valid = 1;
    dn_arm_pos = (u16)pos;
    dn_arm_off = flow.rx_next;
    dn_arm_wait = 0;
    pt_phase = PT_PH_IDLE;
    dn_diag_push_arm(rx_ack, pos, blen, arm_crc);
    b[0] = SPI_BLK_PHASE_ARM;
    b[1] = SPI_BLK_ST_OK;
    b[2] = id;
    spi_put_be16(b + 3, flow.rx_next);
    spi_put_be16(b + 5, blen);
    spi_put_be16(b + 7, arm_crc);
    spi_put_be16(b + 9, dn_unread((u32)(u16)pos + blen, rx_w, rx_r));
    dn_reply((u8)(SPI_CMD_BLK_DN | SPI_CMD_RSP), in->seq, b, 11);
    (void)rewind;
}

AT_SPI
static void flush_rings(u8 bits)
{
    GLOBAL_INT_DISABLE();
    if (bits & SPI_FLUSH_TX) {
        tx_uart = tx_commit;
        tx_w = tx_commit;
    }
    if (bits & SPI_FLUSH_RX) {
        rx_r = rx_w;
        flow.rx_base = flow.rx_end;
        flow.rx_next = flow.rx_end;
        rx_dn_phys = RX_DN_IDX_INVALID;
        dn_arm_clear();
        xd_push(5, 0, 0, flow.rx_base, flow.rx_next, flow.rx_next, flow.e1, flow.e2, flow.hist, 0, 0);
    }
    if ((bits & SPI_FLUSH_ZERO) == SPI_FLUSH_ZERO) {
        /* 停掉还在跑的块。dma_hw_byte 在 SRAM，这里已经关中断。 */
        if (dma_on)
            dma_hw_byte();
        dma_on = 0;
        dma_exit = 0;
        dma_started = 0;
        dma_done = 0;
        dma_abort = 0;
        go_up_on = 0;
        go_dn_on = 0;
        go_up_seq = 0;
        go_dn_seq = 0;
        prev_id = 0;
        prev_st = SPI_BLK_ST_NONE;
        rx_r = rx_w = 0;
        tx_w = tx_commit = tx_uart = 0;
        ring_gen++;
        dma_hold = 0;
        armed = 0;
        flags = (u8)(flags & (u8)~(SPI_FL_RX_OVF | SPI_FL_UART_ERR));
        /* spi_flow_init 在 Flash，关中断时不能调用。幂等表也在 Flash，调用方清。 */
        flow.tx_expect = 0;
        flow.rx_base = 0;
        flow.rx_next = 0;
        flow.rx_end = 0;
        rx_dn_phys = RX_DN_IDX_INVALID;
        dn_arm_clear();
        flow.e1 = 0;
        flow.e2 = 0;
        flow.hist = 0;
        dn_diag_clear();
    }
    GLOBAL_INT_RESTORE();
}

static void put_fw_info(u8 *p)
{
    u32 remain;

    p[0] = SPI_VERSION;
    p[1] = (u8)(PT_FW_DIRTY ? 1 : 0);
    spi_put_be32(p + 2, (u32)PT_FW_BUILD);
    spi_put_be32(p + 6, (u32)PT_BUILD_UNIX);
    remain = (u32)&__sram_size - (u32)&__comm_size - (u32)&__bss_size;
    spi_put_be32(p + 10, remain);
}

static void on_ctrl(const spi_frame_t *in)
{
    u8 sub;
    u8 b[SPI_PAYLOAD_MAX];
    u32 baud;

    if (in->len < 1) {
        err_code(in->seq, SPI_ERR_BAD_LEN);
        return;
    }
    sub = in->data[0];
    b[0] = sub;
    b[1] = 0;
    if (sub == SPI_CTRL_RESET) {
        err_code(in->seq, SPI_ERR_NOT_SUPPORTED);
        return;
    }
    if (sub == SPI_CTRL_MCU_RESET) {
        if (in->len < 3) {
            err_code(in->seq, SPI_ERR_BAD_LEN);
            return;
        }
        if (in->data[1] != 0xA5 || in->data[2] != 0x5A) {
            err_code(in->seq, SPI_ERR_PARAM);
            return;
        }
        reply(SPI_CMD_CTRL, in->seq, b, 2);
        reset_req = 1;
        return;
    }
    if (sub == SPI_CTRL_BAUD) {
        if (in->len < 5) {
            err_code(in->seq, SPI_ERR_BAD_LEN);
            return;
        }
        if (modem_state != 3 && modem_state != 4) {
            err_code(in->seq, SPI_ERR_BUSY);
            return;
        }
        baud = spi_get_be32(in->data + 1);
        baud_target = baud;
        baud_pending = 1;
        modem_state = 2;
        flags = (u8)(flags & (u8)~SPI_FL_MODEM_READY);
        spi_put_be32(b + 2, baud ? baud : UART1_IPR_TARGET);
        reply(SPI_CMD_CTRL, in->seq, b, 6);
        return;
    }
    if (sub == SPI_CTRL_FLUSH) {
        u8 bits;
        u32 sid;
        int fresh;
        if (in->len < 2) {
            err_code(in->seq, SPI_ERR_BAD_LEN);
            return;
        }
        bits = in->data[1];
        sid = spi_flush_session_id(in->data, in->len);
        fresh = spi_session_is_new(spi_slave_session(), sid);
        /* 新会话一律归零，不看主机有没有把 bit2 带齐。 */
        if (fresh)
            bits = (u8)(SPI_FLUSH_TX | SPI_FLUSH_RX | SPI_FLUSH_ZERO);
        if ((bits & SPI_FLUSH_ZERO) && (bits & (SPI_FLUSH_TX | SPI_FLUSH_RX)) != (SPI_FLUSH_TX | SPI_FLUSH_RX)) {
            err_code(in->seq, SPI_ERR_PARAM);
            return;
        }
        flush_rings(bits);
        if (bits & SPI_FLUSH_ZERO)
            spi_slave_idem_clear();
        if (fresh)
            spi_slave_session_set(sid);
        spi_put_be16(b + 2, flow.tx_expect);
        spi_put_be16(b + 4, flow.rx_base);
        spi_put_be16(b + 6, flow.rx_next);
        put_fw_info(b + 8);
        spi_put_be32(b + 22, sid);
        reply(SPI_CMD_CTRL, in->seq, b, SPI_FLUSH_RSP_LEN);
        return;
    }
    if (sub == SPI_CTRL_HINT) {
        if (in->len < 3) {
            err_code(in->seq, SPI_ERR_BAD_LEN);
            return;
        }
        blk_hint = spi_get_be16(in->data + 1);
        reply(SPI_CMD_CTRL, in->seq, b, 2);
        return;
    }
    if (sub == SPI_CTRL_CLEAR) {
        flags = (u8)(flags & (u8)~(SPI_FL_RX_OVF | SPI_FL_UART_ERR));
        c_ok = c_size = c_crc = c_fmt = 0;
        c_rx_drop = c_uart = c_uart_cap = c_blk_ok = c_blk_fail = 0;
        c_uart_slices = 0;
        ovf_clear();
        c_rewind = c_hs_fail = c_spi_reset = c_blk_abort = 0;
        reply(SPI_CMD_CTRL, in->seq, b, 2);
        return;
    }
    if (sub == SPI_CTRL_INFO) {
        put_fw_info(b + 2);
        reply(SPI_CMD_CTRL, in->seq, b, 16);
        return;
    }
    if (sub == SPI_CTRL_XFER_DIAG) {
        u8 slot = 0;
        u8 k;
        u8 cnt = 0;
        if (in->len >= 2)
            slot = in->data[1];
        b[0] = SPI_CTRL_XFER_DIAG;
        b[1] = 0;
        if (slot == 0xFF) {
            sync_rx_end();
            spi_put_be16(b + 2, xd_count);
            spi_put_be16(b + 4, xd_total);
            b[6] = xd_head;
            b[7] = XD_SLOTS;
            spi_put_be16(b + 8, flow.rx_base);
            spi_put_be16(b + 10, flow.rx_next);
            spi_put_be16(b + 12, flow.rx_end);
            spi_put_be16(b + 14, flow.e1);
            spi_put_be16(b + 16, flow.e2);
            b[18] = flow.hist;
            b[19] = 0;
            spi_put_be16(b + 20, c_rewind);
            reply(SPI_CMD_CTRL, in->seq, b, 22);
            return;
        }
        for (k = 0; k < 2 && (u16)(slot + k) < xd_count; k++) {
            u8 idx = (u8)((xd_head + XD_SLOTS - 1 - (slot + k)) % XD_SLOTS);
            xd_fill(&xd[idx], b + 3 + k * 24);
            cnt++;
        }
        b[2] = cnt;
        reply(SPI_CMD_CTRL, in->seq, b, (u16)(3 + cnt * 24));
        return;
    }
    if (sub == SPI_CTRL_DN_DIAG) {
        u8 slot = 0;
        u8 n;
        if (in->len >= 2)
            slot = in->data[1];
        n = dn_diag_fill(slot, b + 2);
        if (n == 0) {
            err_code(in->seq, SPI_ERR_PARAM);
            return;
        }
        b[0] = SPI_CTRL_DN_DIAG;
        b[1] = 0;
        reply(SPI_CMD_CTRL, in->seq, b, (u16)(2 + n));
        return;
    }
    if (sub == SPI_CTRL_OVF) {
        u8 slot = 0xFF;
        u8 idx;
        const pt_wl_t *e;
        if (in->len >= 2)
            slot = in->data[1];
        b[0] = SPI_CTRL_OVF;
        b[1] = slot;
        if (slot == 0xFF) {
            spi_put_be16(b + 2, c_drop_ph[0]);
            spi_put_be16(b + 4, c_drop_ph[1]);
            spi_put_be16(b + 6, c_drop_ph[2]);
            spi_put_be16(b + 8, c_drop_ph[3]);
            spi_put_be16(b + 10, peak_used);
            spi_put_be16(b + 12, peak_unsent);
            spi_put_be32(b + 14, fd_tick);
            b[18] = fd_phase;
            b[19] = fd_valid;
            spi_put_be16(b + 20, fd_rx_w);
            spi_put_be16(b + 22, fd_rx_r);
            spi_put_be16(b + 24, fd_base);
            spi_put_be16(b + 26, fd_next);
            spi_put_be16(b + 28, fd_end);
            spi_put_be16(b + 30, fd_blk);
            reply(SPI_CMD_CTRL, in->seq, b, 32);
            return;
        }
        /* 0xFD：握手收了多少字节。rx_bytes 含 ISR/轮询/BT 钩子。
           isr_n 只计 uart_isr 进入次数。poll_n 只计主循环握手排空的字节。
           接着是 UART1CON、PICCON、PICEN、PICPR，和最早 8 个原始字节。 */
        if (slot == 0xFD) {
            b[0] = SPI_CTRL_OVF;
            b[1] = 0xFD;
            spi_put_be32(b + 2, uart_rx_bytes);
            spi_put_be32(b + 6, uart_isr_n);
            spi_put_be32(b + 10, uart_poll_n);
            spi_put_be32(b + 14, UART1CON);
            spi_put_be32(b + 18, PICCON);
            spi_put_be32(b + 22, PICEN);
            spi_put_be32(b + 26, PICPR);
            memcpy(b + 30, uart_raw, 8);
            b[38] = uart_raw_n;
            /* [39..42] 读 DATA 次数，[43..46] bcnt=0 且 bit9 仍置的次数。 */
            spi_put_be32(b + 39, uart1_rx_pop_cnt());
            spi_put_be32(b + 43, uart1_rx_bcnt0_bit9_cnt());
            reply(SPI_CMD_CTRL, in->seq, b, 47);
            return;
        }
        if (slot == 0xFE) {
            spi_put_be16(b + 2, c_ucap_ph[0]);
            spi_put_be16(b + 4, c_ucap_ph[1]);
            spi_put_be16(b + 6, c_ucap_ph[2]);
            spi_put_be16(b + 8, c_ucap_ph[3]);
            spi_put_be32(b + 10, fu_tick);
            b[14] = fu_phase;
            b[15] = fu_valid;
            spi_put_be16(b + 16, fu_rx_w);
            spi_put_be16(b + 18, fu_rx_r);
            spi_put_be16(b + 20, fu_base);
            spi_put_be16(b + 22, fu_next);
            spi_put_be16(b + 24, fu_end);
            spi_put_be16(b + 26, fu_blk);
            spi_put_be16(b + 28, wl_count);
            reply(SPI_CMD_CTRL, in->seq, b, 30);
            return;
        }
        if (slot >= wl_count) {
            err_code(in->seq, SPI_ERR_PARAM);
            return;
        }
        idx = (u8)((wl_head + PT_WL_N - 1 - slot) % PT_WL_N);
        e = &wl[idx];
        spi_put_be32(b + 2, e->tick);
        spi_put_be16(b + 6, e->rx_w);
        spi_put_be16(b + 8, e->rx_r);
        spi_put_be16(b + 10, e->rx_base);
        spi_put_be16(b + 12, e->rx_next);
        spi_put_be16(b + 14, e->rx_end);
        b[16] = e->phase;
        b[17] = e->kind;
        reply(SPI_CMD_CTRL, in->seq, b, 18);
        return;
    }
    err_code(in->seq, SPI_ERR_PARAM);
}

void pt_on_frame(const spi_frame_t *in)
{
    if (!in)
        return;
    if (in->cmd == SPI_CMD_STATUS) {
        on_status(in);
        return;
    }
    if (in->cmd == SPI_CMD_XFER) {
        on_xfer(in);
        return;
    }
    if (in->cmd == SPI_CMD_BLK_UP) {
        on_blk_up(in);
        return;
    }
    if (in->cmd == SPI_CMD_BLK_DN) {
        pt_fast_blk_dn(in);
        return;
    }
    if (in->cmd == SPI_CMD_CTRL) {
        on_ctrl(in);
        return;
    }
    if (in->cmd >= 3 && in->cmd <= 7) {
        err_code(in->seq, SPI_ERR_BAD_CMD);
        return;
    }
    err_code(in->seq, SPI_ERR_BAD_CMD);
}

static int pull_ok(void)
{
    u16 n = 0;
    int got = 0;
    u8 prev = 0;
    u8 seen = 0;
    while (rx_r != rx_w) {
        u8 ch = rx_mem[rx_r & PT_RX_MASK];
        rx_r++;
        n++;
        /* 同一字节连着出现是保持寄存器被读了多遍，不是 AT 里的第二个字符。 */
        if (seen && ch == prev)
            continue;
        seen = 1;
        prev = ch;
        if (hs_ok == 0 && ch == 'O')
            hs_ok = 1;
        else if (hs_ok == 1 && ch == 'K')
            got = 1;
        else
            hs_ok = 0;
    }
    if (n)
        rx_dn_phys = RX_DN_IDX_INVALID;
    flow.rx_base = (u16)(flow.rx_base + n);
    flow.rx_next = flow.rx_base;
    flow.rx_end = (u16)(flow.rx_base + (u16)(rx_w - rx_r));
    return got;
}

static void hs_send(const char *s)
{
    /* 换速前环里的字节是旧波特率下的半帧，不能拿来对 OK。 */
    rx_r = rx_w;
    flow.rx_base = flow.rx_next = flow.rx_end = 0;
    rx_dn_phys = RX_DN_IDX_INVALID;
    uart1_send_str(s);
    hs_at = pt_ms();
    hs_ok = 0;
}

/* 从 115200 的 AT 重新开始。失败后也走这里，不把 modem 写成就绪。 */
static void hs_begin(void)
{
    uart_baud = 115200;
    uart1_set_baud(115200);
    modem_state = 1;
    hs_step = 0;
    flags = (u8)(flags & (u8)~SPI_FL_MODEM_READY);
    hs_send("AT\r");
}

/* 这一轮没拿到 OK。保持未就绪，过 PT_HS_RETRY_MS 再由 handshake 重试。 */
/* RESET_N / PWRKEY 没接到 658（CTRL sub1 回 NOT_SUPPORTED）。
   4G 电源是 PA6 4G_PWREN，SY8113 EN。连续失败后再拉低 0.8s。 */
static void modem_power_cycle(void)
{
    u32 t0;

    GPIOACLR = BIT(6);
    t0 = pt_ms();
    while ((u32)(pt_ms() - t0) < 800) {
        WDT_CLR();
    }
    GPIOASET = BIT(6);
    GPIOADIR &= ~BIT(6);
    t0 = pt_ms();
    while ((u32)(pt_ms() - t0) < 4000) {
        WDT_CLR();
    }
}

static void hs_give_up(void)
{
    baud_pending = 0;
    c_hs_fail++;
    flags = (u8)(flags & (u8)~SPI_FL_MODEM_READY);
    modem_state = 4;
    hs_at = pt_ms();
    if (!modem_pwr_once && c_hs_fail >= 4) {
        modem_pwr_once = 1;
        modem_power_cycle();
        hs_at = pt_ms();
    }
}

/* 默认 AT+IPR 目标是 UART1_IPR_TARGET（460800），不是 921600。
   e95f56fe：460800 透传 64KB×3、256KB md5 匹配且 rx_drop=0，kbps_read≥20。
   921600 只在确认失败时退到 UART1_IPR_ALT，或主机 CTRL SET_BAUD 显式切换。
   AT+IPR：AT_Commands_Reference_Guide_4G_Series_V2.0.7.pdf §3.20 p.37。
   结果码发出后新速率才生效，所以先等 OK 再改本地 UART。
   p.38 只写 ML307X/Y 的 AT+IPR=0 重启后生效。非 0 掉电是否保存，该节没写。
   上电路径三条都探：115200，460800，921600（旧速率）。探到后仍拉回 460800。 */
#define PT_BAUD_SAFE    115200u

static void hs_ready(void)
{
    rx_r = rx_w = 0;
    flow.rx_base = flow.rx_next = flow.rx_end = 0;
    flow.hist = 0;
    rx_dn_phys = RX_DN_IDX_INVALID;
    modem_state = 3;
    flags = (u8)(flags | SPI_FL_MODEM_READY);
}

static void hs_at_baud(u32 baud, u8 step)
{
    uart_baud = baud;
    uart1_set_baud(baud);
    modem_state = 2;
    hs_step = step;
    hs_send("AT\r");
}

static void hs_ipr(u32 baud, u8 step)
{
    char cmd[28];

    snprintf(cmd, sizeof cmd, "AT+IPR=%u\r", (unsigned)baud);
    modem_state = 2;
    hs_step = step;
    hs_send(cmd);
}

static void handshake(void)
{
    u32 now = pt_ms();
    if (modem_state == 3)
        return;
    if (modem_state == 4) {
        if ((u32)(now - hs_at) < PT_HS_RETRY_MS)
            return;
        hs_begin();
        return;
    }
    if (modem_state == 0) {
        if ((u32)(now - boot_at) < PT_BOOT_MS)
            return;
        hs_begin();
        return;
    }
    if (pull_ok()) {
        if (modem_state == 1 && hs_step == 0) {
            hs_ipr(UART1_IPR_TARGET, 1);
            return;
        }
        /* 1/5：AT+IPR=460800 的 OK 还在旧速率上。随后才切本地。 */
        if (hs_step == 1 || hs_step == 5) {
            hs_at_baud(UART1_IPR_TARGET, 2);
            return;
        }
        /* 2：460800 上确认 AT。3：115200 无应答，模组已经在 460800。 */
        if (hs_step == 2 || hs_step == 3)
            hs_ready();
        /* 4：探到旧的 UART1_IPR_ALT。再试一次升到 460800，失败就留在 ALT。 */
        else if (hs_step == 4)
            hs_ipr(UART1_IPR_TARGET, 5);
        /* 6：AT+IPR=UART1_IPR_ALT 的 OK。7/8：恢复速率上的确认 AT。 */
        else if (hs_step == 6)
            hs_at_baud(UART1_IPR_ALT, 7);
        else if (hs_step == 7 || hs_step == 8)
            hs_ready();
        return;
    }
    if ((u32)(now - hs_at) < 1500)
        return;
    if (modem_state == 1 && hs_step == 0) {
        hs_at_baud(UART1_IPR_TARGET, 3);
        return;
    }
    if (hs_step == 3) {
        hs_at_baud(UART1_IPR_ALT, 4);
        return;
    }
    if (hs_step == 5) {
        hs_at_baud(UART1_IPR_ALT, 7);
        return;
    }
    if (hs_step == 1 || hs_step == 2) {
        hs_ipr(UART1_IPR_ALT, 6);
        return;
    }
    if (hs_step == 4 || hs_step == 6) {
        hs_at_baud(PT_BAUD_SAFE, 8);
        return;
    }
    hs_give_up();
}

static void baud_job(void)
{
    if (!baud_pending)
        return;
    if (hs_step == 10) {
        if (!pull_ok()) {
            if ((u32)(pt_ms() - hs_at) < 1500)
                return;
            hs_give_up();
            return;
        }
        if (baud_target == 0)
            baud_target = UART1_IPR_TARGET;
        uart_baud = baud_target;
        uart1_set_baud(uart_baud);
        hs_step = 11;
        hs_send("AT\r");
        return;
    }
    if (hs_step == 11) {
        if (pull_ok()) {
            baud_pending = 0;
            modem_state = 3;
            return;
        }
        if ((u32)(pt_ms() - hs_at) < 1500)
            return;
        /* 本地 UART 已经切到 baud_target。确认 AT 的 OK 可能被主机 BLK_DN 抽走。
           这时再 hs_give_up 会从 115200 重握手，超时后退到 UART1_IPR_ALT，
           并把 AT+IPR 写进正在进行的透传。停在当前速率，回到就绪。 */
        baud_pending = 0;
        c_hs_fail++;
        modem_state = 3;
    }
}

static void uart_tx(void)
{
    u16 n;
    u16 budget;
    u8 pending;
    u32 t0;

    if (modem_state != 3)
        return;
    if (tx_uart == tx_commit)
        return;
    /* UART1 没有 TX DMA。有控制帧等着时先写一段再回去组回复；
       没有帧就一直写，最多约 8ms，免得挡住 CS 超时和喂狗。
       TODO(softap-proxy): MQTT、HTTP 和多路 MIP connect_id 共用这一条 UART。
       固件不区分会话，也不进入模组数据透传。预算仍是下面的 PT_UART_BUDGET / 整环。
       连接数和缓冲上限待定，PT_SOFTAP_PROXY 打开后也不改这里。
       见 docs/softap-4g-whitelist-proxy.md。 */
    pending = spi_slave_frame_pending();
    budget = pending ? PT_UART_BUDGET : PT_TX_CAP;
    t0 = pt_ms();
    n = 0;
    while (tx_uart != tx_commit && n < budget) {
        if (!(UART1CON & BIT(8))) {
            if (!pending && spi_slave_frame_pending())
                return;
            if ((u32)(pt_ms() - t0) >= PT_UART_IDLE_MS)
                return;
            continue;
        }
        UART1DATA = tx_mem[tx_uart & PT_TX_MASK];
        tx_uart++;
        n++;
    }
}

void pt_init(void)
{
    memset(&flow, 0, sizeof flow);
    rx_w = rx_r = 0;
    uart_rx_bytes = 0;
    uart_isr_n = 0;
    uart_poll_n = 0;
    uart_raw_n = 0;
    modem_pwr_once = 0;
    tx_w = tx_commit = tx_uart = 0;
    flags = 0;
    modem_state = 0;
    uart_baud = 115200;
    boot_at = pt_ms();
    prev_st = SPI_BLK_ST_NONE;
    cs_hold = 0;
    cs_fired = 0;
    bad_n = 0;
    reset_req = 0;
    go_up_on = 0;
    go_up_seq = 0;
    go_dn_on = 0;
    go_dn_seq = 0;
    dma_hold = 0;
    ring_gen = 0;
    dma_gen = 0;
    dma_exit = 0;
    dma_started = 0;
    dma_prog = 0;
    dma_cnt_ok = 0;
    dma_t0_pend = 0;
    c_spi_reset = 0;
    c_blk_abort = 0;
}

static void watch_cs(void)
{
    u32 now;

    if (SPI_CS_IS_HIGH()) {
        cs_hold = 0;
        cs_fired = 0;
        return;
    }
    now = pt_ms();
    if (!cs_hold) {
        cs_hold = 1;
        cs_t0 = now;
        return;
    }
    if (cs_fired)
        return;
    if ((u32)(now - cs_t0) < PT_CS_LOW_MS)
        return;
    cs_fired = 1;
    dma_force();
}

static void baud_start(void)
{
    char cmd[28];
    u32 baud = baud_target ? baud_target : UART1_IPR_TARGET;
    snprintf(cmd, sizeof cmd, "AT+IPR=%u\r", (unsigned)baud);
    modem_state = 2;
    flags = (u8)(flags & (u8)~SPI_FL_MODEM_READY);
    hs_step = 10;
    hs_send(cmd);
}

void pt_poll(void)
{
    u32 now;

    /* 握手（modem!=3）主循环再读最多 4 字节。就绪后只留 IRQ、BT 钩子和 SPI FIQ。
       三条路都进 uart1_poll_rx_cap：RX_BCNT>0 才读 DATA，读完再 CRXPND。 */
    {
        u32 before = uart_rx_bytes;
#if PT_UART1_RX_POLL
        spi_uart_drain_slices(0);
#else
        if (modem_state != 3)
            (void)uart1_poll_rx_cap(4);
#endif
        uart_poll_n += uart_rx_bytes - before;
    }
    /* 下行 DMA 突发期间 SPI FIQ 可能占满 CPU，UART IRQ 排不进 16 字节 FIFO。
       主循环能跑到这里就把 FIFO 搬进环，避免这一块和下一块之间缺字节。 */
    if (dma_on && dma_dir == 2) {
        u8 k;
        for (k = 0; k < 4; k++) {
            if (!uart1_poll_rx_cap(PT_UART_SLICE))
                break;
        }
    }
    if (dn_armed && !dma_on) {
        if (!dn_arm_wait) {
            dn_arm_wait = 1;
            dn_arm_t0 = pt_ms();
        } else if ((u32)(pt_ms() - dn_arm_t0) >= 150) {
            /* GO 没来。放开 XFER，主机可以重新 ARM。 */
            armed = 0;
            arm_len = 0;
            dn_arm_clear();
        }
    } else if (dma_on) {
        dn_arm_wait = 0;
    }
    if (fd_tick_pend) {
        fd_tick = pt_ms();
        fd_tick_pend = 0;
        wl_push(fd_tick, fd_phase, 1);
    }
    if (fu_tick_pend) {
        fu_tick = pt_ms();
        fu_tick_pend = 0;
        wl_push(fu_tick, fu_phase, 2);
    }
    {
        u16 used = (u16)(rx_w - rx_r);
        u16 uns = spi_flow_rx_unsent(&flow);
        if (used > peak_used)
            peak_used = used;
        if (uns > peak_unsent)
            peak_unsent = uns;
    }
    now = pt_ms();
    if (modem_state == 3 && (wl_last == 0 || (u32)(now - wl_last) >= 20)) {
        wl_push(now, pt_phase, 0);
        wl_last = now;
    }
    if (dma_t0_pend) {
        dma_t0 = pt_ms();
        dma_t0_pend = 0;
    }
    watch_cs();
    dma_poll_cs();
    if (dma_on && !dma_started && !dma_t0_pend &&
        (u32)(pt_ms() - dma_t0) >= PT_DMA_START_MS)
        dma_abort_not_started();
    finish_dma();
    now = pt_ms();
    if (!SPI_CS_IS_HIGH()) {
        cs_idle_mark = 0;
    } else if (!cs_idle_mark) {
        cs_idle_mark = 1;
        cs_idle_t0 = now;
    } else if ((u32)(now - cs_idle_t0) >= PT_SPI_IDLE_MS) {
        spi_idle_recover();
        cs_idle_t0 = now;
    }
    if (baud_pending && hs_step < 10)
        baud_start();
    if (baud_pending)
        baud_job();
    else
        handshake();
    uart_tx();
    /* 下行非空不再单独拉高 PHY_INT。只有装好控制帧回复才拉高。 */
    if (reset_req) {
        WDT_RST();
    }
}

AT_SPI
void pt_fast_note_decode(int dec)
{
    if (dec == 0) {
        bad_n = 0;
        if (c_ok != 0xFFFF)
            c_ok++;
        return;
    }
    pt_dma_note_bad();
    if (dec == SPI_DEC_CRC) {
        if (c_crc != 0xFFFF)
            c_crc++;
    } else if (dec == SPI_DEC_LEN) {
        if (c_size != 0xFFFF)
            c_size++;
    } else {
        if (c_fmt != 0xFFFF)
            c_fmt++;
    }
}

void pt_note_decode(int dec)
{
    pt_fast_note_decode(dec);
}

