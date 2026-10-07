#ifndef _SPI_PROTO_H
#define _SPI_PROTO_H

// AB5682C SPI 从机正式协议的编解码。不碰寄存器、不包含 SDK 头，
// 主机 gcc 单测和固件同一份源。
//
// 帧（64 字节，和 RV1106 feat/ac658-spi 的 ac658_frame 一致）：
//   0..1  A5 5A
//   2     版本，只认 1
//   3     命令
//   4..5  序号 uint16 大端
//   6..7  载荷长度 uint16 大端，0..54
//   8..61 载荷，不足补 0，这些 0 也参与 CRC
//   62..63 CRC16/CCITT-FALSE 大端。多项式 0x1021，初值 0xFFFF，
//          不反转、不异或。校验字节 0..61。"123456789" -> 0x29B1。

#include <stddef.h>
#include <stdint.h>

#define SPI_FRAME_SIZE      64
#define SPI_HEADER_SIZE     8
#define SPI_PAYLOAD_MAX     54
#define SPI_MAGIC0          0xA5
#define SPI_MAGIC1          0x5A
#define SPI_VERSION         1

#define SPI_CMD_EMPTY       0
#define SPI_CMD_PING        1
#define SPI_CMD_STATUS      2
#define SPI_CMD_PUB         3
#define SPI_CMD_CFG         4
#define SPI_CMD_DOWN        5
#define SPI_CMD_BULK        6
#define SPI_CMD_IMG         7
#define SPI_CMD_RSP         0x80
#define SPI_CMD_ERR         0xFF

#define SPI_ERR_BAD_CMD     1
#define SPI_ERR_BAD_LEN     2
#define SPI_ERR_BUSY        3
#define SPI_ERR_BULK        4
#define SPI_ERR_TOO_BIG     5
#define SPI_ERR_PARAM       6
#define SPI_ERR_IMG         7

#define SPI_DEC_OK          0
#define SPI_DEC_MAGIC       1
#define SPI_DEC_VER         2
#define SPI_DEC_LEN         3
#define SPI_DEC_CRC         4

#define SPI_BULK_FLAG_LAST  0x01
#define SPI_BULK_HDR_SIZE   6
#define SPI_BULK_DATA_MAX   (SPI_PAYLOAD_MAX - SPI_BULK_HDR_SIZE)
#define SPI_BULK_MAX        2048
#define SPI_BULK_MAX_CHUNKS ((SPI_BULK_MAX + SPI_BULK_DATA_MAX - 1) / SPI_BULK_DATA_MAX)

#define SPI_BULK_MORE       0
#define SPI_BULK_DONE       1

#define SPI_TOPIC_MAX       63
#define SPI_DEFAULT_TOPIC   "watch/ab5682c/data"

#define SPI_PUB_OFF_TOPICLEN 0

// 收图。控制帧仍是上面的 64 字节全双工。图像本体不进这 64 字节，
// 由主机在 GO 之后用单独的 CS 事务按原始字节时钟送出。
// SPI1DMACNT 只有 11 位，一截最多 2047 字节。
#define SPI_IMG_ARM         1
#define SPI_IMG_GO          2
#define SPI_IMG_HDR_SIZE    10
#define SPI_IMG_MAX         2047
#define SPI_IMG_OK          0
#define SPI_IMG_CRC         2

typedef struct {
    uint8_t  sub;
    uint8_t  id;
    uint16_t len;
    uint16_t crc;
    uint16_t index;
    uint16_t count;
} spi_img_hdr_t;

typedef struct {
    uint8_t  version;
    uint8_t  cmd;
    uint16_t seq;
    uint16_t len;
    uint8_t  data[SPI_PAYLOAD_MAX];
} spi_frame_t;

typedef struct {
    uint8_t  buf[SPI_BULK_MAX];
    uint16_t len;
    uint16_t count;
    uint16_t got;
    uint16_t tail;
    uint16_t abandoned;
    uint8_t  msg_id;
    uint8_t  active;
    uint8_t  held;
    uint8_t  map[(SPI_BULK_MAX_CHUNKS + 7) / 8];
} spi_bulk_asm_t;

uint16_t spi_crc16(const uint8_t *data, size_t len);

int spi_frame_encode(const spi_frame_t *in, uint8_t out[SPI_FRAME_SIZE]);
int spi_frame_decode(const uint8_t in[SPI_FRAME_SIZE], spi_frame_t *out);

int spi_bulk_pack(uint8_t flags, uint8_t msg_id, uint16_t index, uint16_t count,
                  const uint8_t *data, uint16_t data_len,
                  uint8_t *out, uint16_t *out_len);

void spi_bulk_asm_init(spi_bulk_asm_t *a);
void spi_bulk_asm_release(spi_bulk_asm_t *a);
int  spi_bulk_asm_push(spi_bulk_asm_t *a, const uint8_t *payload, uint16_t payload_len,
                       uint8_t *err);

int spi_pub_parse(const uint8_t *data, uint16_t len,
                  char *topic, uint16_t topic_cap,
                  const uint8_t **payload, uint16_t *payload_len,
                  uint8_t *err);

// ML307Y MQTT 手册 V6.8.6 §3.9：
//   +MQTTURC: "publish",<connect_id>,<mid>,<topic>,<total_len>,<payload_len>,<payload>
// topic 是引号字符串。payload 从 payload_len 后面那个逗号起，按 payload_len 取原始字节，
// 不再按逗号切。拷贝长度为 min(payload_len, 行内剩余, cap)。
// 返回 0：这是一条 publish URC（out_len 可为 0）。返回 -1：不是 publish，或头部不完整。
int spi_mqtt_urc_publish(const char *line, uint8_t *out, uint16_t cap, uint16_t *out_len);

// ARM：载荷 10 字节，sub=1，id，len，crc16，index，count，都是大端。
// GO：至少 2 字节，sub=2，id。成功返回 0。
int spi_img_parse(const uint8_t *data, uint16_t len, spi_img_hdr_t *out, uint8_t *err);

#endif
