#ifndef _SPI_PROTO_H
#define _SPI_PROTO_H

// v2 透传帧编解码和流偏移。不碰寄存器，主机单测和固件同一份源。
// 帧 64 字节：A5 5A | ver=2 | cmd | seq be16 | len be16 | 54B | CRC16 be16。
// CRC-16/CCITT-FALSE，多项式 0x1021，初值 0xFFFF，覆盖字节 0..61。
// "123456789" -> 0x29B1。

#include <stddef.h>
#include <stdint.h>

#define SPI_FRAME_SIZE      64
#define SPI_HEADER_SIZE     8
#define SPI_PAYLOAD_MAX     54
#define SPI_MAGIC0          0xA5
#define SPI_MAGIC1          0x5A
#define SPI_VERSION         2

#define SPI_CMD_EMPTY       0x00
#define SPI_CMD_PING        0x01
#define SPI_CMD_STATUS      0x02
#define SPI_CMD_XFER        0x10
#define SPI_CMD_BLK_UP      0x11
#define SPI_CMD_BLK_DN      0x12
#define SPI_CMD_CTRL        0x13
#define SPI_CMD_RSP         0x80
#define SPI_CMD_ERR         0xFF

#define SPI_ERR_BAD_CMD     1
#define SPI_ERR_BAD_LEN     2
#define SPI_ERR_BUSY        3
#define SPI_ERR_TOO_BIG     5
#define SPI_ERR_PARAM       6
#define SPI_ERR_BLK         7
#define SPI_ERR_OFFSET      8
#define SPI_ERR_NOT_SUPPORTED 9
#define SPI_ERR_BAD_FRAME   10  /* 本拍 CS 无法解码。data[1] 起的布局见协议文档 */

#define SPI_DEC_OK          0
#define SPI_DEC_MAGIC       1
#define SPI_DEC_VER         2
#define SPI_DEC_LEN         3
#define SPI_DEC_CRC         4

#define SPI_XFER_HDR        4
#define SPI_XFER_TX_MAX     50
#define SPI_XFER_RX_HDR     7
#define SPI_XFER_RX_MAX     47
/* 与 dn_bounce 对齐：一次 BLK_DN 可到 bounce-1，主机不设环境变量时仍请求 2047。 */
#define SPI_BLK_MAX         4223

#define SPI_FL_MODEM_READY  0x01
#define SPI_FL_RX_OVF       0x02
#define SPI_FL_TX_FULL      0x04
#define SPI_FL_RX_BLK       0x08
#define SPI_FL_TX_SHORT     0x10
#define SPI_FL_RX_REWIND    0x20
#define SPI_FL_UART_ERR     0x40

#define SPI_BLK_ARM         1
#define SPI_BLK_GO          2
#define SPI_BLK_ARMGO       3   /* ARM+GO 合一帧：校验同 ARM，通过立刻武装 DMA */
#define SPI_BLK_PHASE_ARM   1
#define SPI_BLK_PHASE_RESULT 3
#define SPI_BLK_ST_OK       0
#define SPI_BLK_ST_EMPTY    1
#define SPI_BLK_ST_CRC      2
#define SPI_BLK_ST_NONE     0xFF

#define SPI_CTRL_RESET      1   /* MODEM_RESET：未接模组复位脚，回 NOT_SUPPORTED */
#define SPI_CTRL_BAUD       2
#define SPI_CTRL_FLUSH      3
#define SPI_CTRL_HINT       4
#define SPI_CTRL_CLEAR      5
#define SPI_CTRL_MCU_RESET  6   /* 看门狗复位 658 自身，载荷须为 A5 5A */
#define SPI_CTRL_INFO       7   /* 无副作用。git 短哈希、dirty、编译时间、协议版本、SRAM 余量 */
#define SPI_CTRL_DN_DIAG    8   /* 只读。data[1]=槽 0..11 或 0xFF 摘要；回复 34B 见 port_pt */
#define SPI_CTRL_OVF        9   /* 只读。data[1]=0xFF 丢字节分相，0xFE UART 分相，0..15 水位槽 */
#define SPI_CTRL_XFER_DIAG  10  /* 只读。data[1]=起始槽 0=最新…，0xFF 摘要；一次回 2 条 x 24B，见 port_pt xd_fill */
#define SPI_DN_DIAG_SLOTS   12
#define SPI_DN_DIAG_RSP_LEN 34

#define SPI_FLUSH_TX        0x01
#define SPI_FLUSH_RX        0x02
#define SPI_FLUSH_ZERO      0x04
/* 请求 len=2：无会话号，视作 0。len>=6 时载荷 [2..5] 为会话号 u32 大端。 */
#define SPI_FLUSH_REQ_LEN   6
/* 回复 26 字节。前 6 字节仍是 sub/0/tx_expect/rx_base，旧探针只读到这里。 */
#define SPI_FLUSH_RSP_LEN   26

/* 48 字节是旧布局。
   [48..49] 片数预算用尽且 bit9 仍置的次数。
   [50] 每片字节数，[51] 一次排干最多几片，[52] 实际用过的最大片数。 */
#define SPI_STATUS_LEN      53

typedef struct {
    uint8_t  version;
    uint8_t  cmd;
    uint16_t seq;
    uint16_t len;
    uint8_t  data[SPI_PAYLOAD_MAX];
} spi_frame_t;

typedef struct {
    uint16_t tx_expect;
    uint16_t rx_base;
    uint16_t rx_next;
    uint16_t rx_end;
    uint16_t e1;
    uint16_t e2;
    uint8_t  hist;
    /* 尾部规则：同一个落后的 ack 连着出现的次数，见 spi_flow_rx_ack。 */
    uint16_t stall_ack;
    uint8_t  stall;
} spi_flow_t;

uint16_t spi_crc16(const uint8_t *data, size_t len);
/* SRAM 版 CRC：固件开机调一次 spi_crc16_sram_init() 按位生成 SRAM 里的表，
   之后 spi_crc16_sram() 可在中断/关中断区间用（Flash 里的 crc_tab 那边不能读）。
   结果与 spi_crc16 完全一致（主机单测覆盖）。 */
void     spi_crc16_sram_init(void);
uint16_t spi_crc16_sram(uint16_t crc, const uint8_t *data, uint16_t len);
void     spi_put_be16(uint8_t *p, uint16_t v);
uint16_t spi_get_be16(const uint8_t *p);
void     spi_put_be32(uint8_t *p, uint32_t v);
uint32_t spi_get_be32(const uint8_t *p);

int spi_frame_encode(const spi_frame_t *in, uint8_t out[SPI_FRAME_SIZE]);
int spi_frame_decode(const uint8_t in[SPI_FRAME_SIZE], spi_frame_t *out);
/* 与上面两函数字节级一致，CRC 用 SRAM 表。中断快路只能调这两份。 */
int spi_frame_encode_sram(uint8_t cmd, uint16_t seq, const uint8_t *data, uint16_t len,
                          uint8_t out[SPI_FRAME_SIZE]);
int spi_frame_decode_sram(const uint8_t in[SPI_FRAME_SIZE], spi_frame_t *out);

int  spi_off_cmp(uint16_t a, uint16_t b);
/* 停等：序号等于上一帧才是重发。不比较大小，回绕自然变成新帧。 */
int      spi_seq_is_retry(uint16_t last, uint16_t seq);
/* CTRL 载荷。短于 6 字节或 data 为空时返回 0。 */
uint32_t spi_flush_session_id(const uint8_t *data, uint16_t len);
/* 0 总是新会话。非 0 且与从机当前值不同也是新会话。 */
int      spi_session_is_new(uint32_t current, uint32_t incoming);

void spi_flow_init(spi_flow_t *f);
int  spi_flow_tx_plan(const spi_flow_t *f, uint16_t tx_off, uint16_t len,
                      uint16_t space, uint16_t *skip, uint16_t *take, int *is_short);
void spi_flow_tx_commit(spi_flow_t *f, uint16_t n);
/* *rewind：1 = E2 规则（倒数第二段没被确认）；2 = 尾部规则（ack 落后 rx_next，
   连着两个请求没前进，最后一段丢了又没有新数据推它）。 */
int  spi_flow_rx_ack(spi_flow_t *f, uint16_t rx_ack, int *rewind);
/* BLK_DN window: ack still inside the retained span [rx_base, rx_next] (mod 65536).
   Behind the emit cursor is a legal retransmit start. Ahead of rx_next is not.
   Behind rx_base the bytes are already dropped. */
int  spi_flow_rx_blk_window(const spi_flow_t *f, uint16_t rx_ack);
void spi_flow_rx_restart(spi_flow_t *f, uint16_t at);
void spi_flow_rx_emit(spi_flow_t *f, uint16_t n, int note);
void spi_flow_rx_produce(spi_flow_t *f, uint16_t n);
uint16_t spi_flow_rx_unsent(const spi_flow_t *f);
/* BLK_DN DMA 发出去的是 ARM 时抄下的那一段，起点是 arm_off。
   这段发出之前若有人把 rx_next 推过 arm_off，按当前 rx_next 再加 dma_len
   会跳过缝上的字节，下一块把 OK/URC 抄进上一帧声明的长度里。
   arm_off 仍在 [rx_base, rx_next] 上就把提交点拉回 arm_off；已经落到
   rx_base 前面的字节不往回揭。 */
uint16_t spi_dn_commit_off(uint16_t rx_base, uint16_t rx_next, uint16_t arm_off);
uint16_t spi_blk_dn_dma_len(uint16_t blen);
uint16_t spi_flow_rx_used(const spi_flow_t *f);

int spi_xfer_parse(const uint8_t *data, uint16_t len,
                   uint16_t *tx_off, uint16_t *rx_ack,
                   const uint8_t **payload, uint16_t *payload_len,
                   uint8_t *err);

#endif
