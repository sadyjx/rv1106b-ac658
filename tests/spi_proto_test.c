#include "spi_proto.h"

#include <stdio.h>
#include <string.h>

static int g_fails;
static int g_cases;

static void expect(int ok, const char *what)
{
    g_cases++;
    if (ok)
        return;
    fprintf(stderr, "FAIL %s\n", what);
    g_fails++;
}

static void test_crc_and_frame(void)
{
    const uint8_t text[] = {'1', '2', '3', '4', '5', '6', '7', '8', '9'};
    spi_frame_t frame;
    spi_frame_t out;
    uint8_t raw[SPI_FRAME_SIZE];

    expect(spi_crc16(text, sizeof text) == 0x29B1, "crc");
    /* SRAM 版表按位生成，结果必须与 Flash 版完全一致，且支持分段续算。 */
    spi_crc16_sram_init();
    expect(spi_crc16_sram(0xFFFF, text, sizeof text) == 0x29B1, "sram crc vector");
    expect(spi_crc16_sram(0xFFFF, text, sizeof text) == spi_crc16(text, sizeof text),
           "sram crc matches flash crc");
    memset(raw, 0xAB, sizeof raw);
    expect(spi_crc16_sram(0xFFFF, raw, sizeof raw) == spi_crc16(raw, sizeof raw),
           "sram crc 64 bytes");
    {
        uint16_t whole = spi_crc16_sram(0xFFFF, raw, sizeof raw);
        uint16_t split = spi_crc16_sram(0xFFFF, raw, 32);
        split = spi_crc16_sram(split, raw + 32, (uint16_t)(sizeof raw - 32));
        expect(whole == split, "sram crc incremental");
    }
    memset(&frame, 0, sizeof frame);
    frame.version = SPI_VERSION;
    frame.cmd = SPI_CMD_PING;
    frame.seq = 0x1234;
    frame.len = 1;
    frame.data[0] = 0x11;
    expect(spi_frame_encode(&frame, raw) == 0, "encode v2");
    expect(raw[2] == 2, "version byte is 2");
    expect(spi_frame_decode(raw, &out) == SPI_DEC_OK, "decode v2");
    expect(out.seq == 0x1234 && out.cmd == SPI_CMD_PING, "seq and cmd");
    raw[2] = 1;
    expect(spi_frame_decode(raw, &out) == SPI_DEC_VER, "v1 frame rejected");
}

static void test_tx_plan(void)
{
    spi_flow_t f;
    uint16_t skip, take;
    int is_short;

    spi_flow_init(&f);
    f.tx_expect = 65530;
    spi_flow_tx_plan(&f, 65530, 10, 100, &skip, &take, &is_short);
    expect(skip == 0 && take == 10 && !is_short, "wrap plan takes 10");
    spi_flow_tx_commit(&f, take);
    expect(f.tx_expect == 4, "tx_expect wraps to 4");

    spi_flow_tx_plan(&f, 2, 5, 100, &skip, &take, &is_short);
    expect(skip == 2 && take == 3 && !is_short, "duplicate prefix skipped");

    f.tx_expect = 10;
    spi_flow_tx_plan(&f, 12, 4, 100, &skip, &take, &is_short);
    expect(take == 0 && is_short, "gap drops the segment");

    spi_flow_tx_plan(&f, 10, 8, 3, &skip, &take, &is_short);
    expect(take == 3 && is_short, "short when space runs out");
}

static void test_rx_rewind(void)
{
    spi_flow_t f;
    int rewind = 0;

    spi_flow_init(&f);
    f.rx_end = 120;
    expect(spi_flow_rx_ack(&f, 0, &rewind) == 0 && !rewind, "first ack does not rewind");
    spi_flow_rx_emit(&f, 47, 1);
    expect(f.rx_next == 47, "first chunk advances");

    expect(spi_flow_rx_ack(&f, 0, &rewind) == 0 && !rewind, "second frame still no rewind");
    spi_flow_rx_emit(&f, 47, 1);
    expect(f.rx_next == 94 && f.hist == 2, "two replies recorded");

    expect(spi_flow_rx_ack(&f, 47, &rewind) == 0 && !rewind, "ack equals E2");
    expect(f.rx_base == 47, "bytes through 46 released");
    spi_flow_rx_emit(&f, 26, 1);

    expect(spi_flow_rx_ack(&f, 47, &rewind) == 0 && rewind, "lost reply rewinds");
    expect(f.rx_next == 47, "rx_next back to ack");

    expect(spi_flow_rx_ack(&f, 200, &rewind) != 0, "ack ahead is OFFSET");
}

static void test_xfer_parse(void)
{
    uint8_t raw[8];
    uint16_t tx_off, rx_ack, n;
    const uint8_t *pl;
    uint8_t err = 0;

    spi_put_be16(raw, 0x0102);
    spi_put_be16(raw + 2, 0x0304);
    raw[4] = 'A';
    raw[5] = 'T';
    expect(spi_xfer_parse(raw, 6, &tx_off, &rx_ack, &pl, &n, &err) == 0, "xfer parse");
    expect(tx_off == 0x0102 && rx_ack == 0x0304 && n == 2 && pl[0] == 'A', "xfer fields");
    expect(spi_xfer_parse(raw, 3, &tx_off, &rx_ack, &pl, &n, &err) != 0 && err == SPI_ERR_BAD_LEN,
           "short xfer is BAD_LEN");
    expect(SPI_CMD_XFER == 0x10 && SPI_ERR_OFFSET == 8 && SPI_ERR_NOT_SUPPORTED == 9, "new ids");
    expect(SPI_ERR_BAD_FRAME == 10, "bad frame id");
    expect(SPI_CMD_PING == 1 && SPI_CMD_STATUS == 2, "ping and status kept");
}

int main(void)
{
    test_crc_and_frame();
    test_tx_plan();
    test_rx_rewind();
    test_xfer_parse();
    if (g_fails) {
        fprintf(stderr, "failed %d of %d\n", g_fails, g_cases);
        return 1;
    }
    printf("passed %d failed 0\n", g_cases);
    return 0;
}
