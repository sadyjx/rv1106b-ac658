#ifndef _PORT_SPI_MASTER_H
#define _PORT_SPI_MASTER_H

//SPI1 主机, 两块板点对点, 本板出时钟。
//
//引脚用 SPI1MAP_G5 那一组:
//    PF3  SCK   出   ->  从机 PF3
//    PF1  MOSI  出   ->  从机 PF2
//    PF2  MISO  入   <-  从机 PF1
//    PE3  CS    出(普通 GPIO, 空闲高) -> 从机 PE3     **脚号只在 config.h 的 SPI_CS_* 宏里**
//SPI1 硬件不带片选, 所以 CS 自己拿 GPIO 驱动, 拉低/拉高的时机在 port_spi_master.c 里。

#define SPI_MASTER_SCK_HZ       100000      //时钟频率。从机不用设(时钟是主机给的)
#define SPI_MASTER_BAUD         (176000000 / SPI_MASTER_SCK_HZ - 1)     //Baud = Fsys/(BAUD+1)

#define SPI_MASTER_CS_US        10          //CS 拉低后/抬高前各留的空档(us)
#define SPI_MASTER_FRAME_MS     1000          //每轮间隔(ms)。100kHz 下一个字节才 80us, 值调小是为了好抓

//收进来的字节要不要存进 SPI1BUF, 也就是 SPI1CON 的 bit4(RXSEL)。
//  1 = 存 —— 只有这样才读得到 MISO 上的数据
//  0 = 不存 —— 只发不收
//这一位的准确含义没有文档可查, 是从 bsp_spi1flash.c 的用法反推的: spi1_getbyte() 收之前
//把这位置 1, spi1_sendbyte() 发之前清 0。**置 1 不影响发送** —— getbyte() 就是靠写一个
//dummy 字节(0xff)来产生那 8 个时钟的, 说明写 BUF 照样往 DO 上送。
//要是拿 PF1-PF2 短接做环回, 读回来仍是 0x00, 就把这里改成 0 再试一次。
#define SPI_MASTER_RXSEL        1

//等待时数一下 CS 低电平的采样次数(诊断用), 0=不数。
//注意它**只能**数 CS: CS 是普通 GPIO(PE3), 读引脚电平是准的; SCK/MOSI 那两根复用成
//SPI1 功能后读不到真实电平(实测恒为 0, 而当时链路完全正常), 所以那两个数
//已经删掉了。要看波形用示波器。
//另外**别拿这个数当"CS 真的动了"的证据**: 等待循环只在收发期间转, 所以它数到的几乎必然
//是低 —— "全程低"和"只在收发时低"在这儿长得一模一样。
#define SPI_MASTER_PROBE        1

void spi_master_init(void);                 //开机调一次
//发多个字节, **CS 全程拉低中间不抬**。要发"命令+参数"这种多字节的必须用它:
//CS 每抬一次, 对端(flash/从机)就把那当成一个新命令/新帧的开始。
//tx 为 NULL 时发 0xff(只造时钟), rx 为 NULL 时不收。返回发出的字节数。
u32  spi_master_exchange_buf(const u8 *tx, u8 *rx, u32 len);
u8   spi_master_exchange(u8 tx);            //发一个字节: 拉 CS -> 收发 -> 抬 CS
void spi_master_test(void);                 //测试循环, 死循环

#endif
