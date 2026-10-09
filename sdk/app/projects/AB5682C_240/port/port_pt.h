#ifndef _PORT_PT_H
#define _PORT_PT_H

#include "include.h"
#include "spi_proto.h"

// 1：BLK_DN 原始突发前多发一个 0xA5，主机多打一个时钟并丢掉。默认关。
#ifndef PT_BLK_DN_PAD
#define PT_BLK_DN_PAD 0
#endif

#ifndef PT_FW_BUILD
/* STATUS 回复 data[37..40] 带回的版本号，用日期标记。20261009：CS 上升沿中断快路，
   简单帧（PING/STATUS/XFER/BLK_UP）回复与块结果在 SRAM 快路装好并拉高 PHY_INT。 */
#define PT_FW_BUILD 20261009
#endif

void pt_init(void);
void pt_note_decode(int dec);
void pt_poll(void);
void pt_on_frame(const spi_frame_t *in);

void pt_uart_rx(const u8 *buf, u16 len);
u8   pt_dma_active(void);
/* cs_high 是当前电平。edge=1 表示 CS 上升沿，本块的 CS 已经低过。
   只有见过下降（或 DMA 计数已消耗）之后的上升才结束这一块。
   返回处理后的 dma_exit（0=没收尾，1=收完，2=中止），给中断里的快路收尾用。 */
u8   pt_dma_on_cs(u8 cs_high, u8 edge);
u8   pt_want_int(void);
void pt_dma_note_bad(void);

/* CS 上升沿中断里的快路（整段 SRAM）：
   pt_fast_frame 处理 STATUS/XFER/BLK_UP 简单帧，装好回复返回 1；不接的返回 0，
   主循环照原路处理。pt_fast_finish 在块结束（dma_exit 非 0）时直接装块结果。
   pt_note_decode_ok 对应 pt_note_decode(SPI_DEC_OK)。 */
u8   pt_fast_frame(u8 cmd, u16 seq, const u8 *pl, u16 len);
void pt_fast_finish(u8 exit);
void pt_note_decode_ok(void);

#endif
