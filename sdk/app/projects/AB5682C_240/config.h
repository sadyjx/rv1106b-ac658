/*****************************************************************************
 * Module    : Config
 * File      : config.h
 * Function  : SDK配置文件
 *****************************************************************************/

#ifndef USER_CONFIG_H
#define USER_CONFIG_H
#include "config_define.h"

/*****************************************************************************
 * Module    : Function选择相关配置
 *****************************************************************************/
#define MAX_FUNC_SORT_CNT               20   //最大支持左右快捷切换任务的个数

#define FUNC_BT_EN                      0   //透传板不用经典蓝牙。0: 不进 func_bt / 通话 / 来电界面
#define FUNC_BT_DUT_EN                  0   //是否打开蓝牙的独立DUT测试模式
#define FUNC_IDLE_EN                    0   //是否打开IDLE功能

/*****************************************************************************
 * Module    : 系统功能选择配置
 *****************************************************************************/
#define BUCK_MODE_EN                    1                       //是否BUCK MODE
#define SYS_CLK_SEL                     SYS_176M                //选择系统时钟
#define POWKEY_10S_RESET                xcfg_cb.powkey_10s_reset
#define SOFT_POWER_ON_OFF               1                       //是否使用软开关机功能
#define PWRKEY_2_HW_PWRON               0                       //用PWRKEY模拟硬开关
#define PD_CLOCK_EN                     1                       //是否支持关机时钟功能
#define GUI_AUTO_POWER_EN               0                       //是否使能刷图动态调节时钟，打开后系统时钟默认设置为48M，刷图时调节为192M

#define CHIP_PACKAGE_SELECT             CHIP_5681G              //芯片封装选择 5681G/5682C
#define CHIP_PACKAGE_QFN40              (CHIP_PACKAGE_SELECT <= CHIP_5681G)

#if CHIP_PACKAGE_QFN40
#define GUI_SELECT                      GUI_TFT_320_ST77916     //GUI Display Select
#define CTP_SELECT                      CTP_CST8X               //CTP Select
#define GUI_MODE_SELECT                 MODE_QSPI               //屏幕接口选择
#else
#define GUI_SELECT                      GUI_TFT_240_ST7789W3    //GUI_TFT_JD9853          //GUI Display Select   DSPI
#define CTP_SELECT                      CTP_CST8X               //CTP_AXS5106             //CTP Select
#define GUI_MODE_SELECT                 MODE_3WIRE_9BIT         //屏幕接口选择
#endif

#if (GUI_SELECT == GUI_TFT_SPI)                                 //当使用spi通用接口时,
#define TFT_SPI_DRIVER                  SPI_GC9307_V1		    //驱动选择
#endif

#define CTP_SUPPORT_COVER               1                       //是否支持盖手息屏功能，需要确认屏幕是否支持
#define DEFAULT_TE_MODE                 1                       //默认TE模式
#define UART0_PRINTF_SEL                PRINTF_PB3              //选择UART打印信息输出IO，或关闭打印信息输出
#define SYS_INIT_VOLUME                 xcfg_cb.sys_init_vol    //系统默认音量

#define HEAP_FUNC_SIZE                  4096                    //FUNC HEAP SIZE

#define TS_MODE_EN                      1                       //内部NTC模块是否开启

#define DONGLE_AUTH_EN					0						//是否配置加密狗授权
/*****************************************************************************
 * Module    : GUI相关配置
 *****************************************************************************/
#define COMPO_BUF_SIZE                  (1024+512+256)          //组件BUF大小(2个BUF)
/* 业务不接屏幕。0: 不调用 gui_init / tft_init，不注册 TE，
   os_gui_draw 不进镜像，.disp 只放上行环。 */
#define GUI_EN                          0
#define GUI_MAXSIZE_TEMPBUF             0x1000
#define TFT_TE_CYCLE                    16.67                   //TE周期时间 (ms)
#define TFT_TE_CYCLE_DELAY              (TFT_TE_CYCLE / 3)
#define GUI_LINES_CNT                   10                      //单次推屏行数
#define GUI_FONT_W_SPACE                0                       //字的间距
#define GUI_FONT_H_SPACE                4                       //字的行间距
#define GUI_USE_ARC                     1                       //是否使用圆弧控件

#define FORM_TITLE_HEIGHT               32                      //窗体标题高度
#define FORM_TITLE_LEFT                 (GUI_SCREEN_WIDTH / 9)

#define UI_BUF_FONT_SYS                 UI_BUF_0FONT_FONT_BIN           //系统字体
#define UI_BUF_FONT_FORM_TIME           UI_BUF_0FONT_FONT_BIN           //窗体标题栏时间字体
/*****************************************************************************
 * Module    : 场景切换相关配置
 *****************************************************************************/
#define GUI_SIDE_MENU_WIDTH             (GUI_SCREEN_WIDTH / 2)  //边菜单的宽度

/*****************************************************************************
 * Module    : FLASH MAP 说明
 *****************************************************************************
 **0x0
 *4K                           (BOOT1)
 *4K                           (BOOT2)
 **0x2000
 *FLASH_CODE_SIZE              (app.bin)
 *FLASH_UI_SIZE                (ui.bin)
 ***
 *FLASH_UPDATE_PACKAGE_SIZE    (压缩升级包存放区域)
 ***
 *FLASH_AB_PARAM_ADDR          (若USE_APP_TYPE == USE_AB_APP, 则有app协议保存数据)
 ***
 *FLASH_CM_SIZE                (参数区)
 *1.程序使用空间从0x2000地址开始存放，使用大小为FLASH_CODE_SIZE
 *2.UI资源文件可自定义大小，起始地址要在code区域后，不能有地址重叠
 *3.如需压缩升级，升级包存放地址要在UI.bin资源之后
 *4.参数区起始地址为：FLASH_SIZE - FLASH_CM_SIZE
 *****************************************************************************/

/*****************************************************************************
 * Module    : FLASH配置
 *****************************************************************************/
#define FLASH_SIZE                      FSIZE_4M                //根据芯片信息配置实际FLASH SIZE
#define FLASH_CODE_SIZE                 680K                    //程序使用空间大小
#define FLASH_UI_BASE                   0xAA000                 //UI资源起始地址  需要4K对齐
#define FLASH_UI_SIZE                   0x351000                //UI资源大小
#define FLASH_CM_SIZE                   0x5000                  //CM参数区大小, 参数区至少20k
#define FLASH_ERASE_4K                  1                       //是否支持4K擦除
#define FLASH_DUAL_READ                 1                       //是否支持2线模式
#define FLASH_QUAD_READ                 1                       //是否支持4线模式
#define SPIFLASH_SPEED_UP_EN            1                       //SPI FLASH提速。
#define FLASH_ERASE_32K_64K             0                       //是否支持32k和64k擦除
#define FLASH_EXTERNAL_REUSE_TFT_EN     0                       //是否支持外挂flash复用tft, 可存放UI资源, CS-PA0 DO-PA2, DI-PA3, CLK-PA4
#define TFT_EN                          0                       //是否使用屏幕。0:不用屏, port_tft_init/reset 不再占用 PA0~PA5/PB7, 把 PA2/PA3/PA4 让给 SPI1(WS2812灯珠)
#define WS2812_DEMO_EN                  1                       //是否跑 WS2812 灯珠示例。1:开机后死在灯珠演示里(验证接线用), 不会进 func_run
#define UART1_EN                        1                       //是否跑串口1测试(TX=PB7, RX=PB6)。1:开机后死在 uart1_at_test() 里(周期性发 AT 给 ML307Y, 模块的回话转发到调试串口), 不会进 func_run。和 WS2812_DEMO_EN 同时为 1 时只有 UART1 会跑
//1: 每次上电先用 115200 发 AT。收到 OK 后再 AT+IPR 切到 UART1_IPR_TARGET。
//   0: 一直 115200。
//   默认目标 460800，不上 921600。
//   理由：e95f56fe 上 460800、4 MHz 透传，64KB×3 与 256KB md5 匹配、rx_drop=0，
//   kbps_read 25.87～31.06（≥20 KiB/s）。921600 同文件 md5 不匹配。
//   出处：AT_Commands_Reference_Guide_4G_Series_V2.0.7.pdf
//   §3.20 p.37，<rate> 含 460800、921600；本条结果码之后生效。
//   p.38 只写 ML307X/Y 的 AT+IPR=0 要重启才生效。非 0 掉电是否保存，该节没写。
//   握手因此不假设保存：115200 不通先探 460800，再探 921600，最后回到 115200。
//   探到 921600 仍再发 AT+IPR=460800。确认失败才退到 UART1_IPR_ALT。
//   显式切回：主机 CTRL SET_BAUD(921600)，或 AC658_UART_BAUD=921600 / --uart-baud 921600。
#define UART1_IPR_SWITCH_EN             1
#define UART1_IPR_TARGET                460800
#define UART1_IPR_ALT                   921600
/* 0: 向量 14 普通 IRQ（sys_irq_init pr=0，不升 FIQ）+ 握手阶段主循环再读 4 字节。
   1: 主循环也排空。两条路和 SPI FIQ 都进 uart1_poll_rx_cap，不再另写一套先清 CPND 的读法。
   UART1 没有 DMA 地址（sfr.h 只有 CON/CPND/BAUD/DATA）。
   手册第 9 章 p.68：RX_BCNT[13:11] 最多 4 字节，RXPND bit9，RXIE bit2。
   中断号 14，手册 p.8。SPI/BT 已是 FIQ，同级再挂一条 FIQ 不会跑。
   4b914d76 只挂了普通 IRQ、主循环不读，握手 354s 环计数仍是 0。 */
#ifndef PT_UART1_RX_POLL
#define PT_UART1_RX_POLL                0
#endif
#define SPI_DEMO_EN                     0                       //是否跑 SPI1 独立示例(spi_master_test()/spi_slave_test(), 都是死循环, **单点联调用**)。**0 = 不跑: 从机并进 app_loop(), 和上云共用一个主循环**(每轮 spi_slave_drain() + spi_slave_log())。1 = 开机后死在示例里, 而它在 main.c 里排在 UART1_EN 前面, 两个同时为 1 时只有 SPI 会跑(单测 SPI 时建议顺手把 UART1_EN 置 0, 免得看日志时犯迷糊)
//SPI 点对点: 两块一样的板子, 一块当主机一块当从机。**烧录前只改下面 SPI_DEMO_ROLE 这一行**
#define SPI_ROLE_MASTER                 0                       //角色: 主机(出时钟、出片选)
#define SPI_ROLE_SLAVE                  1                       //角色: 从机(时钟和片选都是别人给的)
#define SPI_DEMO_ROLE                   SPI_ROLE_SLAVE         //<<< 主板填 SPI_ROLE_MASTER, 从机板填 SPI_ROLE_SLAVE
//片选脚。**主机驱动它、从机读它 —— 两块板必须是同一根**, 所以只在这儿定义一处, 两个 .c 都引这里。
//以前是各自 .c 里写死的 PF4: 换一次脚要改两个文件, 容易只改一边(或一边改成 A 一边改成 B),
//现象是"从机收得到、但游标永远对不上", 从日志上看像时序问题, 很难想到是脚写岔了。
//所以两边都别再把脚号写进 .c, 一律用下面这组宏。
//
//为什么是 PE3: 先在本工程里排过一遍, 没人占它 —— CTP 复位走的是 PB7(port_ctp.h 按 QFN40 分叉,
//PE3 那段在没编进去的 #else 里), PWM3 / 内部传感器 / sc7a20 都没启用, 调试串口在 PB3。
//**换脚前先照这个法子排一遍**, 尤其 PE3: 它在 SDK 的别的配置下是 CTP 复位和 PWM3。
#define SPI_CS_PIN_BIT                  BIT(3)                  //PE3
#define SPI_CS_IS_HIGH()                ((GPIOE & SPI_CS_PIN_BIT) ? 1 : 0)
#define SPI_CS_LOW()                    do { GPIOECLR = SPI_CS_PIN_BIT; } while (0)
#define SPI_CS_HIGH()                   do { GPIOESET = SPI_CS_PIN_BIT; } while (0)
//主机: 普通 GPIO 输出, 空闲高。FEN 要清 0 —— 它复位默认全 1(功能 IO), 不清这根脚不归 GPIO 管。
#define SPI_CS_INIT_OUT()               do { GPIOEFEN &= ~SPI_CS_PIN_BIT; GPIOEDE |= SPI_CS_PIN_BIT; \
                                             GPIOEDIR &= ~SPI_CS_PIN_BIT; SPI_CS_HIGH(); } while (0)
//从机: 普通 GPIO 输入, 弱上拉 —— 主机没接上时读到的是"空闲", 而不是随机电平。
#define SPI_CS_INIT_IN()                do { GPIOEFEN &= ~SPI_CS_PIN_BIT; GPIOEDE |= SPI_CS_PIN_BIT; \
                                             GPIOEDIR |= SPI_CS_PIN_BIT; GPIOEPU |= SPI_CS_PIN_BIT; } while (0)
//收发的那几个字节**不在这儿了**, 跟着各自的代码放到了 .c 里(和主机 spi_tx_cmd[] 一个做法),
//因为那里离用它的地方近, 改了不容易漏:
//    主机发什么:       port_spi_master.c  的 spi_tx_cmd[]        (9F 00 01 00, JEDEC RDID)
//    从机回什么:       port_spi_slave.c   的 spi_slave_tx[]      (A1 B2 C3 D4)
//    从机期望收到什么: port_spi_slave.c   的 spi_slave_expect[]  (照抄上面的 spi_tx_cmd[])
//**后两个是照抄第一个的**: 主机的命令一改, 从机那两个表要跟着改。不改的后果只是从机
//日志里 ok 恒为 0 —— SPI 照样通、从机照样回包, 那是"没对上号", 不是链路坏了。
//
//从机收字节: 中断还是轮询。
//    0 = 轮询 —— V1.6 验过的版本。spi_slave_poll() 在测试循环里紧盯着 SPIPND。
//    1 = 中断 —— SPIPND 置位时来敲门, 主循环只管从环里搬字节。
//**两个都留着是为了"一次只换一个东西"**: 换了别的变量(接线、SCK、主机)之后对不上时,
//把这一行拨回 0 就能立刻分清是中断的问题还是那件事的问题。两边除了"谁来发现 SPIPND
//置位"这一件事之外, 代码路径完全共用(见 port_spi_slave.c 的 spi_slave_svc())。
//
//**为什么非上中断不可**(不是"更快"): 轮询要求 CPU 正好待在轮询的那个循环里。而主循环
//一干别的活就没人盯了 —— 一次 uart1_rx_pump() 转发一条 30 字节回话约 12ms, 100kHz 下
//就是 150 个字节的时间。所以轮询和 MQTT **在结构上不可能共存**, 不是"偶尔丢一个"。
//中断换来的就是这个: 字节不会因为主循环在忙而漏掉。
//(反过来: 中断**不会**让"换 SPI1BUF"快一个纳秒。字节之间那个窗口只取决于主机,
// 降 SCK 也不改变它 —— 所以窗口本来就不够的话, 换中断救不了, 那是第 1 步要验的事。)
#define SPI_SLAVE_IRQ_EN                1
//中断优先级, 只在上面为 1 时有意义。
//    pr=1: 高优先级。ISR 要加 FIQ 属性, 现场由**硬件**保存。
//    pr=0: 低优先级。现场由软件保存; 手册(api_sys.h)说"推荐用低优先级中断"。
//**这两个不是"快慢差不多的两条路"**: pr=0 要软件存几十条指令, 有可能比它替换掉的
//轮询还慢; 只有 pr=1 才走硬件保存。
//所以这个值要等第 1 步的结果再定: 拿轮询版对着主机跑一遍, **看主机收到的 4 个字节
//有没有重复值** —— 互不相同说明窗口够, pr 可以按手册推荐留在 0; 出现重复说明窗口紧,
//改成 1 试。现在先填手册推荐的 0。
#define SPI_SLAVE_IRQ_PR                1
//正式协议 / 回显演示。只改这一行：1 = 64 字节正式帧，0 = A1 B2 C3 D4 循环回显。
#define SPI_PROTO_MODE                  1
//PHY_INT = PB5，高有效。有待读回复或下行队列非空时拉高，主机开始读这一帧时拉低。
#define PHY_INT_BIT                     BIT(5)
#define PHY_INT_HIGH()                  do { GPIOBSET = PHY_INT_BIT; } while (0)
#define PHY_INT_LOW()                   do { GPIOBCLR = PHY_INT_BIT; } while (0)
#define PHY_INT_INIT()                  do { GPIOBFEN &= ~PHY_INT_BIT; GPIOBDE |= PHY_INT_BIT; \
                                             GPIOBDIR &= ~PHY_INT_BIT; PHY_INT_LOW(); } while (0)
//PHY_RST = PA4。原理图上这是普通 GPIO（U6 脚 22），不是芯片复位脚。输入，低电平软复位。
#define PHY_RST_BIT                     BIT(4)
#define PHY_RST_IS_HIGH()               ((GPIOA & PHY_RST_BIT) ? 1 : 0)
#define PHY_RST_INIT()                  do { GPIOAFEN &= ~PHY_RST_BIT; GPIOADE |= PHY_RST_BIT; \
                                             GPIOADIR |= PHY_RST_BIT; GPIOAPU |= PHY_RST_BIT; } while (0)
/*****************************************************************************
 * Module    : 调试日志开关
 *****************************************************************************/
//日志级别。**只改下面这一个数** —— 三个地方都看它: port_uart1.c 的收发转发、
//mqtt_client.c 的上云状态机、main.c 的心跳。
//
//为什么需要这个开关(不只是"少打点字"): 日志走 UART0, 而 a_printf 是**轮询**的,
//一个字符约 87µs(实测)。uart1_forward() 打一条 30 字节的回话要 130 多个字符、约 12ms;
//而它是在 uart1_rx_pump() 那个"搬到空为止"的循环里同步打的 —— 一轮里连着来几条
//就是几十毫秒。这段时间主循环一步都走不动: 中断照进, 所以**字节不会丢**, 但
//spi_drain() 排不上队, SPI 接收环就得按这个最坏值定大小。所以关掉它不只是省几行字。
//
//    2 = 调试: 全开。收到的原始字节连十六进制一起打。波特率不对、协议字节对不上时用它 ——
//              那时候文本行只会显示成一片 '.', 有十六进制才判断得出是不是波特率问题。
//    1 = 正常: 打状态和内容(状态迁移、每行回话、发出去的指令、心跳), 不打逐字节十六进制。
//    0 = 运行: 循环里只留两种行 —— **失败原因**(模块回 ERROR/CME/CMS、上云失败、
//              发布没等到应答、行被截断)和**心跳**(每 10 秒一行, 证明板子还活着)。
//              平时不出声、出事才出声; 心跳是唯一的例外, 因为它回答的是"板子还活着吗",
//              有它才能把"活着但没数据"和"已经死了"分开, 而代价只有万分之三左右。
#define APP_LOG_LEVEL                   2

//三个级别的门。写成宏有两个好处: 调用处的样子基本不变; 关掉的级别**连参数都不求值** ——
//printf 的参数里有 strlen()、有转义, 那些活也跟着一起省掉。
//用 do{}while(0) 是为了放在 if/else 底下也安全(展开成一条语句, 不会和分号错配)。
#if APP_LOG_LEVEL >= 1
#define APP_LOG(...)                    printf(__VA_ARGS__)
#else
#define APP_LOG(...)                    do { } while (0)
#endif

//失败原因。**任何级别都打** —— 级别 0 的全部意义就是"平时不说话、出事才说话";
//连它都掐掉的话, 现场出了问题就什么都看不到了。
#define APP_LOG_ERR(...)                printf(__VA_ARGS__)

/*****************************************************************************
 * Module    : 蓝牙功能配置
 *****************************************************************************/
/* 0: 不调用 bt_init / bt_setup，协议栈不起。co_tick 仍走蓝牙时钟，这里只关协议。
   UART1 只由 uart_isr 和 SPI 排空读取，ROM 钩子 bt_uart_isr 不再读 DATA。 */
#define BT_STACK_EN                     0
#define BT_BACKSTAGE_EN                 0   //不在开机时 bt_setup
#define BT_BACKSTAGE_MUSIC_EN           0   //不打开蓝牙音频通路
#define BT_POWER_UP_RECONNECT_TIMES     0   //上电回连次数
#define BT_TIME_OUT_RECONNECT_TIMES     0   //掉线回连次数
#define BT_SIMPLE_PAIR_EN               0   //是否打开蓝牙简易配对功能（关闭时需要手机端输入PIN码）
#define BT_DISCOVER_CTRL_EN             0   //是否使能蓝牙开关扫描控制（默认打开蓝牙）
#define BT_DISCOVER_TIMEOUT             100 //按键打开可被发现后，多久后仍无连接自动关闭，0不自动关闭，单位100ms
#define BT_ANTI_LOST_EN                 0   //是否打开蓝牙防丢报警
#define BT_BQB_RF_EN                    0   //蓝牙RF BR/EDR BQB测试
#define BT_CBT_TEST_EN                  0   //蓝牙CBT测试使能
#define BT_FCC_TEST_EN                  0   //蓝牙FCC测试使能   //默认PB3 波特率1500000通信
#define BT_LOCAL_ADDR                   0   //蓝牙是否使用本地地址，0使用配置工具地址

#define BT_2ACL_EN                      0   //是否支持连接两部手机
#define BT_A2DP_EN                      0   //是否打开蓝牙音乐服务
#define BT_HFP_EN                       0   //是否打开蓝牙通话服务
#define BT_HSP_EN                       0   //是否打开蓝牙HSP通话服务
#define BT_PBAP_EN                      0   //是否打开蓝牙电话簿服务(安卓手机需要在系统蓝牙处打开共享联系人)
#define BT_MAP_EN                       0   //是否打开蓝牙短信服务(用于获取设备时间，支持IOS/Android)

#define BT_SPP_EN                       0   //是否打开蓝牙串口服务
#define BT_HID_EN                       0   //是否打开蓝牙HID服务
#define BT_HID_TYPE                     0   //选择HID服务类型: 0=自拍器(VOL+, 部分Android不能拍照), 1=自拍器(VOL+和ENTER, 影响IOS键盘使用), 2=游戏手柄, 3 = (支持BT_HID_SIMPLE_KEYBOARD时需要配置成3) 4=模拟触点功能(抖音点赞上下滑等);
#define BT_HID_MENU_EN                  0   //蓝牙HID是否需要手动连接/断开
#define BT_HID_DISCON_DEFAULT_EN        0   //蓝牙HID服务默认不连接，需要手动进行连接。
#define BT_HFP_CALL_PRIVATE_EN          0   //是否使能私密接听与蓝牙接听切换功能
#define BT_HFP_CALL_PRIVATE_FORCE_EN    0   //是否强制使用私密接听（手机端接听）
#define BT_HFP_RING_NUMBER_EN           0   //是否支持来电报号
#define BT_HFP_INBAND_RING_EN           0   //是否支持手机来电铃声（部分android不支持，默认用本地RING提示音）
#define BT_HFP_BAT_REPORT_EN            0   //是否支持电量显示 (上传电量给手机显示)
#define BT_HFP_MSBC_EN                  0   //是否打开宽带语音功能
#define BT_HFP_3WAY_CTRL_EN             0   //是否使能三方通话管理
#define BT_HFP_SWITCH_EN                0   //是否使能通话切换功能，包括主动切换和哪边接听哪边出声
#define BT_VOIP_REJECT_EN               0   //网络电话不建立SCO功能使能,使用时需A2DP断开 (网络电话：微信通话，QQ通话等)
#define BT_A2DP_PROFILE_DEFAULT_EN      0   //蓝牙音频服务是否默认打开
#define BT_A2DP_VOL_CTRL_EN             0   //是否支持A2DP音量与手机同步
#define BT_A2DP_RECON_EN                0   //是否支持A2DP控制键（播放/暂停、上下曲键）回连
#define BT_AVDTP_DELAY_REPORT_EN        0   //是否上报当前延迟给手机进行音视频同步
#define BT_SCO_DBG_EN                   0   //是否打开无线SPP调试通话参数功能
#define BT_CONNECTED_AUTO_PLAY_EN       0   //是否打开蓝牙连接后自动播放音乐功能
#define BT_ID3_TAG_EN                   0   //是否获取蓝牙ID3信息,蓝牙ID3信息会从bt_id3_tag_callback函数中输出(需要音乐播放器打开蓝牙歌词支持)
#define BT_SINGLE_SLEEP_LPW_EN          0   //是否打开单模进休眠关bt省电
#define BT_CONNECT_REQ_FROM_WATCH_EN    0   //是否使能一键双连BT连接请求由手表发起
#define BT_HID_ONLY_FOR_IOS_EN          0   //是否使能安卓手机不建立HID

/*****************************************************************************
 * Module    : BLE功能配置
 *****************************************************************************/
#define LE_EN                           0   //是否打开BLE功能
#define LE_PAIR_EN                      0   //是否使能BLE的加密配对
#define LE_SM_SC_EN                     0   //是否使能BLE的加密连接，需同时打开LE_PAIR_EN。一键双联需要打开此配置。
#define LE_ADV_POWERON_EN               0   //是否上电默认打开BLE广播
#define LE_BQB_RF_EN                    0   //BLE DUT测试模式，使用串口通信（仅用于BQB RFPHY测试）
#define LE_ANCS_IGNORE_EXITED_NEWS_EN   0 //是否打开忽略已存在ANCS消息

//gatt 配置
#define LE_ATT_NUM                      25  //最大支持多少条gatt属性, att_handle 1 ~ LE_ATT_NUM

//APP 功能相关(APP同时只能打开1个)
#define LE_AB_LINK_APP_EN               0           //是否打开AB-LINK APP控制功能
#define USE_APP_TYPE                    USE_AB_APP //选择手表应用app类型

//ANCS
#define LE_ANCS_CLIENT_EN               0   //是否打开ANCS Clients
#define LE_ANCS_MANUAL_EN               0   //是否需要手动打开ancs, 需要调用发起ancs连接的相关接口
//AMS
#define LE_AMS_CLIENT_EN                0   //是否打开AMS Clients

#define LE_ADV0_EN                      0   //是否打开无连接广播功能
#define LE_WIN10_POPUP                  0   //是否打开win10 swift pair快速配对

//FOTA功能配置
#define LE_AB_FOT_EN                    0   //是否打开BLE FOTA服务,需同时打开LE_AB_LINK_APP_EN
#define AB_FOT_TYPE_PACK                0   //FOTA压缩升级（代码做压缩处理，升级完成需做解压才可正常运行）
#define SW_VERSION		                "V0.0.1"   //只能使用数字0-9,ota需要转码
#define HW_VERSION		                "V0.0.1"   //只能使用数字0-9,ota需要转码
#define FLASH_PKG_START                 0x400000   //升级压缩包存放起始地址
#define FLASH_PKG_SIZE                  0x300000   //升级压缩包大小
#define FOTA_UI_EN                      0          //是否支持UI升级，需要用一个批处理打包UI+FOT

//HID功能配置
#define LE_HID_EN                       0   //BLE HID总开关
#define LE_HID_CONSUMER                 1   //BLE HID Consumer功能
#define LE_HID_DIGITIZER                1   //BLE HID Digitizer功能
#define LE_HID_MOUSE                    1   //BLE HID Mouse功能
#define LE_HID_KEYBOARD                 0   //BLE HID Keybarod功能

#define LE_HID_TEST                     0   //BLE HID测试
/*****************************************************************************
 * Module    : 通话功能配置
 *****************************************************************************/
//通话参数
#define BT_SCO_DUMP_EN                  0                           //是否通过HART DUMP通话数据, 需要打开HUART调EQ功能。1：dump近端算法前后数据，2：dump远端降噪前后数据
#define BT_SCO_MAV_EN                   0                           //是否打开蓝牙通话变声功能

#define BT_PLC_EN                       0
#define BT_ANL_GAIN                     xcfg_cb.bt_anl_gain         //MIC模拟增益(0~23)
#define BT_DIG_GAIN                     xcfg_cb.bt_dig_gain         //MIC数字增益(0-63), step: 0.5db
#define BT_CALL_MAX_GAIN                xcfg_cb.bt_call_max_gain    //配置通话时DAC最大模拟增益

#define BT_AEC_EN                       0
#define BT_ECHO_LEVEL                   xcfg_cb.bt_echo_level       //回声消除级别（级别越高，回声衰减越明显，但通话效果越差）(0~15)
#define BT_FAR_OFFSET                   xcfg_cb.bt_far_offset       //远端补偿值(0~255)

#define BT_ALC_EN                       0                           //是否使能ALC
#define BT_ALC_FADE_IN_DELAY            26                          //近端淡入延时(n*7.5ms)
#define BT_ALC_FADE_IN_STEP             1                           //近端淡入速度(64ms)
#define BT_ALC_FADE_OUT_DELAY           2                           //远端淡入延时(n*7.5ms)
#define BT_ALC_FADE_OUT_STEP            16                          //远端淡入速度(4ms)
#define BT_ALC_VOICE_THR                0x30000

//通话近端降噪算法(耳机MIC采集数据降噪)
#define BT_SCO_NR_EN					0	                        //是否打开AEC硬件的AINS3降噪
#define BT_SCO_NR_LEVEL				    xcfg_cb.bt_sco_nr_level	    //0-15级（默认0级）
#define BT_SCO_NR_TRUMPET_EN            xcfg_cb.bt_sco_nr_trumpet_en

//通话远端降噪算法(接收远端手机的通话数据降噪)
#define BT_SCO_FAR_NR_EN                0                           //是否打开远端降噪算法(Code: 5.5KB, Ram: 2.1KB)
#define BT_SCO_FAR_NR_LEVEL             5                           //强度: 0~5
#define BT_SCO_FAR_NOISE_THR            1                           //范围: 0~20

//（注：量产版本一定要关掉该功能，仅用于调试，会影响稳定性，开启该功能要预留 1.9K Ram）
#define BT_SCO_APP_DBG_EN               0                           //是否打开通话算法APP调试功能，配合通话调试APP使用，需要打开蓝牙串口服务

/*****************************************************************************
* Module    : DAC配置控制
******************************************************************************/
#define DAC_CH_SEL                      xcfg_cb.dac_sel             //DAC_MONO ~ DAC_VCMBUF_DUAL
#define DAC_FAST_SETUP_EN               1                           //DAC快速上电，有噪声需要外部功放MUTE
#define DAC_MAX_GAIN                    xcfg_cb.dac_max_gain        //配置DAC最大模拟增益，默认设置为dac_vol_table[VOL_MAX]
#define DAC_OUT_SPR                     DAC_OUT_48K                 //dac out sample rate
#define DAC_LDOH_SEL                    xcfg_cb.dacaud_ldo_sel
#define DACVDD_BYPASS_EN                xcfg_cb.dacaud_bypass_en    //DACVDD Bypass
#define DAC_PULL_DOWN_DELAY             80                          //控制DAC隔直电容的放电时间, 无电容时可设为0，减少开机时间。
#define DAC_DNR_EN                      0                           //是否使能动态降噪
#define DAC_DRC_EN                      1                           //是否使能DRC功能

/*****************************************************************************
* Module    : 音频压缩算法配置
******************************************************************************/
#define OPUS_ENC_EN                     0   //是否打开opus压缩算法

/*****************************************************************************
 * Module    : EQ相关配置
 *****************************************************************************/
#define EQ_MODE_EN                      0           //是否调节EQ MODE (POP, Rock, Jazz, Classic, Country)
#define MIC_EQ_EN                       0           //是否调节MIC_EQ (非通话模式)
#define EQ_DBG_IN_UART                  0           //是否使能UART在线调节EQ
#define EQ_DBG_IN_SPP                   0           //是否使能SPP在线调节EQ


/*****************************************************************************
 * Module    : User按键配置 (可以同时选择多组按键)
 *****************************************************************************/
#define USER_PWRKEY                     1           //PWRKEY的使用，0为不使用
#define USER_ADKEY                      0           //ADKEY的使用， 0为不使用
#define USER_IOKEY                      0           //IOKEY的使用， 0为不使用

#define USER_QDEC_MAPPING               QDEC_MAP_G1 //选择硬件正交解码的mapping, 每组map的IO固定，详见define处说明
#if CHIP_PACKAGE_QFN40
#define USER_KEY_QDEC_EN                1           //旋钮, 硬件正交解码, A,B输出分别接一个IO
#define USER_ADKEY_QDEC_EN              0           //旋钮, A,B串不同电阻接到同一个IO口上，软件ADC采集并解码
#define USER_IO_QEDC_EN                 0           //旋钮, 使用两个普通IO方式
#define USER_ADKEY_QDEC_NO_STD          0           //是否使用非标准电平判断(适用编码器漏电平时)
#define USER_QDEC_ADCH                  ADCCH_PA0   //选择旋钮的ADC通道
#else
#define USER_KEY_QDEC_EN                0
#define USER_ADKEY_QDEC_EN              1
#define USER_ADKEY_QDEC_NO_STD          1
#define USER_IO_QEDC_EN                 0           //旋钮, 使用两个普通IO方式
#define USER_QDEC_ADCH                  ADCCH_PB0
#endif // CHIP_PACKAGE_QFN40

#define USER_MULTI_PRESS_EN             1           //按键多击检测使能
#define USER_MULTI_KEY_TIME             4           //按键多击响应时间（单位100ms）

#define USER_PWRON_KEY_SEL              0           //定义为开关机的PWRKEY按键编号, 范围: 0 ~ 2
#define PWRON_PRESS_TIME                1500        //长按PWRKEY多长时间开机？
#define PWROFF_PRESS_TIME               18          //长按PWRKEY多长时间关机 3: 1.5秒, 6: 2秒, 9: 2.5秒, 12: 3秒, 15: 3.5秒, 18: 4秒, 24: 5秒

#define ADKEY_CH                        ADCCH_PE7   //ADKEY的ADC通路选择
#define IS_PWRKEY_PRESS()			    (0 == (RTCCON & BIT(19)))

//如果普通IO模式的编码器，选择IO口
#if  USER_IO_QEDC_EN
#define QEDC_IO_A                       IO_PB0
#define QEDC_IO_B                       IO_PB1
#endif
/*****************************************************************************
 * Module    : 电量检测及低电
 *****************************************************************************/
#define VBAT_DETECT_EN                  1           //电池电量检测功能
#define VUSB_DETECT_EN                  0           //充电电压检测功能
#define VBAT2_ADCCH                     ADCCH_VBAT  //ADCCH_VBAT为内部1/2电压通路，带升压应用需要外部ADC通路检测1/2电池电压
#define VBAT_FILTER_USE_PEAK            0           //电池检测滤波选则://0 取平均值.//1 取峰值(适用于播放音乐时,电池波动比较大的音箱方案).
#define LPWR_WARNING_VBAT               3500        //低电提醒电压   0：表示关闭此功能
#define LPWR_OFF_VBAT                   3100        //低电关机电压   0：表示关闭此功能
#define LOWPWR_REDUCE_VOL_EN            1           //低电时是否降低音量
#define LPWR_WARING_TIMES               0xff        //报低电次数
#define LPWR_WARNING_PERIOD             30          //低电播报周期(单位：秒)

/*****************************************************************************
 * Module    : 充电功能选择
 *****************************************************************************/
#define CHARGE_EN                       1                               //是否打开充电功能
#define CHARGE_TRICK_EN                 xcfg_cb.charge_trick_en         //是否打开涓流充电功能
#define CHARGE_DC_RESET                 1//xcfg_cb.charge_dc_reset         //是否打开DC插入复位功能
#define CHARGE_DC_NOT_PWRON             0//xcfg_cb.charge_dc_not_pwron     //DC插入，是否软开机。 1: DC IN时不能开机
#define CHARGE_DC_IN()                  ((RTCCON >> 20) & 0x01)//charge_dc_detect()
#define CHARGE_INBOX()                  ((RTCCON >> 22) & 0x01)

#define CHARGE_STOP_CURR                xcfg_cb.charge_stop_curr        //电流范围0~37.5mA, 配置值范围: 0~15, 步进2.5mA
#define CHARGE_CONSTANT_CURR            xcfg_cb.charge_constant_curr    //电流范围0~320mA, 配置值范围: 0~63, 步进5mA
#define CHARGE_TRICKLE_CURR             xcfg_cb.charge_trickle_curr
#define CHARGE_STOP_VOLT                0                               //充电截止电压：0:4.2v；1:4.35v; 2:4.4v; 3:4.45v
#define CHARGE_STOP_VOLT_FIX            0                               //充电截止电压微调, 在充电截止电压基础上增加14mv/step
#define CHARGE_TRICK_STOP_VOLT          1                               //涓流截止电压：0:2.9v; 1:3v
#define CHARGE_VOLT_FOLLOW              0                               //是否打开跟随快充：0:NONE; 1:187.5mV; 2:62.5mV; 3:375mV

#define CHARGE_VOL_DYNAMIC_DET          1                               //是否打开充电时候，动态检测电池电压功能；打开后，充5s停10ms
//充电辅助设置项
#define CHARGE_USER_NTC_EN              0                               //充电是否使用NTC参数
#define CHARGE_VBAT_REFILL              4150                            //充满后停止充电，电池掉到指定电压后续充

#define CHARGE_NTC_ADC_MAX_TEMP         53                            //设置最小温度 摄氏度      53
#define CHARGE_NTC_ADC_MAX_RE_TEMP      48                            //设置恢复温度 摄氏度     48
#define CHARGE_NTC_ADC_MIN_TEMP         0                             //设置最高温度 摄氏度0
#define CHARGE_NTC_ADC_MIN_RE_TEMP      5                             //设置恢复温度 摄氏度5
/*****************************************************************************
 * Module    : 硬件I2C配置
 *****************************************************************************/
#define I2C_HW_EN                       1           //是否使能硬件I2C功能

/*****************************************************************************
 * Module    : 软件I2C配置
 *****************************************************************************/
#define I2C_SW_EN                       0           //是否使能软件I2C功能

#define I2C_SCL_IN()                    {GPIOEDIR |= BIT(5); GPIOEPU  |= BIT(5);}
#define I2C_SCL_OUT()                   {GPIOEDE |= BIT(5); GPIOEDIR &= ~BIT(5);}
#define I2C_SCL_H()                     {GPIOESET = BIT(5);}
#define I2C_SCL_L()                     {GPIOECLR = BIT(5);}

#define I2C_SDA_IN()                    {GPIOEDIR |= BIT(7); GPIOEPU  |= BIT(7);}
#define I2C_SDA_OUT()                   {GPIOEDE |= BIT(7); GPIOEDIR &= ~BIT(7);}
#define I2C_SDA_H()                     {GPIOESET = BIT(7);}
#define I2C_SDA_L()                     {GPIOECLR = BIT(7);}
#define I2C_SDA_IS_H()                  (GPIOE & BIT(7))

#define I2C_SDA_SCL_OUT()               {I2C_SDA_OUT(); I2C_SCL_OUT();}
#define I2C_SDA_SCL_H()                 {I2C_SDA_H(); I2C_SCL_H();}

/*****************************************************************************
 * Module    : 传感器配置
 *****************************************************************************/
#define SENSOR_STEP_SEL                 SENSOR_STEP_NULL
#define SENSOR_HR_SEL                   SENSOR_HR_TYHX_HRS3300
#define SENSOR_GEO_SEL                  SENSOR_GEO_NULL

/*****************************************************************************
 * Module    : Loudspeaker mute检测配置
 *****************************************************************************/
#define LOUDSPEAKER_MUTE_EN             1           //是否使能功放MUTE
#define LOUDSPEAKER_MUTE_INIT()         loudspeaker_mute_init()
#define LOUDSPEAKER_MUTE_DIS()          loudspeaker_disable()
#define LOUDSPEAKER_MUTE()              loudspeaker_mute()
#define LOUDSPEAKER_UNMUTE()            loudspeaker_unmute()
#define LOUDSPEAKER_MUTE_PORT           IO_PE0
#define LOUDSPEAKER_HIGH_MUTE           1           //高电平为MUTE状态, 0,低mute; 1:高mute;
#define LOUDSPEAKER_UNMUTE_DELAY        6           //UNMUTE延时配置，单位为5ms

#define AMP_CTRL_AB_D_EN                0           //功放AB/D类控制
#define AMP_CTRL_AB_D_PORT              IO_NONE     //控制IO
#define AMP_CTRL_AB_D_TYPE              0           //0:独立IO电平控制, 1:mute脉冲控制
#define AMPLIFIER_SEL_INIT()            amp_sel_cfg_init(AMP_CTRL_AB_D_PORT)
#define AMPLIFIER_SEL_D()               amp_sel_cfg_d()
#define AMPLIFIER_SEL_AB()              amp_sel_cfg_ab()

/*****************************************************************************
 * Module    : 提示音 功能选择
 *****************************************************************************/
#define WARNING_TONE_EN                 1            //是否打开提示音功能, 总开关
#define WARING_MAXVOL_MP3               0            //最大音量提示音WAV或MP3选择， 播放WAV可以与MUSIC叠加播放。
#define WARNING_WAVRES_PLAY             0            //是否支持WAV提示音播放
#define WARNING_VOLUME                  xcfg_cb.warning_volume   //播放提示音的音量级数
#define LANG_SELECT                     LANG_EN      //提示音语言选择

#define WARNING_POWER_ON                0
#define WARNING_POWER_OFF               0
#define WARNING_BT_INCALL               0            //是否打开蓝牙来电提示音

/*****************************************************************************
 * Module    :外接加密芯片security_pay配置
 *****************************************************************************/
#define SECURITY_PAY_EN                 0   //打开支付宝功能

#define MEM_HEAP_SIZE                   10*1024 + 128 + (2048 + 512)*SECURITY_PAY_EN

/*****************************************************************************
 * Module    : 录音功能配置
 *****************************************************************************/
#define MIC_TEST_EN                     1               //麦克风录音测试功能
#define MIC_TEST_BUF_SIZE               (18 * 1024)     //18k可录音530ms左右（复用aram）

#include "config_extra.h"

#endif // USER_CONFIG_H
