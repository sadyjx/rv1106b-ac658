#ifndef _PORT_SPI_SLAVE_H
#define _PORT_SPI_SLAVE_H


#define SPI_SLAVE_IDLE_MS       2000

void spi_slave_init(void);                  //开机调一次
void spi_slave_test(void);                  //独立测试循环, 死循环(只在 SPI_DEMO_EN=1 时编进来)

u16  spi_slave_drain(void);


u16  spi_slave_frame_take(const u8 **buf, u32 *seq);

void spi_slave_log(void);

#if SPI_PROTO_MODE
void spi_slave_down_push(const u8 *buf, u16 len);
#endif

#endif
