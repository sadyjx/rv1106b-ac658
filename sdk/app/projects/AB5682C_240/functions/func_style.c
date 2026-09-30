#include "include.h"
#include "func.h"
#include "func_menu.h"

#define TRACE_EN    1

#if TRACE_EN
#define TRACE(...)              printf(__VA_ARGS__)
#else
#define TRACE(...)
#endif
/*
#if 0
typedef struct f_style_t_ {

} f_style_t;

char *style_str_list[MENU_STYLE_CNT] = {
    "蜂窝",
    "瀑布流",
    "列表",
    "九宫格",
    "九宫格（横向）",
    "网格",
    "圆盘",
    "环形",
    "万花筒",
    "天圆地方",
    "九宫格(边缘缩放)",
    "网格(边缘缩放)",
    "六边型",
    "列表(四宫格)",
};

//创建菜单风格窗体
compo_form_t *func_style_form_create(void)
{
    //新建窗体
    compo_form_t *frm = compo_form_create(true);

    //设置标题栏
    compo_form_set_mode(frm, COMPO_FORM_MODE_SHOW_TITLE | COMPO_FORM_MODE_SHOW_TIME);
    compo_form_set_title(frm, i18n[STR_STYLE]);

	//创建按键
    compo_button_t *btn = compo_button_create_by_image(frm, UI_BUF_ICON_MENU_BIN);
    compo_button_set_pos(btn, 160, 180);

	compo_textbox_t *txt_style = compo_textbox_create(frm, 8);
	compo_setid(txt_style, 8);
    compo_textbox_set_pos(txt_style, GUI_SCREEN_CENTER_X, 300);
    compo_textbox_set(txt_style, style_str_list[func_cb.menu_style]);

    return frm;
}

//菜单风格功能事件处理
static void func_style_process(void)
{
    func_process();
}

//菜单风格功能消息处理
static void func_style_message(size_msg_t msg)
{
    compo_textbox_t *txt_style = compo_getobj_byid(8);
    switch (msg) {
    case MSG_CTP_CLICK:
        func_cb.menu_style++;
        if (func_cb.menu_style >= MENU_STYLE_CNT) {
            func_cb.menu_style = MENU_STYLE_HONEYCOMB;
        }
        TRACE("set_menu_style:%d\n", func_cb.menu_style);
        compo_textbox_set(txt_style, style_str_list[func_cb.menu_style]);
        break;

    case MSG_CTP_LONG:
        break;

    case MSG_CTP_SHORT_UP:
    case MSG_QDEC_FORWARD:
        func_cb.menu_style++;
        if (func_cb.menu_style >= MENU_STYLE_CNT) {
            func_cb.menu_style = MENU_STYLE_HONEYCOMB;
        }
        TRACE("set_menu_style:%d\n", func_cb.menu_style);
        compo_textbox_set(txt_style, style_str_list[func_cb.menu_style]);
        break;

    case MSG_CTP_SHORT_DOWN:
    case MSG_QDEC_BACKWARD:
        if (func_cb.menu_style == 0) {
            func_cb.menu_style = MENU_STYLE_CNT - 1;
        } else {
            func_cb.menu_style--;
        }
        TRACE("set_menu_style:%d\n", func_cb.menu_style);
        compo_textbox_set(txt_style, style_str_list[func_cb.menu_style]);
        break;

    default:
        func_message(msg);
        break;
    }
}

//进入菜单风格功能
static void func_style_enter(void)
{
    func_cb.f_cb = func_zalloc(sizeof(f_style_t));
    func_cb.frm_main = func_style_form_create();
}

//退出菜单风格功能
static void func_style_exit(void)
{
    func_cb.last = FUNC_STYLE;
}

//菜单风格功能
void func_style(void)
{
    printf("%s\n", __func__);
    func_style_enter();
    while (func_cb.sta == FUNC_STYLE) {
        func_style_process();
        func_style_message(msg_dequeue());
    }
    func_style_exit();
}
#endif
*/



/*
char *style_str_list[MENU_STYLE_CNT] = {
    "蜂窝",
    "瀑布流",
    "列表",
    "九宫格",
    "九宫格（横向）",
    "网格",
    "圆盘",
    "环形",
    "万花筒",
    "天圆地方",
    "九宫格(边缘缩放)",
    "网格(边缘缩放)",
    "六边型",
    "列表(四宫格)",
};
*/

#define SET_LIST_CNT                       ((int)(sizeof(tbl_style_list) / sizeof(tbl_style_list[0])))

u8 func_menu_sub_skyrer_get_first_idx(void);

enum {
    COMPO_ID_LISTBOX = 1,
};

//风格列表tbl
static const compo_listbox_item_t tbl_style_list[] = {
    {STR_STYLE_SUDOKU_1,        UI_BUF_SETTING_LIGHT_BIN,           .menu_style = MENU_STYLE_SUDOKU},           //九宫格
    {STR_STYLE_SUDOKU_2,        UI_BUF_SETTING_LIGHT_BIN,           .menu_style = MENU_STYLE_SUDOKU_HRZ},       //九宫格(横向)
    {STR_STYLE_SUDOKU_3,        UI_BUF_SETTING_LIGHT_BIN,           .menu_style = MENU_STYLE_CUM_SUDOKU},       //九宫格(缩放)
    {STR_STYLE_DISK,            UI_BUF_SETTING_LIGHT_BIN,           .menu_style = MENU_STYLE_DISK},             //圆盘
    {STR_STYLE_GRID_1,          UI_BUF_SETTING_LIGHT_BIN,           .menu_style = MENU_STYLE_GRID},             //网格
    {STR_STYLE_GRID_2,          UI_BUF_SETTING_LIGHT_BIN,           .menu_style = MENU_STYLE_CUM_GRID},         //网格(缩放)
    {STR_STYLE_HEXAGON,         UI_BUF_SETTING_LIGHT_BIN,           .menu_style = MENU_STYLE_CUM_HEXAGON},      //六边形
    {STR_STYLE_HONEYCOMB,       UI_BUF_SETTING_LIGHT_BIN,           .menu_style = MENU_STYLE_HONEYCOMB},        //蜂窝
    {STR_STYLE_KALEIDOSCOPE,    UI_BUF_SETTING_LIGHT_BIN,           .menu_style = MENU_STYLE_KALE},             //万花筒
    {STR_STYLE_LIST_1,          UI_BUF_SETTING_LIGHT_BIN,           .menu_style = MENU_STYLE_LIST},             //列表
    {STR_STYLE_LIST_2,          UI_BUF_SETTING_LIGHT_BIN,           .menu_style = MENU_STYLE_CUM_FOURGRID},     //四宫格
    {STR_STYLE_RING,            UI_BUF_SETTING_LIGHT_BIN,           .menu_style = MENU_STYLE_RING},             //环形
    {STR_STYLE_SKYRER,          UI_BUF_SETTING_LIGHT_BIN,           .menu_style = MENU_STYLE_SKYRER},           //天圆地方
    {STR_STYLE_WATERFALL,       UI_BUF_SETTING_LIGHT_BIN,           .menu_style = MENU_STYLE_WATERFALL},        //瀑布
};

typedef struct f_style_t_ {
    compo_listbox_t *listbox;
    u8 sel_idx;
    bool flags;
} f_style_t;


u8 func_sel_style_bit(uint n)
{
    //TRACE("%s -> [%d,%d]\n", __func__, n, func_cb.menu_style);
    if (func_cb.menu_style == n) {
        return true;
    }

    return false;
}

//创建菜单风格窗体
compo_form_t *func_style_form_create(void)
{
    //新建窗体
    compo_form_t *frm = compo_form_create(true);

    //设置标题栏
    compo_form_set_mode(frm, COMPO_FORM_MODE_SHOW_TITLE | COMPO_FORM_MODE_SHOW_TIME);
    compo_form_set_title(frm, i18n[STR_STYLE]);

    //新建菜单选择列表
    compo_listbox_t *listbox = compo_listbox_create(frm, COMPO_LISTBOX_STYLE_SELECT);
    compo_listbox_set(listbox, tbl_style_list, SET_LIST_CNT);
    compo_listbox_set_bgimg(listbox, UI_BUF_COMMON_BG_BIN);
    compo_listbox_set_sta_icon(listbox, UI_BUF_COMPO_SELECT_ADD_BIN, /*UI_BUF_COMPO_SELECT_ADD_BIN*/0);
    compo_listbox_set_bithook(listbox, func_sel_style_bit);
    compo_setid(listbox, COMPO_ID_LISTBOX);

    uint8_t set_idx = sys_cb.set_idx;
    if (set_idx < 1) {
        set_idx = 1;
    }

    compo_listbox_set_focus_byidx(listbox, set_idx);
    compo_listbox_update(listbox);

    return frm;
}

//点进图标进入对应的菜单风格
static void func_set_sub_list_icon_click(void)
{
    int icon_idx;
    f_style_t *f_set = (f_style_t *)func_cb.f_cb;
    compo_listbox_t *listbox = f_set->listbox;
    u8 menu_style;

    icon_idx = compo_listbox_select(listbox, ctp_get_sxy());
    if (icon_idx < 0 || icon_idx >= SET_LIST_CNT) {
        return;
    }

    //根据图标索引获取应用ID
    menu_style = tbl_style_list[icon_idx].menu_style;

    //切换风格
    if (menu_style >= 0) {
        func_cb.menu_style = menu_style;
        if (func_cb.menu_style == MENU_STYLE_SKYRER) {
            func_cb.menu_idx = func_menu_sub_skyrer_get_first_idx();
        } else {
            func_cb.menu_idx = 0;           //切换风格后进入回中心位置
        }
        sys_cb.set_idx = listbox->focus_icon_idx;
    }
}

//切换到设置时钟页面
static void func_set_sub_list_switch_to_clock(void)
{
    u8 func_sta = FUNC_CLOCK;
    f_style_t *f_set = (f_style_t *)func_cb.f_cb;
    compo_listbox_t *listbox = f_set->listbox;
    widget_icon_t *icon = compo_listbox_select_byidx(listbox, 0);
    compo_form_t *frm = func_create_form(func_sta);
    func_switching(FUNC_SWITCH_ZOOM_FADE_ENTER | FUNC_SWITCH_AUTO, icon);
    compo_form_destroy(frm);
    func_cb.sta = func_sta;
    sys_cb.set_idx = 0;
}

//切换到设置菜单页面
//static void func_set_sub_list_switch_to_menu(void)
//{
//    u8 func_sta = FUNC_MENU;
//    f_style_t *f_set = (f_style_t *)func_cb.f_cb;
//    compo_listbox_t *listbox = f_set->listbox;
//    widget_icon_t *icon = compo_listbox_select_byidx(listbox, 0);
//    compo_form_t *frm = func_create_form(func_sta);
//    func_switching(FUNC_SWITCH_ZOOM_FADE_EXIT /*| FUNC_SWITCH_AUTO*/, icon);
//    compo_form_destroy(frm);
//    func_cb.sta = func_sta;
//    sys_cb.set_idx = 0;
//}

//菜单风格功能事件处理
static void func_style_process(void)
{
    f_style_t *f_set = (f_style_t *)func_cb.f_cb;
    compo_listbox_move(f_set->listbox);
    compo_listbox_update(f_set->listbox);
    func_process();
}

//菜单风格功能消息处理
static void func_style_message(size_msg_t msg)
{
    //compo_textbox_t *txt_style = compo_getobj_byid(8);
    f_style_t *f_set = (f_style_t *)func_cb.f_cb;
    compo_listbox_t *listbox = f_set->listbox;

    if (compo_listbox_message(listbox, msg)) {
        return;                                         //处理列表框信息
    }

    switch (msg) {
    case MSG_CTP_CLICK:
        func_set_sub_list_icon_click();                //单击图标
        break;

    case MSG_CTP_LONG:
        break;

    case MSG_CTP_SHORT_RIGHT:
        func_message(msg);
        //func_set_sub_list_switch_to_menu();
        sys_cb.set_idx = 0;
        break;

    case KU_DELAY_BACK:
        if (tick_check_expire(func_cb.enter_tick, TICK_IGNORE_KEY)) {
            func_set_sub_list_switch_to_clock();       //返回时钟
        }
        break;

    default:
        func_message(msg);
        break;
    }
}

//进入菜单风格功能
static void func_style_enter(void)
{
    func_cb.f_cb = func_zalloc(sizeof(f_style_t));
    func_cb.frm_main = func_style_form_create();

    f_style_t *f_set = (f_style_t *)func_cb.f_cb;
    f_set->listbox = compo_getobj_byid(COMPO_ID_LISTBOX);
    compo_listbox_t *listbox = f_set->listbox;
    if (listbox->type != COMPO_TYPE_LISTBOX) {
        halt(HALT_GUI_COMPO_LISTBOX_TYPE);
    }
    listbox->mcb = func_zalloc(sizeof(compo_listbox_move_cb_t));        //建立移动控制块，退出时需要释放
    compo_listbox_move_init_modify(listbox, 127, compo_listbox_gety_byidx(listbox, SET_LIST_CNT - 2));
    func_cb.enter_tick = tick_get();

}

//退出菜单风格功能
static void func_style_exit(void)
{
    printf("%s exit\n", __func__);
    f_style_t *f_set = (f_style_t *)func_cb.f_cb;
    compo_listbox_t *listbox = f_set->listbox;
    func_free(listbox->mcb);
    func_cb.last = FUNC_STYLE;
}

//菜单风格功能
void func_style(void)
{
    printf("%s\n", __func__);
    func_style_enter();
    while (func_cb.sta == FUNC_STYLE) {
        func_style_process();
        func_style_message(msg_dequeue());
    }
    func_style_exit();
}











