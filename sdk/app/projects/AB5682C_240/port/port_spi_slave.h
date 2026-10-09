#ifndef _PORT_SPI_SLAVE_H
#define _PORT_SPI_SLAVE_H


#define SPI_SLAVE_IDLE_MS       2000

void spi_slave_init(void);                  //开机调一次
void spi_slave_test(void);                  //独立测试循环, 死循环(只在 SPI_DEMO_EN=1 时编进来)

u16  spi_slave_drain(void);
u8   spi_slave_frame_pending(void);


u16  spi_slave_frame_take(const u8 **buf, u32 *seq);

void spi_slave_log(void);

void spi_slave_reply(u8 cmd, u16 seq, const u8 *data, u16 len);
void spi_slave_reply_err(u16 seq, const u8 *data, u16 len);
/* 调用方已经关中断。DMA 回到逐字节时丢掉残留，不计 short。 */
void spi_slave_dma_discard_rx(void);

#endif
