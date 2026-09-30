#ifndef _APP_PLATFROM_H_
#define _APP_PLATFROM_H_

void app_platform_init(void);                                         //app平台相关初始化
void app_platform_process(void);                                      //app平台进程
void flash_address_data_save(pbap_pb_buf_t *value, uint8_t idx);
void flash_address_data_read(pbap_pb_buf_t *value, uint8_t idx);
void app_msg_pop_up();
void app_ab_msg_pop_up();

#endif  //_APP_PLATFROM_H_
