#include "include.h"
#include "port_ws2812.h"

//暂存区: 每颗灯珠 9 字节, 开头多留 1 字节做传输前的预热
static u8 ws2812_buf[WS2812_MAX_LED * 9 + 1];

///把 1 个字节(高位先出)展开成 3 个字节的 SPI 码流
//灯珠位 0 -> SPI 位 100, 灯珠位 1 -> SPI 位 110
static void ws2812_byte_encode(u8 val, u8 *out)
{
    u32 bits = 0;
    u8 i;

    for (i = 0; i < 8; i++) {
        bits = (bits << 3) | ((val & 0x80) ? 0x6 : 0x4);
        val <<= 1;
    }

    out[0] = bits >> 16;
    out[1] = bits >> 8;
    out[2] = bits;
}

void ws2812_init(void)
{
    printf("3333\n");
    CLKGAT1 |= BIT(12);                             //打开 SPI1 时钟

    GPIOAFEN &= ~BIT(2);                            //PA2 先做普通 IO 输出低, 避免复用切换瞬间的毛刺
    GPIOADE  |=  BIT(2);
    GPIOADIR &= ~BIT(2);
    GPIOACLR  =  BIT(2);

    FUNCMCON1 = 0xf0;                               //clear SPI1 mapping
    FUNCMCON1 = SPI1MAP_G6;                         //SPI1CLK(PA4), SPI1DI(PA3), SPI1DO(PA2)

    GPIOAFEN |= (BIT(4) | BIT(2) | BIT(3));         //CLK MOSI MISO 复用为 SPI1 功能
    GPIOADE  |= (BIT(4) | BIT(2) | BIT(3));
    GPIOADIR |= BIT(3);                             //MISO 输入
    GPIOACLR  = BIT(4);                             //CLK 空闲低
    GPIOADIR &= ~(BIT(4) | BIT(2));                 //CLK MOSI 输出
    GPIOAPU  |= BIT(4);

    SPI1BAUD = WS2812_BAUD;                         //波特率 = Fsys / (SPI1BAUD + 1)
    SPI1CON  = BIT(0);                              //主机, 3线1bit, 发送, 时钟空闲低, 使能

    printf("0000\n");
}

void ws2812_show(const u8 *grb, u16 cnt)
{
    u16 i;
    u8 *p = ws2812_buf;

    if (grb == NULL || cnt == 0) {
        return;
    }
    if (cnt > WS2812_MAX_LED) {
        cnt = WS2812_MAX_LED;
    }

    *p++ = 0x00;                                    //预热字节, 让 SPI 先空跑一拍, 保证第一个符号的脉宽完整
    for (i = 0; i < cnt * 3; i++) {
        ws2812_byte_encode(grb[i], p);
        p += 3;
    }

    SPI1CPND = BIT(16);                             //清 pending, 否则上一次的完成标志会让下面直接跑过去
    SPI1CON &= ~BIT(4);                             //发送
    SPI1DMAADR = DMA_ADR(ws2812_buf);
    SPI1DMACNT = cnt * 9 + 1;                       //写入该寄存器即启动 DMA 发送
    while (!(SPI1CON & BIT(16)));                   //等发送完成

    delay_us(WS2812_RESET_US);                      //帧间复位: 拉低 >50us 让灯珠锁存
}

//---------------------------------------------------------------------
//示例程序: 1 颗灯珠, 一直显示 GRB(100, 0, 0)
//按下标看是 G=100, R=0, B=0 -> 绿色。要显示红/蓝就把 100 挪到对应位置:
//   红 (0,100,0)   绿 (100,0,0)   蓝 (0,0,100)
//注意: 这里必须喂狗。看门狗默认就是开的(WDTEN/WDTRSTEN 默认 1, 2048ms 超时),
//      平时是 func_run() 在喂; 这个示例不进 func_run, 不喂的话 2 秒被复位一次 ——
//      复位后重启又亮成同一个颜色, 肉眼看不出来, 但串口会每 2 秒重打一遍开机信息。
//---------------------------------------------------------------------
void ws2812_demo(void)
{
    u8 grb[3] = {100, 0, 0};        //G, R, B

    while (1) {
        WDT_CLR();
        ws2812_show(grb, 1);
        delay_ms(500);              //每次重发一遍, 防止中途被干扰拉花
    }
}
