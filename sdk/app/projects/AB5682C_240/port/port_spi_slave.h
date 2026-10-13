#ifndef _PORT_SPI_SLAVE_H
#define _PORT_SPI_SLAVE_H


#define SPI_SLAVE_IDLE_MS       2000

void spi_slave_init(void);                  //开机调一次
void spi_slave_test(void);                  //独立测试循环, 死循环(只在 SPI_DEMO_EN=1 时编进来)

u16  spi_slave_drain(void);
u8   spi_slave_frame_pending(void);


u16  spi_slave_frame_take(const u8 **buf, u32 *seq);

void spi_slave_log(void);

/* 丢掉上一帧回复。只在主循环调用，不要在关中断或 ISR 里调用。 */
void spi_slave_idem_clear(void);
u32  spi_slave_session(void);
void spi_slave_session_set(u32 id);
void spi_slave_reply(u8 cmd, u16 seq, const u8 *data, u16 len);
void spi_slave_reply_err(u16 seq, const u8 *data, u16 len);
/* wire_cmd 已是线上的命令字节（成功回复带 SPI_CMD_RSP，错误是 SPI_CMD_ERR）。
   整段在 SRAM，BLK_DN 快路用它装 MISO 并按「回复已就绪」决定 PHY_INT。 */
void spi_slave_reply_fast(u8 wire_cmd, u16 seq, const u8 *data, u16 len);
/* 调用方已经关 SPI 字节中断。DMA 回到逐字节时丢掉残留，预装一帧合法回复，不拉 PHY_INT。 */
void spi_slave_dma_discard_rx(void);
/* 整段在 SRAM。停 DMA、SPI1CON 回到逐字节全双工，MISO 预装 BAD_FRAME。不复位 MCU。 */
void spi_slave_hw_reset(void);

#endif
