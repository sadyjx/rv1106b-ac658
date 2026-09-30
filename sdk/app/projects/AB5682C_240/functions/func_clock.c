#include "include.h"
#include "func.h"
#include "func_clock.h"

#if TRACE_EN
#define TRACE(...)              printf(__VA_ARGS__)
#else
#define TRACE(...)
#endif

#define DIALPLATE_NUM           (sizeof(dialplate_info) / sizeof(u32))

const u32 dialplate_info[] = {
    UI_BUF_DIALPLATE_1_BIN,
    UI_BUF_DIALPLATE_2_BIN,
    UI_BUF_DIALPLATE_3_BIN,
    UI_BUF_DIALPLATE_4_BIN,
    UI_BUF_DIALPLATE_5_BIN,
    UI_BUF_DIALPLATE_6_BIN,
//    UI_BUF_DIALPLATE_7_BIN,
    UI_BUF_DIALPLATE_8_BIN,
};

//表盘快捷按钮编号表
const u8 quick_btn_tbl[] =
{
    FUNC_NULL,
    FUNC_HEARTRATE,
    FUNC_BT,
    FUNC_ALARM_CLOCK,
    FUNC_BLOOD_OXYGEN,
    FUNC_BLOODSUGAR,
    FUNC_BLOOD_PRESSURE,
    FUNC_BREATHE,
    FUNC_CALCULATOR,

    FUNC_CAMERA,
    FUNC_TIMER,
    FUNC_SLEEP,
    FUNC_STOPWATCH,
    FUNC_WEATHER,
    FUNC_GAME,
    FUNC_STYLE,
    FUNC_ALTITUDE,
    FUNC_MAP,
    FUNC_MESSAGE,
    FUNC_SCAN,
    FUNC_VOICE,
    FUNC_ALIPAY,
    FUNC_COMPASS,
    FUNC_ADDRESS_BOOK,
    FUNC_SPORT,
    FUNC_CALL,
    FUNC_FINDPHONE,
    FUNC_CALENDAER,
    FUNC_ACTIVITY,
    FUNC_FLASHLIGHT,
    FUNC_SETTING,
};



int compo_get_animation_id(void);
void compo_animation_manual_next(compo_animation_t *animation);
void func_switch_to(u8 sta, u16 switch_mode);

u8 func_clock_get_max_dialplate_num(void)
{
    return (sizeof(dialplate_info) / sizeof(u32));
}

u32 func_clock_get_dialplate_info(u8 index)
{
    return dialplate_info[index];
}

//单击按钮
static void func_clock_button_click(void)
{
    u16 btn_id = compo_get_button_id();
    u16 animation_id = compo_get_animation_id();
    if (btn_id) {
        func_switch_to(quick_btn_tbl[btn_id], FUNC_SWITCH_LR_ZOOM_LEFT | FUNC_SWITCH_AUTO);
    } else if (animation_id) {
        compo_animation_t *animation = compo_getobj_byid(animation_id);
        if (animation->bond_data == COMPO_BOND_IMAGE_CLICK) {
            compo_animation_manual_next(animation);
        } else if (animation->bond_data == COMPO_BOND_ANIMATION_AREA_CLICK) {
            compo_animation_click_set_vis(animation);
        }
    }
}

compo_form_t *func_clock_form_create(void)
{
    u32 base_addr = dialplate_info[sys_cb.dialplate_index];
    u16 compo_num = bsp_uitool_header_phrase(base_addr);
    if (!compo_num) {
        halt(HALT_GUI_DIALPLATE_HEAD);
    }

    compo_form_t *frm = compo_form_create(true);
    bsp_uitool_create(frm, base_addr, compo_num);
    return frm;
}


//子功能公共事件处理
void func_clock_sub_process(void)
{
    func_process();                                     //刷新UI
}

//子功能公共消息处理
void func_clock_sub_message(size_msg_t msg)
{
    func_message(msg);
}

//时钟表盘功能事件处理
static void func_clock_process(void)
{
    func_process();                                  //刷新UI
}

//static void func_clock_swith(bool dir)
//{
//    if (dir) {
//        sys_cb.dialplate_index++;
//        if (sys_cb.dialplate_index > DIALPLATE_NUM - 1) {
//            sys_cb.dialplate_index = 0;
//        }
//    } else {
//        if (sys_cb.dialplate_index == 0) {
//            sys_cb.dialplate_index = DIALPLATE_NUM - 1;
//        } else {
//            sys_cb.dialplate_index--;
//        }
//    }
//    printf("dialplate index:%d\n", sys_cb.dialplate_index);
//    compo_form_destroy(func_cb.frm_main);
//    func_cb.frm_main = func_clock_form_create();
//}

//时钟表盘功能消息处理
static void func_clock_message(size_msg_t msg)
{
    switch (msg) {
    case MSG_CTP_SHORT_UP:
//        func_clock_sub_pullup();                //上拉菜单
        func_switch_to(FUNC_CARD, FUNC_SWITCH_MENU_PULLUP_UP);  //上拉卡片界面
        break;

    case MSG_CTP_SHORT_RIGHT:
//        func_clock_sub_side();                  //右拉边菜单
        func_switch_to(FUNC_SIDEBAR, FUNC_SWITCH_LR_ZOOM_RIGHT);  //右滑界面
        break;

    case MSG_CTP_SHORT_DOWN:
        func_clock_sub_dropdown();              //下拉菜单
        break;

    case MSG_CTP_CLICK:
        func_clock_button_click();
        break;

//    case MSG_QDEC_BACKWARD:
//        func_clock_swith(false);
//        break;
//
//    case MSG_QDEC_FORWARD:
//        func_clock_swith(true);
//        break;

    case MSG_CTP_LONG:
        //func_switch_to(FUNC_CLOCK_PREVIEW, FUNC_SWITCH_ZOOM_FADE_ENTER | FUNC_SWITCH_AUTO);                    //切换回主时钟
        func_clock_preview_switch(0);
        break;

    default:
        func_message(msg);
        break;
    }
}

//进入时钟表盘功能
static void func_clock_enter(void)
{
    func_cb.f_cb = func_zalloc(sizeof(f_clock_t));
    func_cb.frm_main = func_clock_form_create();
}

//退出时钟表盘功能
static void func_clock_exit(void)
{
    func_cb.last = FUNC_CLOCK;
}

//时钟表盘功能
void func_clock(void)
{
    printf("%s\n", __func__);
    func_clock_enter();
    while (func_cb.sta == FUNC_CLOCK) {
        func_clock_process();
        func_clock_message(msg_dequeue());
    }
    func_clock_exit();
}
