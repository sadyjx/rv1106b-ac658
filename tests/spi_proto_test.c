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
    {
        uint8_t raw_s[SPI_FRAME_SIZE];
        spi_frame_t out_s;
        expect(spi_frame_encode_sram(frame.cmd, frame.seq, frame.data, frame.len, raw_s) == 0,
               "encode sram");
        expect(memcmp(raw, raw_s, SPI_FRAME_SIZE) == 0, "sram encode matches");
        expect(spi_frame_decode_sram(raw, &out_s) == SPI_DEC_OK, "decode sram");
        expect(out_s.seq == 0x1234 && out_s.cmd == SPI_CMD_PING && out_s.data[0] == 0x11,
               "sram decode fields");
        raw_s[10] ^= 0xFF;
        expect(spi_frame_decode_sram(raw_s, &out_s) == SPI_DEC_CRC, "sram decode crc");
    }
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

static void test_rx_tail_stall(void)
{
    spi_flow_t f;
    int rewind = 0;

    spi_flow_init(&f);
    f.rx_end = 30;
    expect(spi_flow_rx_ack(&f, 0, &rewind) == 0 && !rewind, "tail: first ack");
    spi_flow_rx_emit(&f, 30, 1);
    expect(f.rx_next == 30 && f.hist == 1, "tail: only frame out, nothing after it");

    expect(spi_flow_rx_ack(&f, 0, &rewind) == 0 && !rewind, "tail: first repeat waits");
    spi_flow_rx_emit(&f, 0, 0);
    expect(spi_flow_rx_ack(&f, 0, &rewind) == 0 && rewind == 2, "tail: second repeat rewinds");
    expect(f.rx_next == 0 && f.stall == 0, "tail: rx_next back to ack");

    spi_flow_rx_emit(&f, 30, 1);
    expect(spi_flow_rx_ack(&f, 30, &rewind) == 0 && !rewind && f.stall == 0, "tail: resent frame acked");

    /* ack behind rx_base: the bytes are gone, never rewind there */
    spi_flow_init(&f);
    f.rx_base = 100;
    f.rx_next = 130;
    f.rx_end = 130;
    expect(spi_flow_rx_ack(&f, 50, &rewind) == 0 && !rewind, "tail: stale ack once");
    expect(spi_flow_rx_ack(&f, 50, &rewind) == 0 && !rewind, "tail: stale ack twice");
    expect(f.rx_next == 130, "tail: no rewind behind rx_base");

    /* ack moving forward resets the count */
    spi_flow_init(&f);
    f.rx_end = 100;
    spi_flow_rx_emit(&f, 40, 1);
    expect(spi_flow_rx_ack(&f, 10, &rewind) == 0 && !rewind, "tail: ack 10");
    expect(spi_flow_rx_ack(&f, 20, &rewind) == 0 && !rewind, "tail: ack 20 moved");
    expect(spi_flow_rx_ack(&f, 20, &rewind) == 0 && rewind == 2, "tail: ack 20 repeated");
}

static void test_dn_commit_off(void)
{
    expect(spi_dn_commit_off(0, 2016, 2016) == 2016, "commit stays when cursor matches the copy");
    expect(spi_dn_commit_off(0, 2063, 2016) == 2016, "commit pulls back over an intervening emit");
    expect(spi_dn_commit_off(2016, 2063, 0) == 2063, "commit does not rewind behind rx_base");
    expect(spi_dn_commit_off(0, 2000, 2016) == 2000, "commit does not jump forward of rx_next");
    expect(spi_dn_commit_off(65500, 30, 10) == 10, "commit wraps and still prefers the copy origin");
    expect(spi_dn_commit_off(20, 30, 65500) == 30, "commit refuses an origin behind the base across wrap");
}

static void test_blk_dn_dma_len(void)
{
    expect(spi_blk_dn_dma_len(2047) == 2016, "2047 drops the partial tail");
    expect(spi_blk_dn_dma_len(2016) == 2016, "multiple of 32 stays");
    expect(spi_blk_dn_dma_len(2046) == 2016, "remainder 30 drops");
    expect(spi_blk_dn_dma_len(63) == 32, "63 drops 31");
    expect(spi_blk_dn_dma_len(95) == 64, "95 drops 31");
    expect(spi_blk_dn_dma_len(708) == 704, "remainder 4 drops");
    expect(spi_blk_dn_dma_len(307) == 288, "remainder 19 drops");
    expect(spi_blk_dn_dma_len(141) == 128, "remainder 13 drops");
    expect(spi_blk_dn_dma_len(31) == 16, "31 splits to 16, rest stays");
    expect(spi_blk_dn_dma_len(15) == 15, "short 15 stays");
    expect(spi_blk_dn_dma_len(16) == 16, "short 16 stays");
    expect(spi_blk_dn_dma_len(28) == 28, "short 28 is not emptied");
    expect(spi_blk_dn_dma_len(1024) == 1024, "1024 stays");
    expect(spi_blk_dn_dma_len(0) == 0, "zero stays");
}

static void test_blk_window(void)
{
    spi_flow_t f;
    int rewind = 0;

    spi_flow_init(&f);
    f.rx_base = 100;
    f.rx_next = 500;
    f.rx_end = 800;
    f.e1 = 500;
    f.e2 = 150;
    f.hist = 2;
    expect(spi_flow_rx_blk_window(&f, 500), "ack at emit cursor");
    expect(spi_flow_rx_blk_window(&f, 200), "ack behind emit still in window");
    expect(spi_flow_rx_blk_window(&f, 100), "ack at rx_base");
    expect(!spi_flow_rx_blk_window(&f, 501), "ack ahead of emit");
    expect(!spi_flow_rx_blk_window(&f, 99), "ack behind rx_base");

    expect(spi_flow_rx_ack(&f, 200, &rewind) == 0 && !rewind, "mid-window ack is not OFFSET");
    expect(f.rx_base == 200 && f.rx_next == 500, "release base, keep emit until BLK_DN restart");
    expect(spi_flow_rx_blk_window(&f, 200), "after release still in window");
    spi_flow_rx_restart(&f, 200);
    expect(f.rx_next == 200 && f.e1 == 200 && f.e2 == 200 && f.hist == 0, "restart snaps cursor");
    expect(spi_flow_rx_unsent(&f) == 600, "unsent measured from ack");

    spi_flow_init(&f);
    f.rx_base = 100;
    f.rx_next = 500;
    f.rx_end = 800;
    expect(spi_flow_rx_ack(&f, 50, &rewind) == 0, "stale ack is not XFER OFFSET");
    expect(f.rx_base == 100 && f.rx_next == 500, "stale ack ignored");
    expect(!spi_flow_rx_blk_window(&f, 50), "BLK_DN rejects ack behind rx_base");

    spi_flow_init(&f);
    f.rx_base = 65500;
    f.rx_next = 100;
    f.rx_end = 200;
    expect(spi_flow_rx_blk_window(&f, 20), "wrap ack inside window");
    expect(spi_flow_rx_blk_window(&f, 65500), "wrap ack at base");
    expect(spi_flow_rx_blk_window(&f, 100), "wrap ack at next");
    expect(!spi_flow_rx_blk_window(&f, 200), "wrap ack ahead of next");
    expect(!spi_flow_rx_blk_window(&f, 65400), "wrap ack behind base");
}

static void test_session_dedup(void)
{
    uint8_t raw[8];

    expect(spi_seq_is_retry(1, 1), "same seq is retry");
    expect(spi_seq_is_retry(0, 0), "seq 0 retried");
    expect(spi_seq_is_retry(65535, 65535), "max seq retried");
    expect(!spi_seq_is_retry(1, 2), "next seq is a new frame");
    expect(!spi_seq_is_retry(100, 99), "smaller seq is not ordered");
    expect(!spi_seq_is_retry(65535, 0), "wrap is a new frame");
    expect(!spi_seq_is_retry(0, 65535), "wrap the other way is new");

    raw[0] = SPI_CTRL_FLUSH;
    raw[1] = (uint8_t)(SPI_FLUSH_TX | SPI_FLUSH_RX | SPI_FLUSH_ZERO);
    expect(spi_flush_session_id(raw, 2) == 0, "short flush has session 0");
    expect(spi_flush_session_id(raw, 5) == 0, "truncated session id is 0");
    expect(spi_flush_session_id(0, 6) == 0, "null payload is session 0");
    spi_put_be32(raw + 2, 0xA1B2C3D4);
    expect(spi_flush_session_id(raw, 6) == 0xA1B2C3D4u, "session id at payload+2");
    expect(spi_session_is_new(0x11, 0), "session 0 is always new");
    expect(spi_session_is_new(0, 0), "session 0 is new when current is 0");
    expect(spi_session_is_new(0x11, 0x22), "different session is new");
    expect(!spi_session_is_new(0x11, 0x11), "same session stays");
    expect(SPI_FLUSH_REQ_LEN == 6 && SPI_FLUSH_RSP_LEN == 26, "flush lengths");
    expect(SPI_CTRL_INFO == 7 && SPI_CTRL_FLUSH == 3, "ctrl info and flush ids");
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
    test_rx_tail_stall();
    test_dn_commit_off();
    test_blk_dn_dma_len();
    test_blk_window();
    test_session_dedup();
    test_xfer_parse();
    if (g_fails) {
        fprintf(stderr, "failed %d of %d\n", g_fails, g_cases);
        return 1;
    }
    printf("passed %d failed 0\n", g_cases);
    return 0;
}
