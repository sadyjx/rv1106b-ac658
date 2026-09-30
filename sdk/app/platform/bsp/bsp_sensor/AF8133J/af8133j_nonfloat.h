#ifndef __AF8133J_NONFLOAT_H__
#define __AF8133J_NONFLOAT_H__

uint8_t get_pcode(void);

void mag_af8133j_init(uint8_t odr);
static const uint8_t vtc_odr = 25;


extern bool mag_sensor_driver_init(void);
extern void mag_af8133j_init(uint8_t odr);
extern void get_msensor_data(int *mag);
extern void MagCali_GetOri(int *acc_data,   //input 9.8m *10000
                    int *mag_cali,
                    int *ori_data,    //output degree int ori_data[3];
                    int16_t* accuracy);

extern uint8_t get_pcode(void);

#endif


