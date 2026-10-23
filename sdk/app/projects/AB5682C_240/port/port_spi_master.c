#include "include.h"
#include "port_spi_master.h"
#include "port_pt.h"


static u32 spi_last_spin;
#if SPI_MASTER_PROBE
static u32 spi_last_cs;                     //CS 低的采样次数
#endif

void spi_master_init(void)
{
    CLKGAT1 |= BIT(12);                                     //打开 SPI1 时钟, 否则下面寄存器全是死的

    //选 G5 引脚组。FUNCMCON1 的 [11:8]~[23:20] 是 TMR5PWM0~3, [3:0] 是时钟输出映射,
    //所以只清 [7:4] 再填, 不整个赋值。
    FUNCMCON1 = (FUNCMCON1 & ~(0xF << 4)) | SPI1MAP_G5;

    //三根 SPI 脚: 切功能 IO + 开数字使能。
    //F 口的 DE 被 bsp_io_init() 清成 0 了(bsp_sys.c:392), 不补这口就是模拟态, 引脚不动。
    GPIOFFEN |= BIT(3) | BIT(2) | BIT(1);
    GPIOFDE  |= BIT(3) | BIT(2) | BIT(1);
    GPIOFDIR &= ~BIT(3);                                    //SCK  出
    GPIOFDIR &= ~BIT(1);                                    //MOSI 出
    GPIOFDIR |=  BIT(2);                                    //MISO 入
    GPIOFPD  |=  BIT(2);                                    //MISO 弱下拉, 从机没驱动时电平才是定的
    GPIOFCLR  =  BIT(3);                                    //CPOL=0, 时钟空闲低

    //CS: 普通 GPIO 输出, 空闲高。脚号在 config.h(SPI_CS_INIT_OUT 里含 FEN 清 0 / DE 置 1 /
    //DIR 出 / 拉高 四件事)。**注意 E 口的 DE 也被 bsp_io_init() 清成 0 了**(bsp_sys.c:391),
    //所以这一步不能省, 和上面 F 口那三根一样的道理。
    SPI_CS_INIT_OUT();

    SPI1BAUD = SPI_MASTER_BAUD;

    //主机(bit1=0) + 3线1bit(bit3:2=00) + 时钟空闲低(bit5=0) + 使能(bit0=1)。
    //除了 bit4 之外这个值抄的是 port_ws2812.c:45, 那份是能点亮的。
    //bit4(RXSEL) 见 port_spi_master.h 里 SPI_MASTER_RXSEL 那段: 要收就得置 1。
#if SPI_MASTER_RXSEL
    SPI1CON  = BIT(0) | BIT(4);
#else
    SPI1CON  = BIT(0);
#endif
    SPI1CPND = BIT(16);                                     //清完成标志, 免得第一次等待直接落空
}

//发一个字节, 返回同时收进来的那个。不管 CS。
static u8 spi_xfer(u8 dat)
{
    u32 spin = 0;
#if SPI_MASTER_PROBE
    u32 cs = 0;
#endif

    SPI1CPND = BIT(16);
    SPI1BUF  = dat;                                         //写这个寄存器就是启动一次收发

    //等这一字节走完。SPIPND 是 SPI1CON 的 bit16。
    //读数在 spi_master_test() 里打出来, 怎么判读那边有说明。
    while (!(SPI1CON & BIT(16))) {
#if SPI_MASTER_PROBE
      
        if (!SPI_CS_IS_HIGH()) {
            cs++;
        }
#endif
        if (++spin > 200000) {                              //兜底, 卡在这儿会被狗复位
            break;
        }
    }

    spi_last_spin = spin;
#if SPI_MASTER_PROBE
    spi_last_cs = cs;
#endif

    return (u8)SPI1BUF;
}


u32 spi_master_exchange_buf(const u8 *tx, u8 *rx, u32 len)
{
    u32 i;

    SPI_CS_LOW();
    delay_us(SPI_MASTER_CS_US);                         //给对端一点准备时间

    for (i = 0; i < len; i++) {
        u8 v = spi_xfer(tx ? tx[i] : 0xFF);
        if (rx) {
            rx[i] = v;
        }
    }

    delay_us(SPI_MASTER_CS_US);                         //等对端把最后一个字节搬走, 再抬 CS 收尾
    SPI_CS_HIGH();

    return len;
}

//发一个字节。就是上面那个的长度 1 版。
u8 spi_master_exchange(u8 tx)
{
    u8 rx = 0;

    spi_master_exchange_buf(&tx, &rx, 1);

    return rx;
}


static const u8 spi_tx_cmd[] = { 0x9F, 0x00, 0x01, 0x00 };
#define SPI_TX_CMD_LEN  (sizeof(spi_tx_cmd) / sizeof(spi_tx_cmd[0]))


void spi_master_test(void)
{
    u32 shot = 0;

    spi_master_init();

    printf("spi MASTER: SCK=PF3 MOSI=PF1 MISO=PF2 CS=PE3\r\n");
    printf("funcmcon1=%08x con=%08x baud=%d cmd=%02x%02x%02x%02x\r\n",
           (unsigned)FUNCMCON1, (unsigned)SPI1CON, (int)SPI_MASTER_BAUD,
           (int)spi_tx_cmd[0], (int)spi_tx_cmd[1],
           (int)spi_tx_cmd[2], (int)spi_tx_cmd[3]);

    while (1) {
        u32 t0 = pt_ms();
        u8  rx[SPI_TX_CMD_LEN];

        spi_master_exchange_buf(spi_tx_cmd, rx, SPI_TX_CMD_LEN);

        shot++;
        printf("[MASTER] #%d rx=%02x %02x %02x %02x spin=%d",
               (int)shot, (int)rx[0], (int)rx[1], (int)rx[2], (int)rx[3],
               (int)spi_last_spin);
#if SPI_MASTER_PROBE
        printf(" cs=%d", (int)spi_last_cs);
#endif
        printf("\r\n");

        //按 tick 等够一轮。t0 是发之前取的, 所以周期是"上一轮开始"到"这一轮开始",
        //不会因为日志长短越漂越长。
        while ((u32)(pt_ms() - t0) < SPI_MASTER_FRAME_MS) {
            WDT_CLR();
            delay_ms(1);
        }
    }
}
