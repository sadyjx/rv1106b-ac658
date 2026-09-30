#include "include.h"

#if (USE_APP_TYPE == USE_AB_APP)
void app_ab_data_storage_process(void);
void app_ab_data_storage_init(void);
#endif

void app_platform_process(void)
{
#if (USE_APP_TYPE == USE_AB_APP)
    app_ab_data_storage_process();
#endif
}

void app_platform_init(void)
{
#if (USE_APP_TYPE == USE_AB_APP)
    app_ab_data_storage_init();
    app_ab_remind_init();
#endif
}

void flash_address_data_save(pbap_pb_buf_t *value, uint8_t idx)
{
    printf("save[0x%x]%s,%s\n", FLASH_ADDRESS_DATA_ADDR + idx * sizeof(pbap_pb_buf_t), value->name, value->num);
    if (idx == 0) {
        os_spiflash_erase(FLASH_ADDRESS_DATA_ADDR);
    }
    os_spiflash_program(value, FLASH_ADDRESS_DATA_ADDR + idx * (sizeof(value->name) + sizeof(value->num)), sizeof(value->name) + sizeof(value->num));
}

void flash_address_data_read(pbap_pb_buf_t *value, uint8_t idx)
{
    os_spiflash_read(value, FLASH_ADDRESS_DATA_ADDR + idx * (sizeof(value->name) + sizeof(value->num)), sizeof(value->name) + sizeof(value->num));
}


void app_msg_pop_up()
{
    if (sys_cb.gui_sleep_sta) {
        sys_cb.gui_need_wakeup = 1;
    }
    reset_sleep_delay_all();

    msg_enqueue(EVT_CLOCK_DROPDOWN_EXIT);
    msg_enqueue(EVT_MSGBOX_EXIT);
    msg_enqueue(EVT_WATCH_MSG_POP_UP);
}

void app_ab_msg_pop_up()
{
    char *msg = NULL;
    char *title = NULL;
#if LE_ANCS_CLIENT_EN
    ble_ancs_msg_cb_t *ble_msg = ble_app_ancs_get_msg();
#else
    ble_msg_cb_t *ble_msg = &app_data.sector0.ble_msg_cb;
#endif
    msg = (char *)&ble_msg->msg_content[ble_msg->msg_show_num];
    title = (char *)&ble_msg->msg_title[ble_msg->msg_show_num];
    int res = msgbox(msg, title, MSGBOX_MODE_BTN_DELETE, MSGBOX_MSG_TYPE_WECHAT);
    if (res == MSGBOX_RES_DELETE) {
        //TODO: delete msg
    }
}
