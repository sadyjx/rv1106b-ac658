#ifndef _PORT_PT_H
#define _PORT_PT_H

#include "include.h"
#include "spi_proto.h"

// 1：BLK_DN 原始突发前多发一个 0xA5，主机多打一个时钟并丢掉。默认关。
#ifndef PT_BLK_DN_PAD
#define PT_BLK_DN_PAD 0
#endif

#ifndef PT_FW_BUILD
#define PT_FW_BUILD 0
#endif
#ifndef PT_FW_DIRTY
#define PT_FW_DIRTY 1
#endif
#ifndef PT_BUILD_UNIX
#define PT_BUILD_UNIX 0
#endif

/* SoftAP→4G 白名单代传仍走这一条 SPI↔UART 字节管。
   0：量产路径。
   1：预留。与 0 同一条数据路径，不解析 MIP/MQTT/HTTP，不分配 connect_id，不改 UART 寄存器。
   连接数、与 MQTT/HTTP 抢 UART、缓冲上限都未定，不要在这里写死。
   说明见 docs/softap-4g-whitelist-proxy.md。 */
#ifndef PT_SOFTAP_PROXY
#define PT_SOFTAP_PROXY 0
#endif

void pt_init(void);
void pt_note_decode(int dec);
void pt_poll(void);
/* 单调毫秒数、开机秒数，见 port_pt.c 里 pt_ms() 的注释。只在主循环里调，中断里不能调。 */
u32  pt_ms(void);
u32  pt_uptime_s(void);
void pt_on_frame(const spi_frame_t *in);
/* BLK_DN 整段在 SRAM。CS 上升沿快路和主循环 drain 都走这里，不要两处各写一份。 */
void pt_fast_blk_dn(const spi_frame_t *in);
void pt_fast_note_decode(int dec);

void pt_uart_rx(const u8 *buf, u16 len);
void pt_uart_isr_hit(void);
u32  pt_uart_rx_bytes(void);
u8   pt_dma_active(void);
/* cs_high 是当前电平。edge=1 表示 CS 上升沿，本块的 CS 已经低过。
   只有见过下降（或 DMA 计数已消耗）之后的上升才结束这一块。 */
void pt_dma_on_cs(u8 cs_high, u8 edge);
u8   pt_want_int(void);
void pt_dma_note_bad(void);

#endif
