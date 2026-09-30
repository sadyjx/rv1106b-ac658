#ifndef __FIT_AF8133J_H__
#define __FIT_AF8133J_H__

unsigned char AF8133J_i2c_write(unsigned char reg, unsigned char data);
unsigned char AF8133J_i2c_read(unsigned char reg, unsigned char len, unsigned char *buf);


void fit_af8133j_init(uint8_t odr); // odr set 25 ,50, 100 Hz
void fit_af8133j_start(void);
void fit_af8133j_stop(void);
void fit_msensor_data_check(void);
bool fit_af8133j_get_result(int *ori, int16_t *accuracy);
u8 fit_af8133j_get_is_start(void);
//---------------------------------------------------------------------------
#endif
