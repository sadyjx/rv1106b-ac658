#include "include.h"

#if  (SENSOR_GEO_SEL == SENSOR_GEO_AF8133J)
#include "af8133j_nonfloat.h"
#include "vtc_lib_control.h"
#include "vtc_algo.h"
#include "fit_af8133j.h"

// first call mag_sensor_algo_init(uint8_t odr)
// then call MagCali_GetOri to get compass data.




/*****************************************************************************
 Initialize m-sensor calibration parameters or adjust configurations

 [input]  none
 [ouput]  none
 [return] none
*****************************************************************************/


//演算法库的参数
int32_t static_sfi[9] = VTC_LIB_CONTROL_SFI(); //sfi matrix*1000
int8_t ori_moving_avg = VTC_LIB_CONTROL_ORI_MOVING_AVG;  // Orientation filter 1:Turn on ,0: turn off
int32_t ori_weight_fast = ori_avg_params[0]; //Orientation filter weight (0 < n <= 100)
int32_t ori_weight_slow = ori_avg_params[1];  //Orientation filter weight (0 < n < 100)
int32_t fast_slow_switch_angle = ori_avg_params[2]; //angle threshold
int calibration_number_mul = cali_condition_params[0];  // if n = 10 => 1.0,n = 20 =>2.0
int radius_max_threshold = cali_condition_params[1];
int radius_min_threshold = cali_condition_params[2];
int radius_wide_threshold = cali_condition_params[3];
uint8_t ACCUARY_3_RATIO_1 = accuracy_x_ratio_1[0];
uint8_t ACCUARY_2_RATIO_1 = accuracy_x_ratio_1[1];
uint8_t ACCUARY_1_RATIO_1 = accuracy_x_ratio_1[2];
int32_t calibration_p2p_distance0 = cali_p2p_dist[0];//144*100
int32_t calibration_p2p_distance1 = cali_p2p_dist[1];//180*100
int32_t calibration_p2p_distance2 = cali_p2p_dist[2];//216*100
int32_t calibration_p2p_distance3 = cali_p2p_dist[3];//252*100
int32_t calibration_p2p_distance4 = cali_p2p_dist[4];//350*100

int comp_coeff[4];
#define vtc_sign(x)       ((x < 0) ? -1 : 1)
#define vtc_fabs(x)       (vtc_sign(x) * x)


/*****************************************************************************
 Initialize m-sensor calibration parameters or adjust configurations

 [input]  none
 [ouput]  none
 [return] none
*****************************************************************************/

void sensor_placement_adjustment(int32_t *data)
{
    int32_t tmp[3];
    int8_t axis[3] = {0};
    switch(COMPASS_DIR)
  {
    case 0:
          axis[0] = -2;
          axis[1] = -1;
          axis[2] = -3;
          break;
    case 1:
          axis[0] = 1;
          axis[1] = -2;
          axis[2] = -3;
          break;
    case 2:
          axis[0] = -1;
          axis[1] = 2;
          axis[2] = -3;
          break;
    case 3:
          axis[0] = 2;
          axis[1] = 1;
          axis[2] = -3;
          break;
    case 4:
          axis[0] = 2;
          axis[1] = -1;
          axis[2] = 3;
          break;
    case 5:
          axis[0] = -1;
          axis[1] = -2;
          axis[2] = 3;
          break;
    case 6:
          axis[0] = 1;
          axis[1] = 2;
          axis[2] = 3;
          break;
    case 7:
          axis[0] = -2;
          axis[1] = 1;
          axis[2] = 3;
      break;
    default:
      break;
  }

    tmp[0] = data[vtc_fabs(axis[0])-1] * vtc_sign(axis[0]);
    tmp[1] = data[vtc_fabs(axis[1])-1] * vtc_sign(axis[1]);
    tmp[2] = data[vtc_fabs(axis[2])-1] * vtc_sign(axis[2]);

    for(int i=0;i<3;i++)
        data[i] = tmp[i];
}

static int AF8133J_sin_table[31]=
{
       0,
      87,  174,  261,  348,  436,
     523,  610,  697,  784,  871,
     958, 1045, 1132, 1218, 1305,
    1391, 1478, 1564, 1650, 1736,
    1822, 1908, 1993, 2079, 2164,
    2249, 2334, 2419, 2503, 2588
};
uint8_t get_pcode(void)
{
    uint8_t data[1] = {0};
    AF8133J_i2c_read(0x00,1,data);
    return data[0];
}

bool mag_sensor_driver_init(void)
{
	uint8_t data[3] = {0};
	int  len=3;
	int i;
	AF8133J_i2c_write(0x10, 0x55);
	AF8133J_i2c_write(0x14, 0x3E);
	AF8133J_i2c_write(0x13, 0x04);
	AF8133J_i2c_write(0x22, 0x15);
	AF8133J_i2c_write(0x32, 0x66);
	AF8133J_i2c_write(0x0B, 0x12);  //range 2200uT
	AF8133J_i2c_write(0x0A, 0x01);
    delay_ms(5);
	AF8133J_i2c_write(0x14, 0x38);
	//AF8133J_i2c_write(0x32, 0x66);

    AF8133J_i2c_read(0x3C,len,data);
    if(data[0] == 0 && data[1] == 0 && data[2] == 0)
    {
        return false;
    }
    else
    {
        comp_coeff[0] = ((data[0] & 0x08) ? ((data[0]&0x0F) - 0x10) : (data[0]&0x0F)) / 2;
        comp_coeff[1] = ((data[0] & 0x80) ? (((data[0]&0xF0) >> 4) - 0x10) : ((data[0]&0xF0) >> 4)) / 2;
        comp_coeff[2] = ((data[1] & 0x80) ? (data[1] - 0x100) : data[1]) / 2;
        comp_coeff[3] = ((data[2] & 0x80) ? (data[2] - 0x100) : data[2]) / 2;

		for(i=0;i<4;i++)
		{
			int sign = (comp_coeff[i] < 0) ? -1 : 1;

			comp_coeff[i] = sign * comp_coeff[i];

			if(((i ==0 || i== 1) && comp_coeff[i] <= 8) ||
				((i ==2 || i== 3) && comp_coeff[i] <= 30))
			{
				comp_coeff[i] = sign * AF8133J_sin_table[comp_coeff[i]];
			}
			else{
				comp_coeff[i] = 0;
			}
		}
        //for(i=0;i<4;i++)
        //    comp_coeff[i] = sin(degree2radian(comp_coeff[i]));
    }
    return true;
}


void mag_af8133j_init(uint8_t odr)  // odr set 25 ,50, 100 Hz
{

    mag_sensor_driver_init();
	vtc_algo_initial();
	vtc_odr_change(odr);


}

void get_msensor_data(int *mag)
{
	uint8_t data[6];
	int len=6;
	int16_t buf[3];
	int  i;

	AF8133J_i2c_read(0x03, len, data);

    buf[0] = ((int16_t) data[1]) << 8 | ((int16_t) data[0]);
    buf[1] = ((int16_t) data[3]) << 8 | ((int16_t) data[2]);
    buf[2] = ((int16_t) data[5]) << 8 | ((int16_t) data[4]);

    for(i=0;i<3;i++) buf[i] = (buf[i] > 32767) ? (buf[i] - 65536) : buf[i];

    mag[0] = (buf[0] + (comp_coeff[0]*buf[1])/10000);
    mag[1] = ((comp_coeff[1]*buf[0])/10000 + buf[1]);
    mag[2] = ((comp_coeff[2]*buf[0])/ 10000 + (comp_coeff[3]*buf[1])/ 10000 + buf[2]);

	mag[0] = (mag[0]*72);
	mag[1] = (mag[1]*72);
	mag[2] = (mag[2]*72);

    sensor_placement_adjustment((int32_t*)mag);


//    log_info("**AF8133J get_msensor_data:buf raw data: %d, %d, %d \r\n",buf[0],buf[1],buf[2]);
//    log_info("**AF8133J mag comp_coeff : %f, %f, %f, %f \r\n",comp_coeff[0],comp_coeff[1],comp_coeff[2],comp_coeff[3]);
//    log_info("**AF8133J get_msensor_data:mag raw1 data: %f, %f, %f \r\n",mag[0],mag[1],mag[2]);
    AF8133J_i2c_write(0x0A, 0x01);

}

void MagCali_GetOri(int *acc_data,   //input 9.8m *10000
                    int *mag_cali,
                    int *ori_data,    //output degree int ori_data[3];
                    int16_t* accuracy)

{
    get_msensor_data(mag_cali);
    vtc_algo_run((int32_t*)acc_data,(int32_t*)mag_cali);
    vtc_get_magneticfield((int32_t *)mag_cali,(int16_t *)accuracy);
    vtc_get_orientation((int32_t *)ori_data,(int16_t *)accuracy);  // compass degree is ori_data[0];
   // printf("ori_data: %d  %d  %d accuracy: %d \n", ori_data[0], ori_data[1], ori_data[2], accuracy);
}

#endif
