#ifndef __AFDIRECTION_H__
#define __AFDIRECTION_H__

#if defined(__cplusplus)
#define VTC_LIB_C_API_START extern "C" {
#define VTC_LIB_C_API_END  }
#else
#define VTC_LIB_C_API_START
#define VTC_LIB_C_API_END
#endif

//#define bebug_section
//#include "VTC_math.h"
//#define VTC_DEBUG_LOG
//================================================================
//typedef struct
//{
   // extern float mx;  //x value
    //extern float my;  //y value
   // extern float mz;  //z value

    //float ori_data[3];
   //extern unsigned int odr; //samping rate
    //unsigned int timestamp;
    //char accuracy;
//}AF_ValueTypeDef;
//AF_ValueTypeDef* af_value;
//================================================================
//VTC_LIB_C_API_START
#ifdef VTC_DEBUG_LOG
extern int debug_log[20];
#endif
//extern float Xoff, Yoff, Zoff;
#ifndef  CAL_BY_SPHERE
extern int32_t trans_matrix[3][3];
#endif
//extern int16_t accuracy ;
#ifndef bebug_section

//float ori_weight_fast = 0.5, ori_weight_slow = 0.01; // more than 1 ,整數庫中 參數乘100倍
//float fast_slow_switch_angle = 2;

extern int8_t ori_moving_avg;
extern int32_t ori_weight_fast;
extern int32_t ori_weight_slow;
extern int32_t fast_slow_switch_angle;
extern int32_t static_sfi[9];
extern int calibration_number_mul;
extern uint8_t ACCUARY_3_RATIO_1;
extern uint8_t ACCUARY_2_RATIO_1;
extern uint8_t ACCUARY_1_RATIO_1;
extern int32_t calibration_p2p_distance0 ;//144*100
extern int32_t calibration_p2p_distance1 ;//180*100
extern int32_t calibration_p2p_distance2 ;//216*100
extern int32_t calibration_p2p_distance3 ;//252*100
extern int32_t calibration_p2p_distance4 ;//350*100




//extern int16_t mag_axis[3];
extern int radius_max_threshold;
extern int radius_min_threshold;
extern int radius_wide_threshold;



extern int16_t vtc_algo_initial(void);
extern int16_t vtc_sfi_compensate(int32_t *SFI);
extern int16_t vtc_odr_change(int16_t odrs);
//extern int16_t vtc_set_mag_axis(int16_t *axis);  //{1,-2,-3}
extern int16_t vtc_set_param(int16_t *param);

extern int16_t vtc_algo_run(int32_t *acc_data, int32_t *mag_datax);
extern int16_t vtc_get_magneticfield(int32_t *mag, int16_t *status);
extern int16_t vtc_get_orientation(int32_t *ori, int16_t *status);
extern void vtc_get_offset(int32_t *mag_offset);


#endif
//---------------------------------------------------------------------------
#endif
