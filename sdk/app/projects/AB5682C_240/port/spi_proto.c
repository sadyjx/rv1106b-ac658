#include "spi_proto.h"

#include <string.h>

static void put_be16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v >> 8);
    p[1] = (uint8_t)(v & 0xFF);
}

static uint16_t get_be16(const uint8_t *p)
{
    return (uint16_t)(((uint16_t)p[0] << 8) | p[1]);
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
    put_be16(out + 4, in->seq);
    put_be16(out + 6, in->len);
    if (in->len)
        memcpy(out + SPI_HEADER_SIZE, in->data, in->len);
    crc = spi_crc16(out, SPI_FRAME_SIZE - 2);
    put_be16(out + (SPI_FRAME_SIZE - 2), crc);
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
    len = get_be16(in + 6);
    if (len > SPI_PAYLOAD_MAX)
        return SPI_DEC_LEN;
    expect = spi_crc16(in, SPI_FRAME_SIZE - 2);
    got = get_be16(in + (SPI_FRAME_SIZE - 2));
    if (expect != got)
        return SPI_DEC_CRC;

    memset(out, 0, sizeof(*out));
    out->version = in[2];
    out->cmd = in[3];
    out->seq = get_be16(in + 4);
    out->len = len;
    if (len)
        memcpy(out->data, in + SPI_HEADER_SIZE, len);
    return SPI_DEC_OK;
}

int spi_bulk_pack(uint8_t flags, uint8_t msg_id, uint16_t index, uint16_t count,
                  const uint8_t *data, uint16_t data_len,
                  uint8_t *out, uint16_t *out_len)
{
    if (!out || !out_len)
        return -1;
    if (data_len > SPI_BULK_DATA_MAX)
        return -1;
    if (count == 0 || index >= count)
        return -1;
    if (data_len && !data)
        return -1;

    memset(out, 0, SPI_BULK_HDR_SIZE + data_len);
    out[0] = flags;
    out[1] = msg_id;
    put_be16(out + 2, index);
    put_be16(out + 4, count);
    if (data_len)
        memcpy(out + SPI_BULK_HDR_SIZE, data, data_len);
    *out_len = (uint16_t)(SPI_BULK_HDR_SIZE + data_len);
    return 0;
}

void spi_bulk_asm_init(spi_bulk_asm_t *a)
{
    if (a)
        memset(a, 0, sizeof(*a));
}

void spi_bulk_asm_release(spi_bulk_asm_t *a)
{
    uint16_t abandoned;

    if (!a)
        return;
    abandoned = a->abandoned;
    memset(a, 0, sizeof(*a));
    a->abandoned = abandoned;
}

static void asm_clear(spi_bulk_asm_t *a)
{
    uint16_t abandoned = a->abandoned;
    memset(a, 0, sizeof(*a));
    a->abandoned = abandoned;
}

static int map_get(const spi_bulk_asm_t *a, unsigned i)
{
    return (a->map[i >> 3] >> (i & 7)) & 1;
}

static void map_set(spi_bulk_asm_t *a, unsigned i)
{
    a->map[i >> 3] |= (uint8_t)(1u << (i & 7));
}

static int asm_begin(spi_bulk_asm_t *a, uint8_t msg_id, uint16_t count, uint8_t *err)
{
    if (count == 0 || count > SPI_BULK_MAX_CHUNKS) {
        *err = SPI_ERR_TOO_BIG;
        return -1;
    }
    if ((uint32_t)(count - 1) * SPI_BULK_DATA_MAX > SPI_BULK_MAX) {
        *err = SPI_ERR_TOO_BIG;
        return -1;
    }
    asm_clear(a);
    a->active = 1;
    a->msg_id = msg_id;
    a->count = count;
    return 0;
}

int spi_bulk_asm_push(spi_bulk_asm_t *a, const uint8_t *payload, uint16_t payload_len,
                      uint8_t *err)
{
    uint8_t flags;
    uint8_t msg_id;
    uint16_t index;
    uint16_t count;
    uint16_t data_len;
    const uint8_t *data;
    int last;
    uint16_t off;

    if (!a || !err)
        return -1;
    if (a->held) {
        *err = SPI_ERR_BUSY;
        return -1;
    }
    *err = SPI_ERR_BULK;
    if (!payload || payload_len < SPI_BULK_HDR_SIZE || payload_len > SPI_PAYLOAD_MAX)
        return -1;

    flags = payload[0];
    msg_id = payload[1];
    index = get_be16(payload + 2);
    count = get_be16(payload + 4);
    data = payload + SPI_BULK_HDR_SIZE;
    data_len = (uint16_t)(payload_len - SPI_BULK_HDR_SIZE);
    last = (flags & SPI_BULK_FLAG_LAST) ? 1 : 0;

    if (count == 0 || index >= count) {
        asm_clear(a);
        return -1;
    }
    if (last != (index + 1 == count)) {
        asm_clear(a);
        return -1;
    }
    if (!last && data_len != SPI_BULK_DATA_MAX) {
        asm_clear(a);
        return -1;
    }
    if ((uint32_t)index * SPI_BULK_DATA_MAX + data_len > SPI_BULK_MAX) {
        asm_clear(a);
        *err = SPI_ERR_TOO_BIG;
        return -1;
    }

    if (!a->active || a->msg_id != msg_id || a->count != count) {
        if (a->active)
            a->abandoned++;
        if (asm_begin(a, msg_id, count, err) != 0) {
            asm_clear(a);
            return -1;
        }
    }

    off = (uint16_t)(index * SPI_BULK_DATA_MAX);
    if (map_get(a, index)) {
        uint16_t have = last ? a->tail : SPI_BULK_DATA_MAX;
        if (have == data_len && memcmp(a->buf + off, data, data_len) == 0) {
            if (a->got == a->count) {
                a->len = (uint16_t)((a->count - 1) * SPI_BULK_DATA_MAX + a->tail);
                return SPI_BULK_DONE;
            }
            return SPI_BULK_MORE;
        }
        asm_clear(a);
        return -1;
    }

    memcpy(a->buf + off, data, data_len);
    map_set(a, index);
    if (last)
        a->tail = data_len;
    a->got++;
    if (a->got == a->count) {
        a->len = (uint16_t)((a->count - 1) * SPI_BULK_DATA_MAX + a->tail);
        return SPI_BULK_DONE;
    }
    return SPI_BULK_MORE;
}

static int pub_byte_ok(uint8_t b)
{
    if (b < 0x20 || b > 0x7E)
        return 0;
    if (b == '"' || b == '\\')
        return 0;
    return 1;
}

int spi_pub_parse(const uint8_t *data, uint16_t len,
                  char *topic, uint16_t topic_cap,
                  const uint8_t **payload, uint16_t *payload_len,
                  uint8_t *err)
{
    uint8_t topic_len;
    uint16_t i;
    const char *def = SPI_DEFAULT_TOPIC;
    uint16_t def_len;

    if (!topic || !payload || !payload_len || !err || topic_cap < 2) {
        if (err)
            *err = SPI_ERR_PARAM;
        return -1;
    }
    *err = SPI_ERR_PARAM;
    *payload = 0;
    *payload_len = 0;
    topic[0] = 0;

    def_len = (uint16_t)strlen(def);
    if (topic_cap < def_len + 1)
        return -1;

    if (len == 0) {
        memcpy(topic, def, def_len + 1);
        return 0;
    }
    if (!data)
        return -1;

    topic_len = data[0];
    if (topic_len == 0) {
        memcpy(topic, def, def_len + 1);
        if ((uint16_t)(len - 1) > 0) {
            for (i = 1; i < len; i++) {
                if (!pub_byte_ok(data[i]))
                    return -1;
            }
            *payload = data + 1;
            *payload_len = (uint16_t)(len - 1);
        }
        return 0;
    }

    if ((uint16_t)(1 + topic_len) > len)
        return -1;
    if (topic_len >= topic_cap)
        return -1;
    for (i = 0; i < topic_len; i++) {
        if (!pub_byte_ok(data[1 + i]))
            return -1;
        topic[i] = (char)data[1 + i];
    }
    topic[topic_len] = 0;
    if (len > (uint16_t)(1 + topic_len)) {
        for (i = (uint16_t)(1 + topic_len); i < len; i++) {
            if (!pub_byte_ok(data[i]))
                return -1;
        }
        *payload = data + 1 + topic_len;
        *payload_len = (uint16_t)(len - 1 - topic_len);
    }
    return 0;
}

static const char *urc_skip_ws(const char *p)
{
    while (*p == ' ' || *p == '\t')
        p++;
    return p;
}

static int urc_u32(const char **pp, uint32_t *out)
{
    const char *p = urc_skip_ws(*pp);
    uint32_t v = 0;

    if (*p < '0' || *p > '9')
        return -1;
    while (*p >= '0' && *p <= '9') {
        if (v > 429496729u || (v == 429496729u && *p > '5'))
            return -1;
        v = v * 10u + (uint32_t)(*p - '0');
        p++;
    }
    *out = v;
    *pp = p;
    return 0;
}

static int urc_comma(const char **pp)
{
    const char *p = urc_skip_ws(*pp);

    if (*p != ',')
        return -1;
    *pp = p + 1;
    return 0;
}

int spi_mqtt_urc_publish(const char *line, uint8_t *out, uint16_t cap, uint16_t *out_len)
{
    const char *p;
    const char *payload;
    uint32_t payload_len;
    uint32_t ignored;
    uint32_t avail;
    uint16_t n;

    if (!out_len)
        return -1;
    *out_len = 0;
    if (!line)
        return -1;

    p = strstr(line, "+MQTTURC:");
    if (!p)
        return -1;
    p += 9;
    p = urc_skip_ws(p);
    if (*p != '"')
        return -1;
    p++;
    if (strncmp(p, "publish\"", 8) != 0)
        return -1;
    p += 8;
    if (urc_comma(&p) != 0 || urc_u32(&p, &ignored) != 0)
        return -1;
    if (urc_comma(&p) != 0 || urc_u32(&p, &ignored) != 0)
        return -1;
    if (urc_comma(&p) != 0)
        return -1;
    p = urc_skip_ws(p);
    if (*p != '"')
        return -1;
    p++;
    while (*p != '\0' && *p != '"') {
        if (*p == '\\' && p[1] != '\0')
            p += 2;
        else
            p++;
    }
    if (*p != '"')
        return -1;
    p++;
    if (urc_comma(&p) != 0 || urc_u32(&p, &ignored) != 0)
        return -1;
    if (urc_comma(&p) != 0 || urc_u32(&p, &payload_len) != 0)
        return -1;
    if (urc_comma(&p) != 0)
        return -1;

    payload = p;
    avail = 0;
    while (payload[avail] != '\0' && avail < payload_len)
        avail++;
    if (avail > cap)
        avail = cap;
    n = (uint16_t)avail;
    if (n > 0 && !out)
        return -1;
    if (n)
        memcpy(out, payload, n);
    *out_len = n;
    return 0;
}

int spi_img_parse(const uint8_t *data, uint16_t len, spi_img_hdr_t *out, uint8_t *err)
{
    if (!err)
        return -1;
    *err = SPI_ERR_PARAM;
    if (!data || !out)
        return -1;
    if (len < 1) {
        *err = SPI_ERR_BAD_LEN;
        return -1;
    }
    memset(out, 0, sizeof(*out));
    out->sub = data[0];
    if (out->sub == SPI_IMG_GO) {
        if (len < 2) {
            *err = SPI_ERR_BAD_LEN;
            return -1;
        }
        out->id = data[1];
        *err = 0;
        return 0;
    }
    if (out->sub != SPI_IMG_ARM) {
        *err = SPI_ERR_PARAM;
        return -1;
    }
    if (len < SPI_IMG_HDR_SIZE) {
        *err = SPI_ERR_BAD_LEN;
        return -1;
    }
    out->id = data[1];
    out->len = get_be16(data + 2);
    out->crc = get_be16(data + 4);
    out->index = get_be16(data + 6);
    out->count = get_be16(data + 8);
    if (out->len == 0 || out->len > SPI_IMG_MAX) {
        *err = SPI_ERR_TOO_BIG;
        return -1;
    }
    *err = 0;
    return 0;
}
