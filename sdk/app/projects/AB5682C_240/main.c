#include "include.h"
#include "port_pt.h"

//320x385 60Hz 数据量为14.784MByte
const u8 tbl_despi_clk1[] = {
    [SYS_88M] = 1,          //44M
    [SYS_132M] = 3,         //33M
    [SYS_144M] = 3,         //36M
    [SYS_176M] = 4,         //35M
    [SYS_192M] = 4,         //38M
};
const u8 tbl_despi_clk2[] = {
    [SYS_88M] = 2,          //29.3M
    [SYS_132M] = 4,         //26.4M
    [SYS_144M] = 4,         //28.8M
    [SYS_176M] = 5,         //29.3M
    [SYS_192M] = 6,         //27.4M
};

//设置DESPI CLK接口
void sys_set_despi_baud_hook(u32 sys_clk)
{
    sys_cb.despi_baud1 = tbl_despi_clk1[sys_clk];
    sys_cb.despi_baud2 = tbl_despi_clk2[sys_clk];
    sys_cb.despi_baud = sys_cb.te_mode ? sys_cb.despi_baud1 : sys_cb.despi_baud2;
    DESPIBAUD = sys_cb.despi_baud;
}

const uint8_t *bt_rf_get_inq_param(void)
{
    return NULL;
}

u8 get_chip_package(void)
{
    return 0;
}

const uint8_t *bt_rf_get_param(void)
{
    return (const uint8_t *)&xcfg_cb.rf_pa_gain;
}

#if	DONGLE_AUTH_EN
bool check_uid_entryption(void);

//算法公司保护算法需要将这部分密钥更新后放在库里
const u8 tbl_secret_key[16] = {0xA8, 0xE7, 0xB7, 0x74, 0xD1, 0x04, 0x97, 0x3E, 0x8E, 0xB4, 0x7E, 0x4A, 0x36, 0x99, 0xF2, 0xD7};
const u8* get_alg_tbl(void)
{
    return tbl_secret_key;
}

const u8* get_soft_key(void)
{
    return xcfg_cb.soft_key;
}
#endif














//---------------------------------------------------------------------
//主循环骨架(Step 2) + 上云状态机(Step 3): 收发 + tick 定时 + 心跳
//---------------------------------------------------------------------
//
//骨架本身是 Step 2 立的: 之前的 uart1_at_test()/uart1_link_test() 是"发一条 -> 等 N 毫秒 ->
//下一条"的直线结构, 表达不了状态机要的东西 —— "等某个条件成立"(而不是等固定时间)、
//超时重试、中途被别的事件改状态。所以先把壳立起来, 状态机是往这个 while(1) 里加任务,
//不是另起炉灶。
//
//现在这个壳里挂的任务只有一个: mqtt_task(), 也就是 Step 3 写的上云状态机
//(等就绪 -> 等SIM -> 等注网 -> 等PDP -> 连MQTT -> 复核), 实现在 port/mqtt_client.c。
//发指令、超时、重试全在它自己肚子里, 它自己比 tick —— 循环这边只要每轮叫它一次就行。
//
//时基为什么从 delay_ms() 换成 co_tick_get():
//    delay_ms() 每一步都有自己的误差, 在"发一条等一次"的结构里会被一路累加; 更要命的是
//    它和"这一步打印了多少"耦合 —— 日志打得越多时序越乱, 而排查问题的时候恰恰打印最多。
//    co_tick_get() 是硬件计数器(api_co_time.h 注明单位 ms, 用蓝牙时钟源), "过了多久"
//    跟这一轮打印了多少、处理花了多久都没关系。
//    delay_ms() 仍然留着, 但只用来"别让循环空转", 不参与任何"到点了没"的判断 ——
//    这样它偏多少, 影响的只是"检查的密度", 不会让事件的时刻跟着偏。
//
//注意别跟 clib.h 的 tick_get()/tick_check_expire() 搞混, 那是另一套, 单位不明
//(bsp_bt_ring.c 里 3500 标着"2.5S", 对不上), 实现在预编译库里也没法查, 所以不用它。
//co_tick_get() 在 api_co_time.h 里写了两遍"ms 单位时间", 用这个; 符号确认在 libplatform.a 里。
//但它是蓝牙时钟（28 位、312.5us 一跳），毫秒数在 83886080（约 23.3h）就回绕，不是 u32 的 49.7 天。
//所以这里和 port/ 下都改用 port_pt.c 的 pt_ms()，把它接成单调的毫秒数。

#if UART1_EN

#define APP_HB_MS           10000   //心跳周期(ms)。板子还活着的标记, 也是下面那个时基实验的取样点
#define APP_LOOP_MS         UART1_AT_POLL_MS    //循环步进(ms), 只用来限制空转

//主循环。死循环, 不返回。
static void app_loop(void)
{
    u32 tick_now;                   //当前 tick(ms)
    u32 hb_last;                    //上一次心跳的时刻
    u32 dly_ms = 0;                 //delay_ms 自累加值 = 调用次数 * APP_LOOP_MS
#if !SPI_PROTO_MODE
    const u8 *frm_buf;              //spi_slave_frame_take() 给的帧缓冲指针(**不拷贝**, 拿到就用)
    u16       frm_len;              //这一帧的长度; 0 = 这一轮没有新帧
    u32       frm_seq;              //这是从机收到的第几帧(和板上 [SLAVE] 的 tot= 同一个数)
#endif

    //tick 起点。如果只看到这一行、后面的 [HB] 再也不来, 说明 tick 根本没在动
    //(那是 bsp_sys.c 里 sys_set_tmr_enable(1, 1) 那条路的事, 不是这里逻辑的问题)。
    tick_now = pt_ms();
    hb_last  = tick_now;
    printf("[HB] tick start=%d\r\n", (int)tick_now);

    while (1) {
        WDT_CLR();

        //1) 收。模块回什么就转发什么, 同时喂给解析层, 打成 [RX]/[LINE] 那些行;
        //   解析出来的行再转给状态机判读。
        pt_poll();

        //2) SPI 从机走一步。和上面那句是**同一个模式** —— 中断只收发字节, 主循环再处理:
        //   mode0: 中断把字节塞进环, 这里搬空、切帧、帧尾对齐回包。
        //   mode1: 中断收字节。BLK_DN 在 CS 快路里装回复；其余命令在这里校验并执行。
        //
        //**这一步不能省, 也不能挪到"几十毫秒才轮一次"的地方**(port_spi_slave.h 讲这件事):
        //它的调用间隔就是分帧的精度 —— 帧结束到下一次 drain 之间收到的字节会被算进这一帧。
        //
        //**为什么从机现在和 MQTT 在同一个循环里能共存**: 从机走的是中断(SPI_SLAVE_IRQ_EN=1),
        //不需要 CPU 一直盯着 SPIPND。轮询版做不到 —— uart1_rx_pump() 转发一条 30 字节回话
        //约 12ms, 100kHz 下就是 150 个字节的时间, 那不是"偶尔丢一个", 是必然丢。
        spi_slave_drain();

        //3) SPI 的日志。**和上一句配对**(落了不至于出错, 只是串口上看不到 SPI 在不在收)。
        //   它"有新帧才打一行", 所以主机安静的时候一个字符都不占串口 —— 详见 port_spi_slave.c。
        spi_slave_log();

        //4) 把这一轮收到的最新一帧交给上云。**这一步只更新待发内容, 不在这里发** ——
        //   "发"是下一步 mqtt_task() 的事, 那边看见有新帧就立刻发(只受 MQTT_PUB_MIN_MS 限速)。
        //   所以帧一到手, 最多再等一轮循环(约 11ms)就出去了。
        //   **没有新帧的时候那边一条都不发**(周期心跳已经去掉, 只剩"刚连上"那一条),
        //   所以这里更不该自己攒定时器。**节奏全留在 mqtt_client.c 顶上那几个宏里。**
        //
        //**这一句就是"SPI 收到的数据要上云"这件事的全部接线**, 两边各自只管自己的事:
        //从机不知道 MQTT 的存在(它只往外递"最新一帧"), 上云也不知道 SPI 的存在(它只收
        //一串字节)。以后要换传输方式(比如改成 HTTP), 换的是这一步, 两头都不用动。
        //
        //**"最新值"而不是队列, 这是物理限制下的必然**: 主机连着发的时候一轮循环就可能来一帧,
        //但 MQTT 那边有 MQTT_PUB_MIN_MS 挡着, 两次发布之间来的帧只有最后一帧上得去 ——
        //SPI 100kHz 是 12500 B/s, 而 MQTT 最快也就每秒 3 条多(两三百 B/s), 差着五十倍上下。
        //被覆盖掉的
        //帧就是没了 —— 判据是 payload 里的 f=: 它和板上 [SLAVE] 的 tot= 是同一个数(从机收到
        //的第几帧), 所以 PC 上看到的 f= 直接和板子日志对得上。**别拿 n= 当帧数**, 那个是
        //"发了几条 MQTT"; f= 涨得比 n= 快, 快出来的部分就是被覆盖掉的。
        //
        //顺序不能反: 帧是上面 spi_slave_drain() 切出来的, 先 drain 再 take。
#if !SPI_PROTO_MODE
        frm_len = spi_slave_frame_take(&frm_buf, &frm_seq);
        if (frm_len) {
            mqtt_pub_frame(frm_buf, frm_len, frm_seq);
        }
#endif

        //5) 状态机走一步。发指令、超时、重试都在它自己肚子里, 它自己比 tick。
        pt_poll();

        tick_now = pt_ms();

        //6) 心跳。三个数一起打是为了实测两件事:
        //     t    = pt_ms() 的计数（co_tick_get 接成的单调毫秒数）
        //     dly  = delay_ms 认为过了多久
        //     diff = t - dly
        //   看串口助手的时间戳: 两条 [HB] 之间是不是 APP_HB_MS —— 是的话 tick 就是毫秒单位。
        //   看 diff: 它随时间线性涨多少, 就是 delay_ms(APP_LOOP_MS) 每轮误差的累加
        //   (diff 里还含每轮 uart1_rx_pump() 的耗时, 但那是个常数级的量、不随时间增长,
        //    跟线性增长的那部分一眼能分开)。
        //用无符号减法判断, 不写 tick_now >= hb_last + APP_HB_MS: tick 是 u32 毫秒,
        //约 49.7 天回绕一次, 减法在回绕处自然也对, 加法会溢出。
        if ((u32)(tick_now - hb_last) >= APP_HB_MS) {
            //+= 而不是 =tick_now: 按整周期推进, 心跳时刻才不会随循环快慢一路往后漂。
            //(用 =tick_now 的话每个周期都多吃一个循环耗时, 攒起来看着就像 tick 走慢了,
            // 正好把要测的东西搞糊。)万一哪次循环卡了超过一个周期, hb_last 会落后,
            // 下一圈连打两三次补上 —— 少见, 但一眼能认出来。
            hb_last += APP_HB_MS;
            //**用 APP_LOG_ERR: 任何级别都打**。心跳是级别 0 唯一保留的"正常"行 ——
            //它回答的是"板子还活着吗", 有它才能把"活着但没数据"和"已经死了"分开。
            //代价: 一行 30 来个字符 ≈ 2.6ms, 每 10 秒一次, 占用率约万分之三, 可以忽略。
            APP_LOG_ERR("[HB] t=%d dly=%d diff=%d\r\n", (int)tick_now, (int)dly_ms,
                        (int)(tick_now - dly_ms));
        }

        //7) 别空转
        //**这一句现在是 SPI 这一侧最需要盯的一处**: drain 的间隔 = 上面那 10ms + 这一轮其余
        //所有任务的耗时(转发一条 30 字节回话约 12ms), 一轮可能到 20ms 以上。100kHz 下 20ms
        //是 250 字节, 512 的环还有余量; **1MHz 下要 2500 字节, 环直接爆**。
        //判据是 [SLAVE] 那行的 drop= —— 非 0 就按 port_spi_slave.c 顶上那个式子重算环大小。
        //正式协议的组帧在 spi_slave_drain() 里。把这 10ms 拆成 1ms, 主循环在睡觉时
        //也能在大约 1ms 内把回复装进发送缓冲并拉高 PHY_INT。uart1_rx_pump() 那一段
        //仍然会挡住, 主机要等 PHY_INT, 不能假定 CS 上升后 1ms 回复一定已经准备好。
#if SPI_PROTO_MODE
        {
            u32 slice;

            for (slice = 0; slice < APP_LOOP_MS; slice++) {
                delay_ms(1);
                spi_slave_drain();
            }
        }
#else
        delay_ms(APP_LOOP_MS);
#endif
        dly_ms += APP_LOOP_MS;
    }
}

#endif  //UART1_EN

//正常启动Main函数
int main(void)
{
    u32 rst_reason, rtccon10;

    rst_reason = LVDCON;
    rtccon10 = RTCCON10;
    printf("nihao");
    printf("Hello AB5680: %08x\n", rst_reason);
    if (rst_reason & BIT(24)) {
        printf("SW reset\n");
        bsp_rtc_recode_set(1);
    } else if (rst_reason & BIT(19)) {
        if (rtccon10 & BIT(10)) {
            printf("WKO10S reset\n");
        } else {
            printf("RTC_WDT reset\n");
        }
    } else if (rst_reason & BIT(18)) {
        printf("WKUP reset\n");
        bsp_rtc_recode_set(1);
    } else if (rst_reason & BIT(17)) {
        printf("VUSB reset\n");
        bsp_rtc_recode_set(1);
    } else if (rst_reason & BIT(16)) {
        printf("WDT reset\n");
        bsp_rtc_recode_set(1);
    }

    bsp_sys_init();
#if !GUI_EN
    /* JS01：PA6 网络名 4G_PWREN，接到 4G 电源 SY8113 的 EN。
       gui_init/tft_init 以前把这脚当 TE 开上拉，模组才有电。
       不走 tft_init 时改成推挽拉高，否则 AT 没有 OK。 */
    GPIOAFEN &= ~BIT(6);
    GPIOADE  |= BIT(6);
    GPIOASET  = BIT(6);
    GPIOADIR &= ~BIT(6);
#endif
#if	DONGLE_AUTH_EN
    if (check_uid_entryption() == false) {
        printf("Dongle authorization verification failed!\n");
    } else {
        printf("Dongle authorization verification successful!\n");
    }
#endif

    //SPI1(SCK=PF3, DO=PF1, DI=PF2, CS=PE3)。两块一样的板子烧同一份代码,
    //靠 config.h 的 SPI_DEMO_ROLE 决定这块板当主机还是从机:
    //    主机: 出时钟和片选, 每隔 SPI_MASTER_FRAME_MS 发 spi_tx_cmd[] 那 4 个字节
    //    从机: 等主机给时钟, 每一帧回 A1 B2 C3 D4(帧长由主机定, 见 port_spi_slave.h)
    //
    //**这一段现在管的是"独立联调"这一种跑法, 由 SPI_DEMO_EN 决定**:
    //    SPI_DEMO_EN = 1: 从这里进 spi_master_test()/spi_slave_test(), 两个都是死循环。
    //        注意它**排在 UART1 前面** —— 所以这时只有 SPI 会跑, 上云根本走不到。
    //        (WS2812 排在 UART1 后面, 所以那边是 UART1 赢, 一样的道理。)
    //    SPI_DEMO_EN = 0: 这一段整段不编进去, 直接往下走到 UART1。从机改由 app_loop()
    //        驱动 —— 初始化在下面那个 #if 里, 每轮的 drain/log 在 app_loop() 里,
    //        和上云状态机共用一个主循环。**这是现在在用的模式。**
    //
    //**为什么从机能这么并进去, 而轮询版不行**: 见 app_loop() 里第 2 步那段注释。
    printf("spi\n");
#if SPI_DEMO_EN
#if (SPI_DEMO_ROLE == SPI_ROLE_MASTER)
    spi_master_test();
#else
    spi_slave_test();
#endif
#endif

    //UART1 对接 ML307Y 4G 模块(TX=PB7, RX=PB6, 115200)。
    //app_loop()(定义在上面)是主循环骨架, 里面挂的任务是 mqtt_client.c 的上云状态机:
    //每轮收一次数据 -> 喂给状态机判读 -> 状态机自己按 tick 决定发什么、要不要重试。
    //
    //要回到手工测试, 把下面 app_loop() 换成这两个之一(判读方法见 port_uart1.h):
    //    uart1_link_test()  —— 按 uart1_link_steps[] 走完整条链路直到连上 MQTT
    //    uart1_at_test()    —— 只反复发 uart1_at_cmds[] 里选中的那一条
    //两个都是死循环(和 ws2812_demo() 一样), 打开就不会走到后面的 func_run()。
    //
    //注意 1: 必须放在 bsp_sys_init() 之后 —— bsp_sys_init() 里的 uart0_mapping_sel()
    //        用 "FUNCMCON0 = ..." 直接赋值, 会把 UART1 的映射位[31:24]一起清掉。
    //注意 2: 主循环里的 WDT_CLR() 不能省。看门狗默认就是开的(2048ms 超时 + 复位使能),
    //        正常是 func_run() 在喂狗; 这里 func_run() 没跑, 不喂的话 2 秒就被复位一次。
    //注意 3: co_tick_get() 能用是因为 bsp_sys_init() 里已经 sys_set_tmr_enable(1, 1) 把
    //        5ms 定时开起来了(bsp_sys.c:541), 不依赖 func_run() 有没有在跑。
    printf("uart1\n");
#if UART1_EN
    uart1_init(UART1_BAUD_DEFAULT);

    //SPI 从机初始化。**SPI_DEMO_EN = 0 时这一句是唯一的调用点** —— 从机不再有自己的死循环,
    //挂在 app_loop() 里由那两行 drain/log 驱动, 但"配置 SPI1"这件事没人替它做, 必须在这儿。
    //
    //**少了这一句是什么样**(合并第一版就是这么翻的车): 主机读回来全是 00。因为 SPI1 压根没被
    //使能、FUNCMCON1 里的 SPI1MAP 没设(PF1/PF2/PF3 还是普通 GPIO)、SPI1BUF 里没有预装的 A1,
    //MISO 上从头到尾没有电平 —— 而 app_loop() 那边照样在调 drain/log, 一行错都不报, 只是
    //永远 `(waiting ...)`。**症状是"从机死了", 病根是"没人初始化"**, 别去查时序。
    //
    //按角色门控: SPI_DEMO_ROLE == MASTER 时 SPI1 要配成主机, 这里再调一次从机初始化会把
    //配置冲掉(而且这块板是主机时, 它自己那套在 spi_master_test() 里)。
    //
    //**为什么紧跟在 uart1_init() 之后**: 让"配置 SPI1"是最后一个动硬件的人 —— uart1_init()
    //要碰 FUNCMCON0/CLKGAT0(引脚映射、时钟门控), 虽然查过它没写 SPI1 用的 FUNCMCON1/CLKGAT1,
    //但初始化顺序上没必要赌这个, 摆在最后是零成本的保险。初始化到 app_loop() 之间这一段
    //就算有字节进来也不丢: 从机走中断, 直接进环, 等 drain 搬。
#if (SPI_DEMO_ROLE == SPI_ROLE_SLAVE)
    spi_slave_init();
#endif

    app_loop();                         //主循环: 收发 + SPI 从机 + 上云状态机 + 心跳
#endif

    //WS2812 灯珠示例(PA2 数据脚): 先红/绿/蓝/白整条显示确认接线, 再亮点绕圈跑。
    //ws2812_demo() 是死循环, 所以打开它就不会走到下面的 func_run()。
    //单独测灯珠时把 config.h 里的 WS2812_DEMO_EN 改成 1, 测完改回 0。
    printf("led\n");
#if WS2812_DEMO_EN
    ws2812_init();
    ws2812_demo();
#endif

    //func_run();
    return 0;
}

//升级完成
void update_complete(int mode)
{
    bsp_update_init();
    if (mode == 0) {
        WDT_DIS();
        while (1);
    }
    WDT_RST();
}
