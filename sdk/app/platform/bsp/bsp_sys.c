#include "include.h"

xcfg_cb_t xcfg_cb;
sys_cb_t sys_cb AT(.buf.bsp.sys_cb);
volatile int micl2gnd_flag;
volatile u32 ticks_50ms;

uint8_t cfg_spiflash_speed_up_en = SPIFLASH_SPEED_UP_EN;        //SPI FLASH提速。部份FLASH不支持提速

extern u32 __comm_start, __comm_end, __comm_size, __sram_size;
extern u32 __bss_start, __bss_end, __bss_size;

void sd_detect(void);
void tbox_uart_isr(void);
#if USER_IO_QEDC_EN
void bsp_qdec_io_process(void);
#endif
static u8 heap_func[HEAP_FUNC_SIZE] AT(.heap.func);

#if PWRKEY_2_HW_PWRON
//软开机模拟硬开关，松开PWRKEY就关机。
AT(.com_text.detect)
void pwrkey_2_hw_pwroff_detect(void)
{
    static int off_cnt = 0;
    if (!PWRKEY_2_HW_PWRON) {
        return;
    }

    if (IS_PWRKEY_PRESS()) {
        off_cnt = 0;
    } else {
        if (off_cnt < 10) {
            off_cnt++;
        } else if (off_cnt == 10) {
            //pwrkey已松开，需要关机
            off_cnt = 20;
            sys_cb.pwrdwn_hw_flag = 1;
            sys_cb.poweron_flag = 0;
        }
    }
}
#endif // PWRKEY_2_HW_PWRON

//timer tick interrupt(1ms)
AT(.com_text.timer)
void usr_tmr1ms_isr(void)
{
#if LED_DISP_EN
    port_2led_scan();
#endif // LED_DISP_EN

    bsp_saradc_tmr1ms_process();
#if USER_IO_QEDC_EN
    bsp_qdec_io_process();
#endif
    plugin_tmr1ms_isr();
}

//timer tick interrupt(5ms)
AT(.com_text.timer)
void usr_tmr5ms_isr(void)
{
    tmr5ms_cnt++;
    //5ms timer process
    dac_fade_process();
    bsp_key_scan();
#if PWRKEY_2_HW_PWRON
    pwrkey_2_hw_pwroff_detect();
#endif

    plugin_tmr5ms_isr();

    //20ms timer process
    if ((tmr5ms_cnt % 4) == 0) {
#if DAC_DNR_EN
        dac_dnr_process();
#endif // DAC_DNR_EN
    }

    //50ms timer process
    if ((tmr5ms_cnt % 10) == 0) {
        co_timer_pro(2);
        ticks_50ms++;
#if LED_DISP_EN
        led_scan();
#endif
    }

    //100ms timer process
    if ((tmr5ms_cnt % 20) == 0) {
        lowpwr_tout_ticks();
        if (sys_cb.lpwr_cnt > 0) {
            sys_cb.lpwr_cnt++;
        }
    }

    //500ms timer process
    if ((tmr5ms_cnt % 100) == 0) {
        msg_enqueue(MSG_SYS_500MS);
        sys_cb.cm_times++;
    }

    //1s timer process
    if ((tmr5ms_cnt % 200) == 0) {
        msg_enqueue(MSG_SYS_1S);
        tmr5ms_cnt = 0;
        sys_cb.lpwr_warning_cnt++;
    }
}

AT(.com_text.bsp.sys)
void bsp_loudspeaker_mute(void)
{
    LOUDSPEAKER_MUTE();
    sys_cb.loudspeaker_mute = 1;
}

AT(.com_text.bsp.sys)
void bsp_loudspeaker_unmute(void)
{
    sys_cb.loudspeaker_mute = 0;
    LOUDSPEAKER_UNMUTE();
}

//手动控制mute才需要调用(其它功放MUTE控制在淡入淡出流程里)
AT(.text.bsp.sys)
void bsp_sys_mute(void)
{
    if (!sys_cb.mute) {
        sys_cb.mute = 1;
        dac_fade_out();
        bsp_loudspeaker_mute();
#if DAC_DNR_EN
        dac_dnr_set_sta(0);
#endif
    }
}

AT(.text.bsp.sys)
void bsp_sys_unmute(void)
{
    if (sys_cb.mute) {
        sys_cb.mute = 0;
        bsp_loudspeaker_unmute();
        dac_fade_in();
#if DAC_DNR_EN
        dac_dnr_set_sta(sys_cb.dnr_sta);
#endif
    }
}

AT(.text.bsp.sys)
void bsp_clr_mute_sta(void)
{
    if (sys_cb.mute) {
        sys_cb.mute = 0;
#if DAC_DNR_EN
        dac_dnr_set_sta(sys_cb.dnr_sta);
#endif
    }
}

AT(.com_text.bsp.sys)
bool bsp_get_mute_sta(void)
{
    if (get_mp3_res_sta()) {
        return 0;
    }

    return sys_cb.mute;
}

//此接口用于更换不同规格晶振后出现的休眠蓝牙掉线问题，原因是驱动电流太小导致晶振稳定时间变长导致
//解决办法是重定义以下接口以增加晶振的驱动电流，达到快速稳定的目的
//50uA/step, 非线性, 档位越大, 逐渐变为20+uA/step, 默认是2, 即100ua
//void xosc_driver_init(void)
//{
//     DI_XOSC_DRV(2);
//}

//是否使能船运模式
AT(.text.bsp.sys)
void bsp_set_shipping_mode(bool en)
{
    sys_cb.flag_shipping_mode = en;
}

////PWRKEY 引脚通过开关80K上拉/10K下拉, 来实现输出高低电平, 注意高电平为1.8V
//AT(.com_text.bsp.sys)
//void powerkey_out_set(bool high)  //里面调用到的函数都在公共区.
//{
//    if (high) {
//        RTCCON1 &= ~(BIT(1)| BIT(2) | BIT(3)) ;  //bit1: 10K PD DISABLE  //bit2,bit3 = 00, PU IS 80K
//        RTCCON1 |= BIT(4) ;                      //PU ENABLE,
//    } else {
//        RTCCON1 &= ~BIT(4) ;      //PU DISABLE
//        RTCCON1 |= BIT(1) ;       //10K PD ENABLE
//        if (!(RTCCON11 & BIT(4))){ //PD enable protect bit.
//            RTCCON11 |= BIT(4);
//        }
//    }
//}


AT(.text.bsp.sys.init)
bool rtc_init(void)
{
    u32 temp;
    sys_cb.rtc_first_pwron = 0;
    printf("RTCCON0: %x, RTCCNT: %x\n", RTCCON0, RTCCNT);

    temp = RTCCON0;
    temp |= BIT(9) | BIT(8);                        //rtc clk sel x26m div
    temp &= ~BIT(6);                                //enable clk32k_rtc
    temp &= ~BIT(2);                                //disable osc_32k out
    RTCCON0 = temp;
    RTCCON2 = 16249;                                //26m / 16 / 100 - 1
    if (temp & BIT(7)) {
        temp &= ~BIT(7);                            //clear first poweron flag
        RTCCON0 = temp;
        sys_cb.rtc_first_pwron = 1;
        rtc_clock_init();
        printf("rtc 1st pwrup\n");
        return false;
    }

    temp = bsp_rtc_recode_get();
    if (temp) {
        RTCCNT = temp;
        printf("rtc wdt or 10s wk_rst,load ram cache rtc.[rtccnt:%d]\n",temp);
    }

    return true;
}

//UART0打印信息输出GPIO选择，UART0默认G1(PA7)
void uart0_mapping_sel(void)
{
    //等待uart0发送完成
    if(UART0CON & BIT(0)) {
        while (!(UART0CON & BIT(8)));
    }
    GPIOBPU  &= ~(BIT(2) | BIT(3) | BIT(4));
    FUNCMCON0 = (0xf << 12) | (0xf << 8);           //clear uart0 mapping

#if (UART0_PRINTF_SEL == PRINTF_PB3)
    GPIOBDE  |= BIT(3);
    GPIOBPU  |= BIT(3);
    GPIOBDIR |= BIT(3);
    GPIOBFEN |= BIT(3);
    FUNCMCON0 = URX0MAP_TX | UTX0MAP_PB3;           //RX0 Map To TX0, TX0 Map to G1
#elif (UART0_PRINTF_SEL == PRINTF_PA1)
    GPIOBDE  |= BIT(1);
    GPIOAPU  |= BIT(1);
    GPIOADIR |= BIT(1);
    GPIOAFEN |= BIT(1);
    GPIOADRV |= BIT(1);
    FUNCMCON0 = URX0MAP_TX | UTX0MAP_PA1;           //RX0 Map To TX0, TX0 Map to G2
#elif (UART0_PRINTF_SEL == PRINTF_PA3)
    GPIOBDE  |= BIT(3);
    GPIOAPU  |= BIT(3);
    GPIOADIR |= BIT(3);
    GPIOAFEN |= BIT(3);
    GPIOADRV |= BIT(3);
    FUNCMCON0 = URX0MAP_TX | UTX0MAP_PA3;           //RX0 Map To TX0, TX0 Map to G3
#elif (UART0_PRINTF_SEL == PRINTF_PE3)
    GPIOEDE  |= BIT(3);
    GPIOEPU  |= BIT(3);
    GPIOEDIR |= BIT(3);
    GPIOEFEN |= BIT(3);
    FUNCMCON0 = URX0MAP_TX | UTX0MAP_PE3;           //RX0 Map To TX0, TX0 Map to G4
#elif (UART0_PRINTF_SEL == PRINTF_PE5)
    GPIOEDE  |= BIT(5);
    GPIOEPU  |= BIT(5);
    GPIOEDIR |= BIT(5);
    GPIOEFEN |= BIT(5);
    FUNCMCON0 = URX0MAP_TX | UTX0MAP_PE5;           //RX0 Map To TX0, TX0 Map to G5
#elif (UART0_PRINTF_SEL == PRINTF_PE7)
    GPIOEDE  |= BIT(7);
    GPIOEPU  |= BIT(7);
    GPIOEDIR |= BIT(7);
    GPIOEFEN |= BIT(7);
    FUNCMCON0 = URX0MAP_TX | UTX0MAP_PE7;           //RX0 Map To TX0, TX0 Map to G6
#elif (UART0_PRINTF_SEL == PRINTF_PF5)
    GPIOFDE  |= BIT(5);
    GPIOFPU  |= BIT(5);
    GPIOFDIR |= BIT(5);
    GPIOFFEN |= BIT(5);
    FUNCMCON0 = URX0MAP_TX | UTX0MAP_PF5;           //RX0 Map To TX0, TX0 Map to G7
#elif (UART0_PRINTF_SEL == PRINTF_VUSB)
    FUNCMCON0 = URX0MAP_TX | UTX0MAP_VUSB;          //RX0 Map To TX0, TX0 Map to G8
#endif
}


AT(.rodata.vol)
const u8 maxvol_tbl[2] = {16, 32};

//开user timer前初始化的内容
AT(.text.bsp.sys.init)
static void bsp_var_init(void)
{
    memset(&sys_cb, 0, sizeof(sys_cb));
    func_heap_init(heap_func, HEAP_FUNC_SIZE);

    sys_cb.loudspeaker_mute = 1;
    sys_cb.ms_ticks = tick_get();
    xcfg_cb.vol_max = maxvol_tbl[xcfg_cb.vol_max];
    sys_cb.hfp2sys_mul = (xcfg_cb.vol_max + 2) / 16;
    if (SYS_INIT_VOLUME > xcfg_cb.vol_max) {
        SYS_INIT_VOLUME = xcfg_cb.vol_max;
    }
    if (WARNING_VOLUME > xcfg_cb.vol_max) {
        WARNING_VOLUME = xcfg_cb.vol_max;
    }

#if (WORK_MODE == MODE_BQB_RF)
    xcfg_cb.sys_sleep_time =  0;
#endif

    sys_cb.sleep_time = -1L;
    sys_cb.pwroff_time = -1L;
    sys_cb.guioff_delay = GUI_OFF_DELAY_TIME;
    if (xcfg_cb.sys_sleep_time != 0) {
        sys_cb.sleep_time = (u32)xcfg_cb.sys_sleep_time * 10;   //100ms为单位
    }
//    if (xcfg_cb.sys_off_time != 0) {
//        sys_cb.pwroff_time = (u32)xcfg_cb.sys_off_time * 10;    //100ms为单位
//    }

    sys_cb.sleep_delay = -1L;
    sys_cb.pwroff_delay = -1L;
    sys_cb.sleep_en = 0;
    sys_cb.lpwr_warning_times = LPWR_WARING_TIMES;

    if ((!xcfg_cb.ft_osc_cap_en) || (xcfg_cb.osci_cap == 0) || (xcfg_cb.osco_cap == 0) ||//没有过产测时，使用自定义OSC电容
        (xcfg_cb.osci_cap != xcfg_cb.osco_cap) || (xcfg_cb.osci_cap > 63) || (xcfg_cb.osco_cap > 63)) {     //产测值非法继续使用默认值
        xcfg_cb.osci_cap = xcfg_cb.uosci_cap;
        xcfg_cb.osco_cap = xcfg_cb.uosco_cap;
    }

    port_var_init();
    key_var_init();
    plugin_var_init();
    msg_queue_init();
    saradc_var_init();
    sdadc_var_init();

    dac_cb_init((DAC_CH_SEL & 0x0f) | ((u8)DAC_LDOH_SEL << 4) | (0x100 * DAC_FAST_SETUP_EN) | (0x200 * DACVDD_BYPASS_EN));
}

//获取系统控制位
u8 bsp_sys_get_ctlbit(uint n)
{
    if (n >= SYS_CTL_TOTAL_BITS) {
        halt(HALT_BSP_SYS_CTLBITS);
    }
    int by = n / 8;
    int bi = n % 8;
    return ((sys_cb.ctl_bits[by] >> bi) & 1);
}

//设置系统控制位
void bsp_sys_set_ctlbit(uint n, u8 v)
{
    if (n >= SYS_CTL_TOTAL_BITS) {
        halt(HALT_BSP_SYS_CTLBITS);
    }
    int by = n / 8;
    int bi = n % 8;
    sys_cb.ctl_bits[by] = (sys_cb.ctl_bits[by] & ~BIT(bi)) | (v << bi);
}

//反转系统控制位
void bsp_sys_reverse_ctlbit(uint n)
{
    if (n >= SYS_CTL_TOTAL_BITS) {
        halt(HALT_BSP_SYS_CTLBITS);
    }
    int by = n / 8;
    int bi = n % 8;
    sys_cb.ctl_bits[by] ^= BIT(bi);
}

AT(.text.bsp.sys.init)
static void bsp_io_init(void)
{
    GPIOADE = BIT(7); //UART
    GPIOBDE = 0;
    GPIOEDE = 0;
    GPIOFDE = 0;
    GPIOGDE = 0x3F; //MCP FLASH

    uart0_mapping_sel();        //调试UART IO选择或关闭

    LOUDSPEAKER_MUTE_INIT();
    AMPLIFIER_SEL_INIT();

}

void bsp_get_xosc_xcfg(u8 *osci_cap, u8 *osco_cap, u8 *both_cap)
{
    *osci_cap = xcfg_cb.osci_cap;
    *osco_cap = xcfg_cb.osco_cap;
    *both_cap = xcfg_cb.osc_both_cap;
}

AT(.text.bsp.sys.init)
void bsp_update_init(void)
{
    /// config
    if (!xcfg_init(&xcfg_cb, sizeof(xcfg_cb))) {           //获取配置参数
        printf("xcfg init error\n");
    }

    printf("TBOX OTA Update Finish!\n");
}


/*
AT(.com_rodata.isr)
const char str_t3[] = "T3 ";

AT(.com_text.isr) FIQ
void timer3_isr(void)
{
    if (TMR3CON & BIT(16)) {
        TMR3CPND = BIT(16);              //Clear Pending
    }
    printk(str_t3);
}

void timer3_init(void)
{
	TMR3CON =  BIT(7);                  //Timer overflow interrupt enable
	TMR3CNT = 0;
	TMR3PR  = 1000000 / 2 - 1;          //500ms, select xosc26_div 1M clk
	TMR3CON |= BIT(2) | BIT(0);         //Timer works in Counter Mode
    sys_irq_init(IRQ_TMR3_VECTOR, 1, timer3_isr);
}
*/

#if PD_CLOCK_EN
void rtc_printf(void)
{
    tm_t rtc_tm = time_to_tm(RTCCNT);           	//更新时间结构体
    printf("time:  %d.%02d.%02d   %02d:%02d:%02d\n", (rtc_tm.year+0), rtc_tm.mon, rtc_tm.day,rtc_tm.hour, rtc_tm.min, rtc_tm.sec);
}

void rtc_pwd_calibration(void)
{
    param_init(sys_cb.rtc_first_pwron);

    u32 rtccon9 = RTCCON9;
    if((rtccon9 & 1) == 1){                               //1000s起来一次校准rc rtc
        RTCCON9 = 0xfff;                                                    //Clr pending
        if (cm_read8(PARAM_RTC_CAL_VALID) == 1) {
            sniff_rc_init();
            rtc_calibration_read(PARAM_RTC_CAL_ADDR);
            rtc_sleep_process();
            rtc_calibration_write(PARAM_RTC_CAL_ADDR);
            cm_write8(PARAM_RTC_CAL_VALID, 1);
            cm_sync();
            rtc_printf();
        }
        sfunc_pwrdown(1);
        return;
    }
    //RTCCON9 = 0xfff;                                                    //Clr pending
}
#endif

void print_comm_info(void)
{
    if (RTCCON9 & 1) {
        return;
    }
    printf("-------------------sram info----------------------\n");
    printf("sram total = 0x%X, used = 0x%X, remain = 0x%X\n", (u32)&__sram_size, (u32)&__comm_size+(u32)&__bss_size, (u32)&__sram_size - (u32)&__comm_size-(u32)&__bss_size);
    printf("comm: 0x%X ~ 0x%X  size: 0x%X\n", (u32)&__comm_start, (u32)&__comm_end, (u32)&__comm_size);
    printf("bss : 0x%X ~ 0x%X  size: 0x%X\n", (u32)&__bss_start, (u32)&__bss_end, (u32)&__bss_size);
    printf("--------------------------------------------------\n");
}

AT(.text.bsp.sys.init)
void bsp_sys_init(void)
{
    /// config
    if (!xcfg_init(&xcfg_cb, sizeof(xcfg_cb))) {           //获取配置参数
        printf("xcfg init error\n");
    }
    print_comm_info();

    // io init
    bsp_io_init();

    // var init
    bsp_var_init();

#if USE_APP_TYPE
    app_platform_init();
#endif

#if PD_CLOCK_EN
    rtc_pwd_calibration();
#endif

    // power init
    pmu_init(BUCK_MODE_EN*xcfg_cb.buck_mode_en);

    // clock init
    adpll_init(DAC_OUT_SPR);
    sys_clk_set(SYS_CLK_SEL);

    // peripheral init
    rtc_init();
    param_init(sys_cb.rtc_first_pwron);

    //晶振配置
    xosc_init();

    plugin_init();

    if (POWKEY_10S_RESET) {
        RTCCON10 = BIT(10);                     //clear 10s pending
        RTCCON12 &= ~0x0f;                      //10S Reset Enable
    } else {
        RTCCON12 = (RTCCON12 & ~0xf) | 0x0a;    //10S Reset Disable
    }

#if CHARGE_EN
    if (xcfg_cb.charge_en) {
        bsp_charge_init();
    }
#endif // CHARGE_EN

    key_init();

    /// enable user timer for display & dac
    sys_set_tmr_enable(1, 1);

#if BT_STACK_EN
    bt_init();
#if BT_BACKSTAGE_EN
    func_bt_init();
#endif
#endif

    dac_init();

    bsp_change_volume(sys_cb.vol);

#if WARNING_POWER_ON
    bsp_bt_mp3_res_play(RES_BUF_POWERON_MP3, RES_LEN_POWERON_MP3);
#endif // WARNING_POWER_ON

#if BT_BACKSTAGE_MUSIC_EN
    bt_audio_enable();
#if DAC_DNR_EN
    dac_dnr_set_sta(1);
    sys_cb.dnr_sta = 1;
#endif
#endif
    func_cb.sta = FUNC_CLOCK;

#if EQ_DBG_IN_UART || EQ_DBG_IN_SPP
    eq_dbg_init();
#endif // EQ_DBG_IN_UART

#if BT_SCO_APP_DBG_EN
    sco_audio_init();   //先初始化一遍通话参数
    sco_audio_exit();
#endif

#if GUI_EN
    gui_init();
#endif
    lang_select(LANG_ZH);

    mic_bias_trim_w4_done();
    bsp_i2c_init();
    bsp_sensor_pe2_pwr_pg_on();       //需放在IIC初始化之后，未使用外设时注意关闭
    bsp_sensor_step_init();           //步数传感器初始化
//    bsp_sensor_hr_init(1);

    bsp_vbat_percent_init();          //放最后电压稍微稳定点

    //bsp_internal_sensor_init();
}

