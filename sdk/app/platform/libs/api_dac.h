#ifndef _API_DAC_H_
#define _API_DAC_H_

void dac_cb_init(u32 dac_cfg);
void dac_set_volume(u8 vol);
void dac_set_dvol(u16 vol);
void dac_fade_process(void);
void dac_aubuf_clr(void);
void dac_fade_out(void);
void dac_fade_in(void);
void dac_fade_wait(void);
void dac_analog_fade_in(void);
void dac_spr_set(uint spr);
void dac_obuf_init(void);
void dac_src1_init(void);
void dac_power_on(void);
void dac_restart(void);
void dac_power_off(void);
void dac_set_mono(void);
void dac_mono_init(bool dual_en, bool lr_sel);
void adpll_init(u8 out_spr);
bool adpll_spr_set(u8 out48k_flag);
void obuf_put_one_sample(u32 left, u32 right);
void obuf_put_samples(void *buf, uint len);
void dac_unmute_set_delay(u16 delay);
void dac_dnr_process(void);
u16 dac_pcm_pow_get(void);                      //20ms间隔自动计算一次, 可随时调用
void music_src_set_volume(u16 vol);
void aux2mic_set_gain(u8 gain);                 //0~24共25级可调,0会断开通道,(-6~63DB) (step: 3db)
void dac_set_balance(u16 l_vol, u16 r_vol);     //调左右平衡，参数输入范围：0~0x7fff
void dac_channel_configure(void);
void dac_channel_exchange(void);                //DAC左右声道交换
void dac_power_on_fast(void);                   //快速打开dac电源   //dac_power_on之后调用才有效
void dac_power_off_fast(void);                  //快速关闭dac电源   //dac_power_on之后调用才有效

void aubuf0_gpdma_init(u32 isr_en);
void aubuf0_gpdma_kick(void *ptr, u32 samples, u32 in_ch);
void aubuf0_gpdma_w4_done(void);
//DRC
void dac_drc_init(void *cfg);
void dac_drc_exit(void);
void drc_set_param(const u32 *tbl);

//EQ
struct eq_coef_tbl_t {
    const int * coef_0;                         //tbl_alpha
    const int * coef_1;                         //tbl_cos_w0
};

bool music_set_eq_by_res(u32 addr, u32 len);
void music_set_eq_by_num(u8 num);
void music_eq_off(void);
bool music_set_eq(u8 band_cnt, const u32 *eq_param);
bool music_set_eq_is_done(void);    //判断上一次设置EQ是否完成，1：已完成
void music_drc_set_param(u32 band_cnt, const u32 *tbl);
void music_set_drc(u8 band_cnt, const u32 *drc_param);
bool music_set_drc_by_res(u32 addr, u32 len);
void music_set_drc_by_online(u8 band_cnt, const u32 *drc_param);
void music_drc_off(void);

bool mic_set_eq(u8 band_cnt, const u32 *eq_param);
bool mic_set_eq_by_res(u32 addr, u32 len);
bool mic_set_eq_is_done(void);      //判断上一次设置EQ是否完成，1：已完成
void mic_eq_off(void);
void mic_drc_set_param(u32 band_cnt, const u32 *tbl);
void mic_set_drc(u8 band_cnt, const u32 *drc_param);
bool mic_set_drc_by_res(u32 addr, u32 len);
void mic_set_drc_by_online(u8 band_cnt, const u32 *drc_param);
void mic_drc_off(void);

void bass_treble_coef_cal(void *eq_coef, int gain, int mode);   //gain:-12dB~12dB, mode:0(bass), 1(treble)
void eq_coef_cal(void *eq_coef, int gain);           //index:0~7（8条EQ）, gain:-12dB~12dB
void analog_mic2pa_start(u8 channel, u8 mic2lpf_en);
#endif
