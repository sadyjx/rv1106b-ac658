#include "include.h"
#include "bsp_i2c.h"

#if  (SENSOR_GEO_SEL == SENSOR_GEO_AF8133J)
#include "af8133j_nonfloat.h"
#include "fit_af8133j.h"

#define  TRACE_EN    0
#if TRACE_EN
#define TRACE(...)               printf(__VA_ARGS__)
#else
#define TRACE(...)
#endif

#define MAG_I2C_ADDR    0x1E
#define WRITE_ADDR(ADDR)     	    ((ADDR) << 1)
#define READ_ADDR(ADDR)      	    ((ADDR) << 1 | 1) << 8 | ((ADDR) << 1)
#define AF8122J_ID                  0x5e

/*****************************************************************************
  I2C 驱动接口 函数名字不要更改
*****************************************************************************/
unsigned char AF8133J_i2c_write(unsigned char reg, unsigned char data)
{
    uint32_t i2c_cfg = START_FLAG0 | DEV_ADDR0 | REG_ADDR_0 | WDATA | STOP_FLAG;
	bsp_hw_i2c_tx_byte(i2c_cfg, WRITE_ADDR(MAG_I2C_ADDR), reg, data);

    return true;
}

unsigned char AF8133J_i2c_read(unsigned char reg, unsigned char len, unsigned char *buf)
{
    uint32_t i2c_cfg = START_FLAG0 | DEV_ADDR0 | REG_ADDR_0 | START_FLAG1 | DEV_ADDR1;
	bsp_hw_i2c_rx_buf(i2c_cfg, READ_ADDR(MAG_I2C_ADDR), reg, buf, len);

    return true;
}


/*****************************************************************************
  上层调用接口
*****************************************************************************/


static u32 tick;
static int ori_result;
static int16_t oaccuracy_result;
static u8 af8133j_is_start = 0;

void fit_af8133j_init(uint8_t odr)  // odr set 25 ,50, 100 Hz
{
    u8 geom_chi_id;

    AF8133J_i2c_read(0x00, 1, &geom_chi_id);

    TRACE("geom_chi_id: %x \n", geom_chi_id);
    if ( geom_chi_id != AF8122J_ID ) {
        TRACE("fit_af8133j_init fail: %x \n", geom_chi_id);
        return;
    }
    af8133j_is_start = 1;
    mag_af8133j_init(odr);
}

void fit_af8133j_start(void)
{
    tick = tick_get();
    // 地磁和心率共用内存需要将心率停掉
    //hdt_system_hrsensor_stop(0,true);
    fit_af8133j_init(25);
}

void fit_af8133j_stop(void)
{
    af8133j_is_start = 0;
}
//
void fit_msensor_data_check(void)
{

    if (af8133j_is_start == 0 ) {
        return;
    }
    int ori_data[3];
    int mag_cali[3];

    int acc_data_32[3];
    int16_t accuracy;

    if (tick_check_expire(tick, 40)) {
#if  (SENSOR_STEP_SEL == SENSOR_STEP_SC7A20)
        int16_t acc_data_16[3];
        SL_SC7A20_GET_DATA(&acc_data_16[0], &acc_data_16[1], &acc_data_16[2]);
        TRACE("original acc_data_16: %d  %d  %d \n", acc_data_16[0], acc_data_16[1], acc_data_16[2]);
        acc_data_32[0] = (acc_data_16[0]*98000)>>13; // (acc_data[0]*98000)/8192
        acc_data_32[1] = (acc_data_16[1]*98000)>>13; // (acc_data[0]*98000)/8192
        acc_data_32[2] = (acc_data_16[2]*98000)>>13; // (acc_data[0]*98000)/8192
#else
        acc_data_32[0] = 0; // (acc_data[0]*98000)/8192
        acc_data_32[1] = 0; // (acc_data[0]*98000)/8192
        acc_data_32[2] = 98000; // (acc_data[0]*98000)/8192
#endif

        MagCali_GetOri(&acc_data_32[0], &mag_cali[0],&ori_data[0], &accuracy);
        //delay_ms(1000/odr -1);
        TRACE("acc_data_32: %d  %d  %d \n", acc_data_32[0], acc_data_32[1], acc_data_32[2]);
        TRACE("ori_data: %d  %d  %d accuracy: %d \n", ori_data[0], ori_data[1], ori_data[2], accuracy);
        tick = tick_get();
        ori_result = ori_data[0];
        oaccuracy_result = accuracy;
    }
}

bool fit_af8133j_get_result(int *ori, int16_t *accuracy)
{
    *ori = ori_result;
    *accuracy  = oaccuracy_result;
    return af8133j_is_start;
}

u8 fit_af8133j_get_is_start(void)
{
    TRACE("fit_af8133j_get_is_start: %d \n", af8133j_is_start);
    return af8133j_is_start;
}

#endif
