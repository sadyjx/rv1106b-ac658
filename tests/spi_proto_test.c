#include "spi_proto.h"

#include <stdio.h>
#include <string.h>

static int g_fails;

static void expect(int ok, const char *what)
{
    if (ok)
        return;
    fprintf(stderr, "FAIL %s\n", what);
    g_fails++;
}

static void test_crc(void)
{
    const uint8_t text[] = {'1', '2', '3', '4', '5', '6', '7', '8', '9'};
    spi_frame_t frame;
    uint8_t raw[SPI_FRAME_SIZE];
    uint16_t over;

    expect(spi_crc16(text, sizeof text) == 0x29B1, "crc16 ccitt-false of 123456789 is 0x29B1");

    memset(&frame, 0, sizeof frame);
    frame.version = SPI_VERSION;
    frame.cmd = SPI_CMD_PING;
    frame.seq = 1;
    frame.len = 1;
    frame.data[0] = 0x11;
    expect(spi_frame_encode(&frame, raw) == 0, "encode frame for crc placement");
    over = spi_crc16(raw, SPI_FRAME_SIZE - 2);
    expect(raw[SPI_HEADER_SIZE + 1] == 0, "unused data bytes stay zero");
    expect(raw[62] == (uint8_t)(over >> 8) && raw[63] == (uint8_t)(over & 0xFF),
           "crc of header+data stored big endian");
}

static void test_roundtrip(void)
{
    spi_frame_t in;
    spi_frame_t out;
    uint8_t raw[SPI_FRAME_SIZE];

    memset(&in, 0, sizeof in);
    in.version = SPI_VERSION;
    in.cmd = SPI_CMD_PING;
    in.seq = 0x1234;
    in.len = 3;
    in.data[0] = 0x10;
    in.data[1] = 0x20;
    in.data[2] = 0x30;

    expect(spi_frame_encode(&in, raw) == 0, "encode ping");
    expect(raw[0] == SPI_MAGIC0 && raw[1] == SPI_MAGIC1, "magic");
    expect(raw[4] == 0x12 && raw[5] == 0x34, "seq big endian");
    expect(raw[6] == 0x00 && raw[7] == 0x03, "len big endian");
    expect(spi_frame_decode(raw, &out) == SPI_DEC_OK, "decode ping");
    expect(out.cmd == SPI_CMD_PING && out.seq == 0x1234, "decoded header");
    expect(out.len == 3 && memcmp(out.data, in.data, 3) == 0, "decoded payload");

    raw[8] ^= 0x01;
    expect(spi_frame_decode(raw, &out) == SPI_DEC_CRC, "flipped payload byte rejected");
    raw[8] ^= 0x01;
    raw[0] = 0x00;
    expect(spi_frame_decode(raw, &out) == SPI_DEC_MAGIC, "bad magic");

    in.len = 55;
    expect(spi_frame_encode(&in, raw) != 0, "len 55 rejected");
    in.version = 2;
    in.len = 0;
    expect(spi_frame_encode(&in, raw) != 0, "version 2 rejected");

    memset(&in, 0, sizeof in);
    in.version = SPI_VERSION;
    in.cmd = SPI_CMD_EMPTY;
    expect(spi_frame_encode(&in, raw) == 0, "empty frame encodes");
    expect(spi_frame_decode(raw, &out) == SPI_DEC_OK && out.cmd == 0 && out.len == 0,
           "empty frame decodes");
}

static int pack_chunk(uint8_t msg, uint16_t index, uint16_t count, int last,
                      const uint8_t *data, uint16_t n, uint8_t *out, uint16_t *out_len)
{
    return spi_bulk_pack(last ? SPI_BULK_FLAG_LAST : 0, msg, index, count,
                         data, n, out, out_len);
}

static void test_bulk(void)
{
    uint8_t data[100];
    uint8_t chunk[SPI_PAYLOAD_MAX];
    uint16_t chunk_len;
    spi_bulk_asm_t asmbl;
    uint8_t err = 0;
    int rc;
    size_t i;
    uint8_t raw[SPI_FRAME_SIZE];
    spi_frame_t frame;
    spi_frame_t decoded;

    for (i = 0; i < sizeof data; i++)
        data[i] = (uint8_t)(i + 1);

    spi_bulk_asm_init(&asmbl);
    expect(pack_chunk(7, 2, 3, 1, data + 96, 4, chunk, &chunk_len) == 0, "pack last");
    rc = spi_bulk_asm_push(&asmbl, chunk, chunk_len, &err);
    expect(rc == SPI_BULK_MORE, "out of order last waits");

    expect(pack_chunk(7, 0, 3, 0, data, 48, chunk, &chunk_len) == 0, "pack 0");
    rc = spi_bulk_asm_push(&asmbl, chunk, chunk_len, &err);
    expect(rc == SPI_BULK_MORE, "first of three");
    rc = spi_bulk_asm_push(&asmbl, chunk, chunk_len, &err);
    expect(rc == SPI_BULK_MORE, "identical duplicate ignored");

    chunk[SPI_BULK_HDR_SIZE] ^= 0x01;
    rc = spi_bulk_asm_push(&asmbl, chunk, chunk_len, &err);
    expect(rc < 0 && err == SPI_ERR_BULK, "conflicting duplicate rejected");
    expect(asmbl.active == 0, "conflict clears assembly");

    spi_bulk_asm_init(&asmbl);
    expect(pack_chunk(7, 0, 3, 0, data, 48, chunk, &chunk_len) == 0, "repack 0");
    expect(spi_bulk_asm_push(&asmbl, chunk, chunk_len, &err) == SPI_BULK_MORE, "push 0");
    expect(pack_chunk(7, 2, 3, 1, data + 96, 4, chunk, &chunk_len) == 0, "repack 2");
    expect(spi_bulk_asm_push(&asmbl, chunk, chunk_len, &err) == SPI_BULK_MORE, "gap remains");
    expect(pack_chunk(7, 1, 3, 0, data + 48, 48, chunk, &chunk_len) == 0, "repack 1");
    expect(spi_bulk_asm_push(&asmbl, chunk, chunk_len, &err) == SPI_BULK_DONE, "gap filled");
    expect(asmbl.len == 100 && memcmp(asmbl.buf, data, 100) == 0, "reassembled 100 bytes");

    expect(pack_chunk(9, 0, 1, 1, 0, 0, chunk, &chunk_len) == 0, "empty bulk chunk");
    expect(asmbl.abandoned == 0, "no abandon yet");
    expect(spi_bulk_asm_push(&asmbl, chunk, chunk_len, &err) == SPI_BULK_DONE, "new msg replaces");
    expect(asmbl.abandoned == 1 && asmbl.len == 0, "abandoned previous and empty result");

    spi_bulk_asm_init(&asmbl);
    expect(pack_chunk(1, 0, 2, 0, data, 10, chunk, &chunk_len) == 0, "short chunk still packs");
    expect(spi_bulk_asm_push(&asmbl, chunk, chunk_len, &err) < 0 && err == SPI_ERR_BULK,
           "short non-final chunk rejected");

    {
        uint8_t big[33];
        memset(big, 0x5A, sizeof big);
        expect(pack_chunk(1, 42, 43, 1, big, 33, chunk, &chunk_len) == 0, "pack oversize tail");
        spi_bulk_asm_init(&asmbl);
        expect(spi_bulk_asm_push(&asmbl, chunk, chunk_len, &err) < 0 && err == SPI_ERR_TOO_BIG,
               "2049 bytes rejected");
        expect(pack_chunk(1, 42, 43, 1, big, 32, chunk, &chunk_len) == 0, "pack max tail");
        expect(spi_bulk_asm_push(&asmbl, chunk, chunk_len, &err) == SPI_BULK_MORE,
               "2048 byte tail accepted");
    }

    expect(pack_chunk(7, 0, 3, 0, data, 48, chunk, &chunk_len) == 0, "bulk payload for frame");
    memset(&frame, 0, sizeof frame);
    frame.version = SPI_VERSION;
    frame.cmd = SPI_CMD_BULK;
    frame.seq = 9;
    frame.len = chunk_len;
    memcpy(frame.data, chunk, chunk_len);
    expect(spi_frame_encode(&frame, raw) == 0, "bulk frame encode");
    expect(spi_frame_decode(raw, &decoded) == SPI_DEC_OK, "bulk frame decode");
    expect(decoded.len == chunk_len && memcmp(decoded.data, chunk, chunk_len) == 0,
           "bulk chunk restored");
}

static void test_pub(void)
{
    char topic[SPI_TOPIC_MAX + 1];
    const uint8_t *payload = 0;
    uint16_t plen = 0;
    uint8_t err = 0;
    uint8_t raw[16];

    expect(spi_pub_parse(0, 0, topic, sizeof topic, &payload, &plen, &err) == 0, "empty uses default");
    expect(strcmp(topic, SPI_DEFAULT_TOPIC) == 0 && plen == 0, "default topic");

    raw[0] = 0;
    memcpy(raw + 1, "abc", 3);
    expect(spi_pub_parse(raw, 4, topic, sizeof topic, &payload, &plen, &err) == 0, "topic_len 0");
    expect(strcmp(topic, SPI_DEFAULT_TOPIC) == 0 && plen == 3 && memcmp(payload, "abc", 3) == 0,
           "default topic plus payload");

    raw[0] = 5;
    memcpy(raw + 1, "hello", 5);
    memcpy(raw + 6, "world", 5);
    expect(spi_pub_parse(raw, 11, topic, sizeof topic, &payload, &plen, &err) == 0, "explicit topic");
    expect(strcmp(topic, "hello") == 0 && plen == 5 && memcmp(payload, "world", 5) == 0,
           "topic and payload split");

    raw[6] = '"';
    expect(spi_pub_parse(raw, 11, topic, sizeof topic, &payload, &plen, &err) != 0 &&
           err == SPI_ERR_PARAM, "quote rejected");
}

static void test_urc(void)
{
    uint8_t buf[64];
    uint16_t n = 99;

    expect(spi_mqtt_urc_publish("+MQTTURC: \"publish\",0,2,\"world\",5,5,12345",
                                buf, sizeof buf, &n) == 0, "manual publish");
    expect(n == 5 && memcmp(buf, "12345", 5) == 0, "manual payload 12345");

    expect(spi_mqtt_urc_publish("+MQTTURC: \"publish\",0,1,\"t\",5,5,a,b,c",
                                buf, sizeof buf, &n) == 0, "commas in payload");
    expect(n == 5 && memcmp(buf, "a,b,c", 5) == 0, "comma payload not last-comma");

    expect(spi_mqtt_urc_publish("+MQTTURC: \"publish\",0,1,\"t\",9,9,a,b,\"c,d\"",
                                buf, sizeof buf, &n) == 0, "quotes and commas");
    expect(n == 9 && memcmp(buf, "a,b,\"c,d\"", 9) == 0, "quoted comma payload kept");

    expect(spi_mqtt_urc_publish("+MQTTURC: \"publish\",0,1,\"t\",6,6,a\"b,c\"",
                                buf, sizeof buf, &n) == 0, "quotes in payload");
    expect(n == 6 && memcmp(buf, "a\"b,c\"", 6) == 0, "quote payload kept");

    expect(spi_mqtt_urc_publish("+MQTTURC: \"publish\",0,1,\"a,b\",5,5,hello",
                                buf, sizeof buf, &n) == 0, "comma inside topic");
    expect(n == 5 && memcmp(buf, "hello", 5) == 0, "topic commas skipped");

    expect(spi_mqtt_urc_publish("+MQTTURC: \"publish\",0,1,\"a\\\"b\",3,3,xyz",
                                buf, sizeof buf, &n) == 0, "escaped quote in topic");
    expect(n == 3 && memcmp(buf, "xyz", 3) == 0, "topic escape does not end the string");

    expect(spi_mqtt_urc_publish("+MQTTURC: \"publish\",0,1,\"t\",6,5,12,345",
                                buf, sizeof buf, &n) == 0, "payload_len cuts");
    expect(n == 5 && memcmp(buf, "12,34", 5) == 0, "length wins over trailing comma");

    expect(spi_mqtt_urc_publish("+MQTTURC: \"publish\",0,1,\"t\",10,10,abc",
                                buf, sizeof buf, &n) == 0, "short line");
    expect(n == 3 && memcmp(buf, "abc", 3) == 0, "truncated to bytes present");

    n = 7;
    expect(spi_mqtt_urc_publish("+MQTTURC: \"publish\",0,1,\"t\",0,0,",
                                buf, sizeof buf, &n) == 0 && n == 0, "empty payload");

    expect(spi_mqtt_urc_publish("+MQTTURC: \"publish\", 0, 2, \"world\", 5, 5,12345",
                                buf, sizeof buf, &n) == 0, "spaces around fields");
    expect(n == 5 && memcmp(buf, "12345", 5) == 0, "spaced manual example");

    expect(spi_mqtt_urc_publish("+MQTTURC: \"conn\",0,0", buf, sizeof buf, &n) != 0,
           "conn ignored");
    expect(spi_mqtt_urc_publish("+MQTTURC: \"suback\",0,1,0", buf, sizeof buf, &n) != 0,
           "suback ignored");
    expect(spi_mqtt_urc_publish("+MQTTURC: \"pubnmi\",0,1,10", buf, sizeof buf, &n) != 0,
           "pubnmi ignored");
    expect(spi_mqtt_urc_publish("+MQTTURC: \"drop\",0,4", buf, sizeof buf, &n) != 0,
           "drop ignored");
    expect(spi_mqtt_urc_publish("OK", buf, sizeof buf, &n) != 0, "not a urc");
    expect(spi_mqtt_urc_publish("+MQTTURC: \"publish\",0,1,\"t\",5",
                                buf, sizeof buf, &n) != 0, "missing payload_len rejected");

    {
        char line[160];
        int base;

        strcpy(line, "+MQTTURC: \"publish\",0,1,\"t\",60,60,");
        base = (int)strlen(line);
        memset(line + base, 'A', 60);
        line[base + 60] = 0;
        expect(spi_mqtt_urc_publish(line, buf, 54, &n) == 0 && n == 54, "capped at 54");
        expect(buf[0] == 'A' && buf[53] == 'A', "cap keeps the leading payload");
    }
}

static void test_img(void)
{
    spi_img_hdr_t h;
    uint8_t err = 0xFF;
    uint8_t arm[10];
    uint8_t go[2];

    arm[0] = SPI_IMG_ARM;
    arm[1] = 7;
    arm[2] = 0x01;
    arm[3] = 0x00;
    arm[4] = 0x29;
    arm[5] = 0xB1;
    arm[6] = 0;
    arm[7] = 0;
    arm[8] = 0;
    arm[9] = 1;
    expect(spi_img_parse(arm, 10, &h, &err) == 0, "arm parses");
    expect(h.sub == SPI_IMG_ARM && h.id == 7 && h.len == 256 && h.crc == 0x29B1,
           "arm fields");
    expect(h.index == 0 && h.count == 1, "arm index");

    arm[2] = 0x08;
    arm[3] = 0x00;
    expect(spi_img_parse(arm, 10, &h, &err) != 0 && err == SPI_ERR_TOO_BIG,
           "2048 rejected");
    expect(spi_img_parse(arm, 9, &h, &err) != 0 && err == SPI_ERR_BAD_LEN,
           "short arm rejected");

    go[0] = SPI_IMG_GO;
    go[1] = 7;
    expect(spi_img_parse(go, 2, &h, &err) == 0 && h.sub == SPI_IMG_GO && h.id == 7,
           "go parses");
    go[0] = 9;
    expect(spi_img_parse(go, 2, &h, &err) != 0 && err == SPI_ERR_PARAM,
           "bad sub rejected");
}

int main(void)
{
    test_crc();
    test_roundtrip();
    test_bulk();
    test_pub();
    test_urc();
    test_img();
    if (g_fails) {
        fprintf(stderr, "%d failed\n", g_fails);
        return 1;
    }
    printf("spi proto tests ok\n");
    return 0;
}
