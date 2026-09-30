#include "include.h"
#include "ab_common.h"

#if (USE_APP_TYPE == USE_AB_APP)

u32 timestamp_get(void)
{
    u32 timestamp = RTCCNT - (app_data.time_zone - 12)*3600;
    return timestamp;
}

void timestamp_data_save(timestamp_data_t *buf, u16 value)
{
    u32 rtccnt = timestamp_get();

    buf->timestamp = rtccnt;
    buf->value = value;
}

bool clock_in_time(tm_t *nowtime, uint8_t begin_hour, uint8_t begin_minute, uint8_t end_hour, uint8_t end_minute)
{
    bool res = false;
    uint16_t now = 0, begin = 0, end = 0;
    now   = (nowtime->hour) * 60 + nowtime->min;
    begin = begin_hour * 60 + begin_minute;
    end   = end_hour *60 + end_minute;

    if (begin != end) {
        if (begin > end) {
            res = (now >= begin && now < 1440) || (now < end);
        } else {
            res = (now >= begin && now < end);
        }
    } else if (begin == 0 && end == 0) {	//00:00~00:00
        res = true;
    } else {
        res = false;
    }
    return res;
}

bool clock_in_time_range(period_t *period)
{
//    printf("clock check: %d:%d - %d:%d\n", period->start_hour, period->start_minute, period->end_hour, period->end_minute);
    return clock_in_time(&compo_cb.tm, period->start_hour, period->start_minute, period->end_hour, period->end_minute);
}

void period_set(period_t *period, uint8_t begin_hour, uint8_t begin_minute, uint8_t end_hour, uint8_t end_minute)
{
    period->start_hour = begin_hour;
    period->start_minute = begin_minute;
    period->end_hour = end_hour;
    period->end_minute = end_minute;
}


u16 check_sum_get(u8 *buf, u16 len)
{
    u16 data_sum = 0;
    for (u16 i = 0; i < len; i++) {
        data_sum += buf[i];
    }
//    printf("cal data_sum[%x] len[%d]\n", data_sum, len);
    return data_sum;
}


///---------闹钟提醒,健康提醒---------
co_timer_t ab_remind_timer;

//1s闹钟检测回调函数
//AT(.text.lowpwr.sleep)
void ab_remind_check_1s_pro(co_timer_t *timer, void *param)
{
    static u8 rtc_cal_cnt_bkp;
    static u32 rtccnt_tmp;
    static u8 minute_bkp;
    static bool lowpwr_sta_bkp;
    bool lowpwr_sta = bsp_system_is_sleep()/* | sys_cb.idle_sta*/;
    tm_t tm_now;

//    printf("%s\n", __func__);
//    if (app_data.sector0.alarm_num) {
        if (!lowpwr_sta) {
            rtccnt_tmp = RTCCNT;
        } else {    //省电/休眠模式，RTC已休眠
            if (lowpwr_sta_bkp == false) {    //初次进入
                rtc_cal_cnt_bkp = sys_cb.rtc_cal_cnt;
            }
            if (rtc_cal_cnt_bkp != sys_cb.rtc_cal_cnt) {    //RTC已校准，同步校准
                rtc_cal_cnt_bkp = sys_cb.rtc_cal_cnt;
                rtccnt_tmp = RTCCNT;
                printf("RTC calibrated!\n");
            } else {
                rtccnt_tmp++;
            }
        }

        tm_now = time_to_tm(rtccnt_tmp);
//        printf("tm_now[%02d:%02d:%02d]\n", tm_now.hour, tm_now.min, tm_now.sec);
        if (minute_bkp != tm_now.min && tm_now.sec == 0) { //1min检测一次
//            printf("date_now[%d.%d.%d week%d]\n", tm_now.year, tm_now.mon, tm_now.day, tm_now.weekday);
            minute_bkp = tm_now.min;
            if (((app_data.sector0.alarm_num) && alarm_check(&tm_now)) || interval_remind_check(&tm_now)) {   //闹钟提醒 || 健康提醒
                sys_cb.remind_tag = true;
            }
        }
//    }

    lowpwr_sta_bkp = lowpwr_sta;
}

void app_ab_remind_init(void)
{
    co_timer_set(&ab_remind_timer, 1000, TIMER_REPEAT, LEVEL_LOW_PRI, ab_remind_check_1s_pro, NULL);
    co_timer_set_sleep(&ab_remind_timer, true);
}

#endif  //(USE_APP_TYPE == USE_AB_APP)
