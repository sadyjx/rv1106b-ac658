#include "include.h"
#include "func.h"

#if TRACE_EN
#define TRACE(...)              printf(__VA_ARGS__)
#else
#define TRACE(...)
#endif

typedef struct f_alipay_t_ {

} f_alipay_t;

//创建支付宝窗体
compo_form_t *func_alipay_form_create(void)
{
    //新建窗体
    compo_form_t *frm = compo_form_create(true);

    //设置标题栏
    compo_form_set_mode(frm, COMPO_FORM_MODE_SHOW_TITLE | COMPO_FORM_MODE_SHOW_TIME);
    compo_form_set_title(frm, i18n[STR_ALIPAY]);

    //创建按键
    compo_button_t *btn = compo_button_create_by_image(frm, UI_BUF_ICON_ALIPAY_BIN);
    compo_button_set_pos(btn, 160, 180);

    return frm;
}

//支付宝功能事件处理
static void func_alipay_process(void)
{
    func_process();
}

//支付宝功能消息处理
static void func_alipay_message(size_msg_t msg)
{
    switch (msg) {
    case MSG_CTP_CLICK:
        break;

    case MSG_CTP_SHORT_UP:
        break;

    case MSG_CTP_SHORT_DOWN:
        break;

    case MSG_CTP_LONG:
        break;

    default:
        func_message(msg);
        break;
    }
}

//进入支付宝功能
static void func_alipay_enter(void)
{
    func_cb.f_cb = func_zalloc(sizeof(f_alipay_t));
    func_cb.frm_main = func_alipay_form_create();
}

//退出支付宝功能
static void func_alipay_exit(void)
{
    func_cb.last = FUNC_ALIPAY;
}

//支付宝功能
void func_alipay(void)
{
    printf("%s\n", __func__);
    func_alipay_enter();
    while (func_cb.sta == FUNC_ALIPAY) {
        func_alipay_process();
        func_alipay_message(msg_dequeue());
    }
    func_alipay_exit();
}
