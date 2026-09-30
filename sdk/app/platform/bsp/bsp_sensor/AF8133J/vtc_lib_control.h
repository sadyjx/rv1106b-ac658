#ifndef VTC_LIB_CONTROL_H_
#define VTC_LIB_CONTROL_H_

#define TEMPLATE


#ifdef TEMPLATE
#define VTC_LIB_CONTROL_SFI() { 1000, 1, 0, 0, 1000, 0, 0, 0, 1000}
#define COMPASS_DIR 1
#define VTC_LIB_CONTROL_ORI_MOVING_AVG 1
const int32_t ori_avg_params[3] = {50,1,2};
const int32_t cali_condition_params[4] = {20,70,20,25};
const uint8_t accuracy_x_ratio_1[3] = {6,7,8}; //*10
const uint8_t cali_p2p_dist[5] = {2,3,4,6,12};

#endif


#endif
