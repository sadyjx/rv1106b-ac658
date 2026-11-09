#include "spi_proto.h"

#include <string.h>

/* CS 上升沿中断里的快路回复要调这些小函数。固件（riscv）里把它们放进 SRAM
   （.com_text.spi，关中断区间不能碰 Flash）；主机单测不带段属性，行为不变。
   noinline：防止被 Flash 调用方内联只是顺手，真正要防的是快路经由它们
   再叫到 Flash。 */
#if defined(__riscv)
#define SPI_SRAM_FN     __attribute__((section(".com_text.spi"), noinline))
#else
#define SPI_SRAM_FN
#endif

SPI_SRAM_FN
void spi_put_be16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v >> 8);
    p[1] = (uint8_t)(v & 0xFF);
}

SPI_SRAM_FN
uint16_t spi_get_be16(const uint8_t *p)
{
    return (uint16_t)(((uint16_t)p[0] << 8) | p[1]);
}

SPI_SRAM_FN
void spi_put_be32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)v;
}

uint32_t spi_get_be32(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8) | p[3];
}

/* 查表法和逐位法结果一致（"123456789" -> 0x29B1）。块结束后的 2044 字节
   CRC 在结果装帧路径上，逐位约 0.5~1 ms，查表约 0.1 ms，PHY_INT 能更早拉高。
   只在主循环上下文调用（finish_dma / 帧编解码），表放 Flash rodata 即可。 */
static const uint16_t crc_tab[256] = {
    0x0000, 0x1021, 0x2042, 0x3063, 0x4084, 0x50A5, 0x60C6, 0x70E7,
    0x8108, 0x9129, 0xA14A, 0xB16B, 0xC18C, 0xD1AD, 0xE1CE, 0xF1EF,
    0x1231, 0x0210, 0x3273, 0x2252, 0x52B5, 0x4294, 0x72F7, 0x62D6,
    0x9339, 0x8318, 0xB37B, 0xA35A, 0xD3BD, 0xC39C, 0xF3FF, 0xE3DE,
    0x2462, 0x3443, 0x0420, 0x1401, 0x64E6, 0x74C7, 0x44A4, 0x5485,
    0xA56A, 0xB54B, 0x8528, 0x9509, 0xE5EE, 0xF5CF, 0xC5AC, 0xD58D,
    0x3653, 0x2672, 0x1611, 0x0630, 0x76D7, 0x66F6, 0x5695, 0x46B4,
    0xB75B, 0xA77A, 0x9719, 0x8738, 0xF7DF, 0xE7FE, 0xD79D, 0xC7BC,
    0x48C4, 0x58E5, 0x6886, 0x78A7, 0x0840, 0x1861, 0x2802, 0x3823,
    0xC9CC, 0xD9ED, 0xE98E, 0xF9AF, 0x8948, 0x9969, 0xA90A, 0xB92B,
    0x5AF5, 0x4AD4, 0x7AB7, 0x6A96, 0x1A71, 0x0A50, 0x3A33, 0x2A12,
    0xDBFD, 0xCBDC, 0xFBBF, 0xEB9E, 0x9B79, 0x8B58, 0xBB3B, 0xAB1A,
    0x6CA6, 0x7C87, 0x4CE4, 0x5CC5, 0x2C22, 0x3C03, 0x0C60, 0x1C41,
    0xEDAE, 0xFD8F, 0xCDEC, 0xDDCD, 0xAD2A, 0xBD0B, 0x8D68, 0x9D49,
    0x7E97, 0x6EB6, 0x5ED5, 0x4EF4, 0x3E13, 0x2E32, 0x1E51, 0x0E70,
    0xFF9F, 0xEFBE, 0xDFDD, 0xCFFC, 0xBF1B, 0xAF3A, 0x9F59, 0x8F78,
    0x9188, 0x81A9, 0xB1CA, 0xA1EB, 0xD10C, 0xC12D, 0xF14E, 0xE16F,
    0x1080, 0x00A1, 0x30C2, 0x20E3, 0x5004, 0x4025, 0x7046, 0x6067,
    0x83B9, 0x9398, 0xA3FB, 0xB3DA, 0xC33D, 0xD31C, 0xE37F, 0xF35E,
    0x02B1, 0x1290, 0x22F3, 0x32D2, 0x4235, 0x5214, 0x6277, 0x7256,
    0xB5EA, 0xA5CB, 0x95A8, 0x8589, 0xF56E, 0xE54F, 0xD52C, 0xC50D,
    0x34E2, 0x24C3, 0x14A0, 0x0481, 0x7466, 0x6447, 0x5424, 0x4405,
    0xA7DB, 0xB7FA, 0x8799, 0x97B8, 0xE75F, 0xF77E, 0xC71D, 0xD73C,
    0x26D3, 0x36F2, 0x0691, 0x16B0, 0x6657, 0x7676, 0x4615, 0x5634,
    0xD94C, 0xC96D, 0xF90E, 0xE92F, 0x99C8, 0x89E9, 0xB98A, 0xA9AB,
    0x5844, 0x4865, 0x7806, 0x6827, 0x18C0, 0x08E1, 0x3882, 0x28A3,
    0xCB7D, 0xDB5C, 0xEB3F, 0xFB1E, 0x8BF9, 0x9BD8, 0xABBB, 0xBB9A,
    0x4A75, 0x5A54, 0x6A37, 0x7A16, 0x0AF1, 0x1AD0, 0x2AB3, 0x3A92,
    0xFD2E, 0xED0F, 0xDD6C, 0xCD4D, 0xBDAA, 0xAD8B, 0x9DE8, 0x8DC9,
    0x7C26, 0x6C07, 0x5C64, 0x4C45, 0x3CA2, 0x2C83, 0x1CE0, 0x0CC1,
    0xEF1F, 0xFF3E, 0xCF5D, 0xDF7C, 0xAF9B, 0xBFBA, 0x8FD9, 0x9FF8,
    0x6E17, 0x7E36, 0x4E55, 0x5E74, 0x2E93, 0x3EB2, 0x0ED1, 0x1EF0,
};

uint16_t spi_crc16(const uint8_t *data, size_t len)
{
    uint16_t crc = 0xFFFF;
    size_t i;

    for (i = 0; i < len; i++)
        crc = (uint16_t)((crc << 8) ^ crc_tab[((crc >> 8) ^ data[i]) & 0xFF]);
    return crc;
}

/* SRAM 里的 CRC 表：中断/关中断区间不能读 Flash rodata，所以表必须落在 SRAM。
   bss 不占 Flash，开机由 spi_crc16_sram_init() 按位生成，结果与 crc_tab 一致。 */
static uint16_t crc_tab_s[256];

void spi_crc16_sram_init(void)
{
    uint16_t i;
    int j;

    for (i = 0; i < 256; i++) {
        uint16_t c = (uint16_t)(i << 8);
        for (j = 0; j < 8; j++)
            c = (c & 0x8000) ? (uint16_t)((c << 1) ^ 0x1021) : (uint16_t)(c << 1);
        crc_tab_s[i] = c;
    }
}

SPI_SRAM_FN
uint16_t spi_crc16_sram(uint16_t crc, const uint8_t *data, uint16_t len)
{
    uint16_t i;

    for (i = 0; i < len; i++)
        crc = (uint16_t)((crc << 8) ^ crc_tab_s[((crc >> 8) ^ data[i]) & 0xFF]);
    return crc;
}

int spi_frame_encode(const spi_frame_t *in, uint8_t out[SPI_FRAME_SIZE])
{
    uint16_t crc;

    if (!in || !out)
        return -1;
    if (in->version != SPI_VERSION || in->len > SPI_PAYLOAD_MAX)
        return -1;

    memset(out, 0, SPI_FRAME_SIZE);
    out[0] = SPI_MAGIC0;
    out[1] = SPI_MAGIC1;
    out[2] = in->version;
    out[3] = in->cmd;
    spi_put_be16(out + 4, in->seq);
    spi_put_be16(out + 6, in->len);
    if (in->len)
        memcpy(out + SPI_HEADER_SIZE, in->data, in->len);
    crc = spi_crc16(out, SPI_FRAME_SIZE - 2);
    spi_put_be16(out + (SPI_FRAME_SIZE - 2), crc);
    return 0;
}

int spi_frame_decode(const uint8_t in[SPI_FRAME_SIZE], spi_frame_t *out)
{
    uint16_t len;
    uint16_t expect;
    uint16_t got;

    if (!in || !out)
        return SPI_DEC_MAGIC;
    if (in[0] != SPI_MAGIC0 || in[1] != SPI_MAGIC1)
        return SPI_DEC_MAGIC;
    if (in[2] != SPI_VERSION)
        return SPI_DEC_VER;
    len = spi_get_be16(in + 6);
    if (len > SPI_PAYLOAD_MAX)
        return SPI_DEC_LEN;
    expect = spi_crc16(in, SPI_FRAME_SIZE - 2);
    got = spi_get_be16(in + (SPI_FRAME_SIZE - 2));
    if (expect != got)
        return SPI_DEC_CRC;

    memset(out, 0, sizeof(*out));
    out->version = in[2];
    out->cmd = in[3];
    out->seq = spi_get_be16(in + 4);
    out->len = len;
    if (len)
        memcpy(out->data, in + SPI_HEADER_SIZE, len);
    return SPI_DEC_OK;
}

/* 不调用 memset/memcpy：那些符号不保证在 SRAM。快路只写要发出的字节。 */
SPI_SRAM_FN
int spi_frame_encode_sram(uint8_t cmd, uint16_t seq, const uint8_t *data, uint16_t len,
                          uint8_t out[SPI_FRAME_SIZE])
{
    uint16_t i;
    uint16_t crc;

    if (!out || len > SPI_PAYLOAD_MAX)
        return -1;
    for (i = 0; i < SPI_FRAME_SIZE; i++)
        out[i] = 0;
    out[0] = SPI_MAGIC0;
    out[1] = SPI_MAGIC1;
    out[2] = SPI_VERSION;
    out[3] = cmd;
    spi_put_be16(out + 4, seq);
    spi_put_be16(out + 6, len);
    if (len && data) {
        for (i = 0; i < len; i++)
            out[SPI_HEADER_SIZE + i] = data[i];
    }
    crc = spi_crc16_sram(0xFFFF, out, (uint16_t)(SPI_FRAME_SIZE - 2));
    spi_put_be16(out + (SPI_FRAME_SIZE - 2), crc);
    return 0;
}

SPI_SRAM_FN
int spi_frame_decode_sram(const uint8_t in[SPI_FRAME_SIZE], spi_frame_t *out)
{
    uint16_t len;
    uint16_t expect;
    uint16_t got;
    uint16_t i;

    if (!in || !out)
        return SPI_DEC_MAGIC;
    if (in[0] != SPI_MAGIC0 || in[1] != SPI_MAGIC1)
        return SPI_DEC_MAGIC;
    if (in[2] != SPI_VERSION)
        return SPI_DEC_VER;
    len = spi_get_be16(in + 6);
    if (len > SPI_PAYLOAD_MAX)
        return SPI_DEC_LEN;
    expect = spi_crc16_sram(0xFFFF, in, (uint16_t)(SPI_FRAME_SIZE - 2));
    got = spi_get_be16(in + (SPI_FRAME_SIZE - 2));
    if (expect != got)
        return SPI_DEC_CRC;
    out->version = in[2];
    out->cmd = in[3];
    out->seq = spi_get_be16(in + 4);
    out->len = len;
    for (i = 0; i < len; i++)
        out->data[i] = in[SPI_HEADER_SIZE + i];
    return SPI_DEC_OK;
}

int spi_off_cmp(uint16_t a, uint16_t b)
{
    return (int)(int16_t)(a - b);
}

int spi_seq_is_retry(uint16_t last, uint16_t seq)
{
    return last == seq;
}

uint32_t spi_flush_session_id(const uint8_t *data, uint16_t len)
{
    if (!data || len < SPI_FLUSH_REQ_LEN)
        return 0;
    return spi_get_be32(data + 2);
}

int spi_session_is_new(uint32_t current, uint32_t incoming)
{
    return incoming == 0 || incoming != current;
}

void spi_flow_init(spi_flow_t *f)
{
    if (f)
        memset(f, 0, sizeof(*f));
}

SPI_SRAM_FN
int spi_flow_tx_plan(const spi_flow_t *f, uint16_t tx_off, uint16_t len,
                     uint16_t space, uint16_t *skip, uint16_t *take, int *is_short)
{
    int16_t rel;
    uint16_t dup;
    uint16_t fresh;

    if (!f || !skip || !take || !is_short)
        return -1;
    *skip = 0;
    *take = 0;
    *is_short = 0;
    rel = (int16_t)(tx_off - f->tx_expect);
    if (rel > 0) {
        *is_short = 1;
        return 0;
    }
    fresh = len;
    if (rel < 0) {
        dup = (uint16_t)(-rel);
        if (dup >= len)
            return 0;
        *skip = dup;
        fresh = (uint16_t)(len - dup);
    }
    *take = fresh > space ? space : fresh;
    if (*take < fresh)
        *is_short = 1;
    return 0;
}

SPI_SRAM_FN
void spi_flow_tx_commit(spi_flow_t *f, uint16_t n)
{
    if (f)
        f->tx_expect = (uint16_t)(f->tx_expect + n);
}

SPI_SRAM_FN
int spi_flow_rx_ack(spi_flow_t *f, uint16_t rx_ack, int *rewind)
{
    if (!f || !rewind)
        return -1;
    *rewind = 0;
    if ((int16_t)(rx_ack - f->rx_next) > 0)
        return -1;
    if ((int16_t)(rx_ack - f->rx_base) >= 0)
        f->rx_base = rx_ack;
    if (f->hist >= 2 && (int16_t)(rx_ack - f->e2) < 0) {
        f->rx_next = rx_ack;
        f->e1 = rx_ack;
        f->stall = 0;
        *rewind = 1;
        return 0;
    }
    /* 尾部丢包：空回复不更新 E1/E2，最后一段丢了又没有新数据时上面那条永远不触发。
       同一个落后的 ack 连着两次就从 ack 重发。主机只收顺序数据，多发不出错。
       ack 落在 rx_base 之前时那段已经从环里丢了，不能回退过去。 */
    if ((int16_t)(rx_ack - f->rx_next) < 0 && (int16_t)(rx_ack - f->rx_base) >= 0) {
        if (f->stall && f->stall_ack == rx_ack) {
            f->stall++;
        } else {
            f->stall_ack = rx_ack;
            f->stall = 1;
        }
        if (f->stall >= 2) {
            f->rx_next = rx_ack;
            f->e1 = rx_ack;
            f->stall = 0;
            *rewind = 2;
        }
    } else {
        f->stall = 0;
    }
    return 0;
}

SPI_SRAM_FN
int spi_flow_rx_blk_window(const spi_flow_t *f, uint16_t rx_ack)
{
    if (!f)
        return 0;
    /* Same signed-distance rule as spi_flow_rx_ack: buffers are a few KB. */
    if ((int16_t)(rx_ack - f->rx_next) > 0)
        return 0;
    if ((int16_t)(rx_ack - f->rx_base) < 0)
        return 0;
    return 1;
}

SPI_SRAM_FN
void spi_flow_rx_restart(spi_flow_t *f, uint16_t at)
{
    if (!f)
        return;
    /* Explicit BLK_DN start. Drop stale E1/E2 so go-back-N does not rewind
       toward a cursor that this block already abandoned. */
    f->rx_next = at;
    f->e1 = at;
    f->e2 = at;
    f->hist = 0;
    f->stall = 0;
}

SPI_SRAM_FN
void spi_flow_rx_emit(spi_flow_t *f, uint16_t n, int note)
{
    uint16_t end;

    if (!f)
        return;
    end = (uint16_t)(f->rx_next + n);
    f->rx_next = end;
    if (!note || n == 0)
        return;
    f->e2 = f->e1;
    f->e1 = end;
    if (f->hist < 2)
        f->hist++;
}

void spi_flow_rx_produce(spi_flow_t *f, uint16_t n)
{
    if (f)
        f->rx_end = (uint16_t)(f->rx_end + n);
}

SPI_SRAM_FN
uint16_t spi_flow_rx_unsent(const spi_flow_t *f)
{
    if (!f)
        return 0;
    return (uint16_t)(f->rx_end - f->rx_next);
}

SPI_SRAM_FN
uint16_t spi_dn_commit_off(uint16_t rx_base, uint16_t rx_next, uint16_t arm_off)
{
    if ((int16_t)(rx_next - arm_off) > 0 && (int16_t)(arm_off - rx_base) >= 0)
        return arm_off;
    return rx_next;
}

/* 长度不是 32 的倍数时，只 DMA 对齐前缀，余数留到下次。
   余数 31 整段都不能 DMA，含 blen==31：06ef64a6 上这块在偏移 7 丢掉后面的文件字节。
   31 拆成 16+15。16 与 15 都不是余数 31，同一次里 17/19 是齐的。不要收成 0。 */
SPI_SRAM_FN
uint16_t spi_blk_dn_dma_len(uint16_t blen)
{
    if ((blen & 31) == 31) {
        if (blen < 32)
            return 16;
        return (uint16_t)(blen & ~31u);
    }
    if (blen >= 32 && (blen & 31) != 0)
        return (uint16_t)(blen & ~31u);
    return blen;
}

SPI_SRAM_FN
uint16_t spi_flow_rx_used(const spi_flow_t *f)
{
    if (!f)
        return 0;
    return (uint16_t)(f->rx_end - f->rx_base);
}

SPI_SRAM_FN
int spi_xfer_parse(const uint8_t *data, uint16_t len,
                   uint16_t *tx_off, uint16_t *rx_ack,
                   const uint8_t **payload, uint16_t *payload_len,
                   uint8_t *err)
{
    if (!tx_off || !rx_ack || !payload || !payload_len || !err)
        return -1;
    *payload = 0;
    *payload_len = 0;
    if (len < SPI_XFER_HDR) {
        *err = SPI_ERR_BAD_LEN;
        return -1;
    }
    if (len > SPI_PAYLOAD_MAX) {
        *err = SPI_ERR_BAD_LEN;
        return -1;
    }
    if ((uint16_t)(len - SPI_XFER_HDR) > SPI_XFER_TX_MAX) {
        *err = SPI_ERR_BAD_LEN;
        return -1;
    }
    if (!data) {
        *err = SPI_ERR_PARAM;
        return -1;
    }
    *tx_off = spi_get_be16(data);
    *rx_ack = spi_get_be16(data + 2);
    *payload_len = (uint16_t)(len - SPI_XFER_HDR);
    *payload = data + SPI_XFER_HDR;
    return 0;
}
