#include "spi_proto.h"

#include <string.h>

void spi_put_be16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v >> 8);
    p[1] = (uint8_t)(v & 0xFF);
}

uint16_t spi_get_be16(const uint8_t *p)
{
    return (uint16_t)(((uint16_t)p[0] << 8) | p[1]);
}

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

uint16_t spi_crc16(const uint8_t *data, size_t len)
{
    uint16_t crc = 0xFFFF;
    size_t i;
    int bit;

    for (i = 0; i < len; i++) {
        crc ^= (uint16_t)data[i] << 8;
        for (bit = 0; bit < 8; bit++) {
            if (crc & 0x8000)
                crc = (uint16_t)((crc << 1) ^ 0x1021);
            else
                crc = (uint16_t)(crc << 1);
        }
    }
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

int spi_off_cmp(uint16_t a, uint16_t b)
{
    return (int)(int16_t)(a - b);
}

void spi_flow_init(spi_flow_t *f)
{
    if (f)
        memset(f, 0, sizeof(*f));
}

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

void spi_flow_tx_commit(spi_flow_t *f, uint16_t n)
{
    if (f)
        f->tx_expect = (uint16_t)(f->tx_expect + n);
}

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
        *rewind = 1;
    }
    return 0;
}

void spi_flow_rx_restart(spi_flow_t *f, uint16_t at)
{
    if (f)
        f->rx_next = at;
}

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

uint16_t spi_flow_rx_unsent(const spi_flow_t *f)
{
    if (!f)
        return 0;
    return (uint16_t)(f->rx_end - f->rx_next);
}

uint16_t spi_flow_rx_used(const spi_flow_t *f)
{
    if (!f)
        return 0;
    return (uint16_t)(f->rx_end - f->rx_base);
}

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
