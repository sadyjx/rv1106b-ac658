#include "include.h"

#define MAX_DIG_VAL             32767
#define AEC_DIG_P0DB            (MAX_DIG_VAL * 1.000000)
#define AEC_DIG_P1DB            (MAX_DIG_VAL * 1.122018)
#define AEC_DIG_P2DB            (MAX_DIG_VAL * 1.258925)
#define AEC_DIG_P3DB            (MAX_DIG_VAL * 1.412538)
#define AEC_DIG_P4DB            (MAX_DIG_VAL * 1.584893)
#define AEC_DIG_P5DB            (MAX_DIG_VAL * 1.778279)
#define AEC_DIG_P6DB            (MAX_DIG_VAL * 1.995262)
#define AEC_DIG_P7DB            (MAX_DIG_VAL * 2.238721)
#define AEC_DIG_P8DB            (MAX_DIG_VAL * 2.511886)
#define AEC_DIG_P9DB            (MAX_DIG_VAL * 2.818383)
#define AEC_DIG_P10DB           (MAX_DIG_VAL * 3.162278)
#define AEC_DIG_P11DB           (MAX_DIG_VAL * 3.548134)
#define AEC_DIG_P12DB           (MAX_DIG_VAL * 3.981072)
#define AEC_DIG_P13DB           (MAX_DIG_VAL * 4.466836)
#define AEC_DIG_P14DB           (MAX_DIG_VAL * 5.011872)
#define AEC_DIG_P15DB           (MAX_DIG_VAL * 5.623413)


static bt_voice_cfg_t bt_voice_cb AT(.sco_data);
uint8_t cfg_bt_sco_dump = BT_SCO_DUMP_EN;
//是否拒绝通话建立前的SCO连接请求，0-不拒绝，1-拒绝SCO建立，2-SCO建立后移除
uint8_t cfg_bt_reject_sco_before_incall = 0;

void bt_voice_init(bt_voice_cfg_t *p);
void bt_voice_exit(void);
bool bt_sco_eq_drc_init(u32 msbc_flag);
void bt_sco_eq_drc_exit(void);
void bt_sco_magic_init(void);
void bt_sco_magic_exit(void);

AT(.rodata.mic_gain)
const int mic_gain_tbl[15] = {
    AEC_DIG_P1DB,
    AEC_DIG_P2DB,
    AEC_DIG_P3DB,
    AEC_DIG_P4DB,
    AEC_DIG_P5DB,
    AEC_DIG_P6DB,
    AEC_DIG_P7DB,
    AEC_DIG_P8DB,
    AEC_DIG_P9DB,
    AEC_DIG_P10DB,
    AEC_DIG_P11DB,
    AEC_DIG_P12DB,
    AEC_DIG_P13DB,
    AEC_DIG_P14DB,
    AEC_DIG_P15DB,
};

#if BT_SCO_APP_DBG_EN
bt_voice_cfg_t *bt_voice_ptr = &bt_voice_cb;

//通话APP设置MIC模拟增益
AT(.text.sco_app_dbg.app)
void sco_app_set_anl_gain(u8 gain)
{
    xcfg_cb.bt_anl_gain = gain;
}

//通话APP设置MIC数字增益
AT(.text.sco_app_dbg.app)
void sco_app_set_dig_gain(u8 gain)
{
    xcfg_cb.bt_dig_gain = gain;
}

//通话APP设置后置增益
AT(.text.sco_app_dbg.app)
void sco_app_set_post_gain(u8 gain)
{
    xcfg_cb.mic_post_gain = gain;
}

//通话APP设置降噪算法使能
AT(.text.sco_app_dbg.app)
void sco_app_set_nr_en(bool en)
{
    xcfg_cb.bt_sco_nr_en = en;
}

//通话APP设置降噪算法参数
AT(.text.sco_app_dbg.app)
void sco_app_set_nr_level(u8 level)
{
    xcfg_cb.bt_sco_nr_level = level;
}

//通话APP设置汽车喇叭声降噪使能
AT(.text.sco_app_dbg.app)
void sco_app_set_trumpet_nr_en(bool en)
{
    xcfg_cb.bt_sco_nr_trumpet_en = en;
}

//通话APP设置AEC算法使能
AT(.text.sco_app_dbg.app)
void sco_app_set_aec_en(bool en)
{
    xcfg_cb.bt_aec_en = en;
}

//通话APP设置AEC回声消除级别
AT(.text.sco_app_dbg.app)
void sco_app_set_aec_echo_level(u8 level)
{
    xcfg_cb.bt_echo_level = level;
}

//通话APP设置AEC远端补偿值
AT(.text.sco_app_dbg.app)
void sco_app_set_aec_far_offset(u8 offset)
{
    xcfg_cb.bt_far_offset = offset;
}

//用于获取应用层的值
AT(.text.sco_app_dbg.app)
u8 bt_sco_dbg_call_var_get(u8 index)
{
    switch (index) {
    case 0:
        return xcfg_cb.bt_anl_gain;
    case 1:
        return xcfg_cb.bt_dig_gain;
    case 2:
        return xcfg_cb.mic_post_gain;
    default:
        return 0;
    }
}
#endif

#if BT_SCO_DBG_EN
void sdadc_set_digital_gain(u8 gain);
void sco_audio_set_param(u8 *ptr, u8 size)
{
    xcfg_cb.bt_anl_gain = ptr[3];
    set_mic_analog_gain(ptr[3], CH_MIC_PF0);

    xcfg_cb.bt_dig_gain = ptr[4] & 0x3f;
    sdadc_set_digital_gain(xcfg_cb.bt_dig_gain);

    xcfg_cb.mic_post_gain = ptr[5] & 0x0f;

    xcfg_cb.bt_sco_nr_level = ptr[6] & 0x0f;

    xcfg_cb.bt_echo_level = ptr[8] & 0x7;
    bt_voice_cb.aec_echo_level = xcfg_cb.bt_echo_level;

    xcfg_cb.bt_far_offset = ptr[9];
    bt_voice_cb.aec_far_offset = ptr[9];

//    printf("anl gain: %d\n", xcfg_cb.bt_anl_gain);
//    printf("dig gain: %d\n", xcfg_cb.bt_dig_gain);
//    printf("post gain: %d\n", xcfg_cb.mic_post_gain);
//    printf("echo level: %d\n", xcfg_cb.bt_echo_level);
//    printf("far offset: %d\n", xcfg_cb.bt_far_offset);
}
#endif // BT_SCO_DBG_EN

#if FUNC_BT_EN
bool hfp_hf_check_is_3way(void);

void hfp_hf_call_notice(uint32_t evt)
{
    switch (evt) {
    case BT_NOTICE_INCOMING:
        printf("===>>> InComing, is 3way:%d\n", hfp_hf_check_is_3way());
        break;
    case BT_NOTICE_OUTGOING:
        printf("===>>> OutGoing, is 3way:%d\n", hfp_hf_check_is_3way());
        break;
    case BT_NOTICE_INCALL:
        printf("===>>> InCall,   is 3way:%d\n", hfp_hf_check_is_3way());
        break;
    case BT_NOTICE_ENDCALL:
        printf("===>>> EndCall\n");
        bt_cb.number_sta = false;
        break;
    case BT_NOTICE_CALL_NUMBER:
        printf("===>>> Number: %s\n", hfp_get_last_call_number(0));
        bt_cb.number_sta = true;
        msg_enqueue(EVT_CALL_NUMBER_UPDATE);
        break;
    }
}

#if BT_HFP_3WAY_CTRL_EN

///三方来电号码更新控制
AT(.com_text.hfp)
bool hfp_hf_3way_number_update_control(void)
{
    return true;
}

/**
 * @brief clcc 解析回调
 *
 * @param idx 通话序列索引（下标从1开始）
 * @param dir 0:去电 1:来电
 * @param status 0:活动中
 *               1:挂起
 *               2:拨号中（仅去电）
 *               3:提醒中（仅去电）
 *               4:来电中（仅来电）
 *               5:等待中（仅来电）
 * @param mode 0:通话 1:数据 2:传真
 * @param mpty 0:不是多方呼叫 1:是多方呼叫
 * @param number 号码
 * @param type
 */
void hfp_hf_parse_clcc_cb(uint8_t idx, uint8_t dir, uint8_t status, uint8_t mode, uint8_t mpty, char *number, uint8_t type)
{}

#endif //HFP_3WAY_CONTROL_EN

ALIGNED(64)
void sco_set_incall_flag(u8 bit)
{
    GLOBAL_INT_DISABLE();
    sys_cb.incall_flag |= bit;
    GLOBAL_INT_RESTORE();
}

ALIGNED(128)
bool sco_clr_incall_flag(u8 bit)
{
    bool ret = false;
    GLOBAL_INT_DISABLE();
    if(sys_cb.incall_flag == INCALL_FLAG_FADE) {
        ret = true;
    }
    sys_cb.incall_flag &= ~bit;
    GLOBAL_INT_RESTORE();
    return ret;
}

void sco_audio_init(void)
{
    memset(&bt_voice_cb, 0, sizeof(bt_voice_cfg_t));
    if (xcfg_cb.mic_post_gain) {
        bt_voice_cb.post_gain = mic_gain_tbl[xcfg_cb.mic_post_gain - 1];
    }
#if BT_AEC_EN
    if (xcfg_cb.bt_aec_en) {
        xcfg_cb.bt_alc_en = 0;
        bt_voice_cb.aec_en          = 1;
        bt_voice_cb.aec_echo_level  = BT_ECHO_LEVEL;
        bt_voice_cb.aec_far_offset  = BT_FAR_OFFSET;
        bt_voice_cb.ef2df_copy_en   = 0;
        bt_voice_cb.nlp_monosig     = 0;
        bt_voice_cb.nlp_bypass      = 0;
        bt_voice_cb.hnltmp_level    = 0;                    //范围：0~6, 值越大双讲越好，nlp回声抑制变差
    }
#endif

#if BT_ALC_EN
    if (xcfg_cb.bt_alc_en) {
        bt_voice_cb.alc_en = 1;
        bt_voice_cb.alc_fade_in_delay = BT_ALC_FADE_IN_DELAY;
        bt_voice_cb.alc_fade_in_step = BT_ALC_FADE_IN_STEP;
        bt_voice_cb.alc_fade_out_delay = BT_ALC_FADE_OUT_DELAY;
        bt_voice_cb.alc_fade_out_step = BT_ALC_FADE_OUT_STEP;
        bt_voice_cb.alc_far_voice_thr = BT_ALC_VOICE_THR;
        if (!bt_sco_is_msbc()) {
            bt_voice_cb.alc_fade_in_delay >>= 1;
            bt_voice_cb.alc_fade_out_delay >>= 1;
            bt_voice_cb.alc_fade_in_step <<= 1;
            bt_voice_cb.alc_fade_out_step <<= 1;
        }
    }
#endif

#if BT_SCO_NR_EN
    bt_voice_cb.near_nr.enable          = xcfg_cb.bt_sco_nr_en;
    bt_voice_cb.near_nr.level           = BT_SCO_NR_LEVEL;
    bt_voice_cb.near_nr.mode            = 0;
    bt_voice_cb.near_nr.prior_opt_idx   = 10;
    bt_voice_cb.near_nr.converg_en      = 0;
    bt_voice_cb.near_nr.trumpet_en      = BT_SCO_NR_TRUMPET_EN;
    bt_voice_cb.near_nr.trumpet_smooth  = 0x2666;
    bt_voice_cb.near_nr.trumpet_range   = 0xccd;
#endif

#if BT_SCO_FAR_NR_EN
    bt_voice_cb.far_nr.enable           = BT_SCO_FAR_NR_EN;
    bt_voice_cb.far_nr.level            = BT_SCO_FAR_NR_LEVEL;
    bt_voice_cb.far_nr.noise_thr        = BT_SCO_FAR_NOISE_THR;
#endif

#if BT_SCO_MAV_EN
    bt_voice_cb.mic_mav_en              = 1;
    bt_sco_magic_init();
#endif

    if (bt_sco_eq_drc_init(bt_sco_is_msbc())) {     //设置DAC、MIC EQ/DRC
        bt_voice_cb.mic_eq_en = 1;
    }
    sco_set_incall_flag(INCALL_FLAG_SCO);
    bt_voice_init(&bt_voice_cb);

#if BT_SCO_APP_DBG_EN
    bt_sco_app_dbg_init();                      //通话debug模式中，会重新初始化一遍通话参数
#endif // BT_SCO_APP_DBG_EN

    dac_set_anl_offset(1);
    audio_path_init(AUDIO_PATH_BTMIC);
    audio_path_start(AUDIO_PATH_BTMIC);
    bsp_change_volume(bsp_bt_get_hfp_vol(sys_cb.hfp_vol));
    dac_fade_in();
}

void sco_audio_exit(void)
{
    dac_fade_out();
    dac_aubuf_clr();
    audio_path_exit(AUDIO_PATH_BTMIC);
    bt_voice_exit();
#if BT_SCO_MAV_EN
    bt_sco_magic_exit();
#endif
    bt_sco_eq_drc_exit();
    dac_set_anl_offset(0);
    sco_clr_incall_flag(INCALL_FLAG_SCO);
    bsp_change_volume(sys_cb.vol);
}

void bsp_bt_call_enter(void)
{
    sco_set_incall_flag(INCALL_FLAG_CALL);
    if(sys_cb.incall_flag == INCALL_FLAG_FADE) {
        bsp_change_volume(bsp_bt_get_hfp_vol(sys_cb.hfp_vol));
        dac_fade_in();
    }
}

void bsp_bt_call_exit(void)
{
    printf("%s\n", __func__);
    bool vol_change = sco_clr_incall_flag(INCALL_FLAG_CALL);
    if(vol_change) {
        u32 tick = tick_get();
        while (!tick_check_expire(tick, 800)) {      //等待sco退出
            delay_5ms(2);
            if (!sys_cb.incall_flag) {
                break;
            }
        }
        bsp_change_volume(sys_cb.vol);
    }

    hfp_hf_call_notice(BT_NOTICE_ENDCALL);
}

#endif //FUNC_BT_EN
