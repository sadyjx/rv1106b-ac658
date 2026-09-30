#include "include.h"
#include "port_spi_slave.h"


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
