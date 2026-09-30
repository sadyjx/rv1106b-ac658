#include "include.h"
#include "func.h"

#define TRACE_EN    0

#if TRACE_EN
#define TRACE(...)              printf(__VA_ARGS__)
#else
#define TRACE(...)
#endif

#define COVER_ITEM_CNT            ((int)(sizeof(tbl_cover_item) / sizeof(tbl_cover_item[0])))


typedef struct f_cover_item_t_ {
    u32 res_addr;
    u8 str_idx;
    s16 pic_y;
    s16 txt_y;
} f_cover_item_t;

//和func_cover.h里的宏定义顺序一致
static const f_cover_item_t tbl_cover_item[] = {
    /*   res_addr,                              str_idx,                pic_y,          txt_y   */
    {UI_BUF_POP_UP_ALARM_CLOCK_BIN,             STR_ALARM_CLOCK,        102,            190},
    {UI_BUF_POP_UP_SEDENTARY_CLOCK_BIN,         STR_SEDENTARY_REMIND,   102,            190},
    {UI_BUF_POP_UP_WATER_CLOCK_BIN,             STR_DRINK_REMIND,       102,            190},
    {UI_BUF_POP_UP_FIND_WATCH_BIN,              STR_FIND_WATCH,         175,            290},
    {UI_BUF_POP_UP_GOAL_ACHIEVEMENT_BIN,        STR_GOAL_ACHIEVE,       175,            290},
    {UI_BUF_POP_UP_BLUETOOTH_CONNECTION_BIN,    STR_BT_CONNECT,         175,            290},
    {UI_BUF_POP_UP_APP_CONNECTION_BIN,          STR_APP_CONNECT,        175,            290},
};

typedef struct f_cover_t_ {

} f_cover_t;


u32 func_cover_get_pic_res_addr()
{
    return tbl_cover_item[sys_cb.cover_index - 1].res_addr;
}

u8 func_cover_get_str_idx()
{
    return tbl_cover_item[sys_cb.cover_index - 1].str_idx;
}

s16 func_cover_get_pic_y()
{
    return tbl_cover_item[sys_cb.cover_index - 1].pic_y;
}

s16 func_cover_get_txt_y()
{
    return tbl_cover_item[sys_cb.cover_index - 1].txt_y;
}

void gui_cover_msg_enqueue(uint8_t index)
{
    if (bt_cb.disp_status >= BT_STA_INCOMING && bt_cb.disp_status <= BT_STA_INCALL) {
        return;
    }
    sys_cb.cover_index = index;
    msg_enqueue(EVT_MSGBOX_EXIT);
    msg_enqueue(EVT_CLOCK_DROPDOWN_EXIT);
    msg_enqueue(EVT_WATCH_SET_COVER);
}

void gui_set_cover_index(uint8_t index)
{
    printf("%s:%d\n", __func__, index);
    if (index > COVER_ITEM_CNT) {
        printf("cover index exceed!\n");
        return;
    }
    if (!COVER_ITEM_CNT) {
        return;
    }
#if SECURITY_PAY_EN
    if (func_cb.sta == FUNC_ALIPAY) {
        //支付宝绑定的时候不进行跳转
        return;
    }
#endif // SECURITY_PAY_EN
    sys_cb.cover_index = index;
    u8 mode = MSGBOX_MODE_BTN_NONE;
    if (sys_cb.cover_index) {
        char *msg = (char *)i18n[tbl_cover_item[sys_cb.cover_index - 1].str_idx];
        char title[8] = {'\0'};
        if ((sys_cb.cover_index >= COVER_ALARM) && (sys_cb.cover_index <= COVER_HEALTH_DRINK)) {
            if (sys_cb.cover_index == COVER_ALARM) {
                alarm_clock_t *alarm_p = {0};
#if (USE_APP_TYPE == USE_AB_APP)
                if (app_data.alarm_ring == ALARM_NUM_MAX) {     //贪睡闹钟
                    alarm_p = &app_data.alarm_later;
                } else {                                        //用户闹钟
                    alarm_p = &app_data.sector0.alarm[app_data.alarm_ring];
                }
#endif
                snprintf(title, sizeof(title), "%02d:%02d", alarm_p->hour, alarm_p->minute);
            } else if (sys_cb.cover_index == COVER_HEALTH_DRINK || sys_cb.cover_index == COVER_HEALTH_SEDENTARY) {
                tm_t tm = time_to_tm(RTCCNT);
                snprintf(title, sizeof(title), "%02d:%02d", tm.hour, tm.min);
            }
            mode = MSGBOX_MODE_BTN_REMIND_LATER_CLOSE;
        }

        int res = msgbox(msg, title, mode, MSGBOX_MSG_TYPE_COVER);
        if (res == MSGBOX_RES_REMIND_LATER) {
            if (sys_cb.cover_index == COVER_ALARM) {
#if (USE_APP_TYPE == USE_AB_APP)
                if (!app_data.sector0.alarm[app_data.alarm_ring].remind_later) {
                    alarm_remind_later_set(5);  //稍后提醒时间默认为5分钟
                    alarm_later_check();
                }
#endif
           }
        }
    }
}
