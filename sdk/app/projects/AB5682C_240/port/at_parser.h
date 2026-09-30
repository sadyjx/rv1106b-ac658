#ifndef _AT_PARSER_H
#define _AT_PARSER_H

//AT 回话解析层
//
//职责很窄: 把模块回过来的字节流切成"一行一行", 给每行贴一个类型标签, 然后回调出去。
//它不判断"这条 OK 是不是我刚发那条命令的回应", 也不做重试 —— 那是上层状态机的事。
//
//为什么必须逐行解析, 不能"发完命令去读回应":
//    ML307Y 的回复是异步的。AT+MQTTCONN 立刻回 OK, 但"连上了没有"是几百毫秒到几秒之后
//    另外来一条 +MQTTURC: "conn",<id>,<state> 才告诉你的; 这中间还随时可能插进来
//    +MATREADY 这种模块自己开机上报的东西。所以只能一直收、一直切行、按行类型分派,
//    不能按"我发了什么"去一一对应。

#include "include.h"

#define AT_LINE_BUF_SIZE    128     //单行最大长度(不含结尾 '\0'), 超了算 AT_LINE_OVERFLOW

typedef enum {
    AT_LINE_UNKNOWN = 0,    //认不出来的行(大多是信息性输出, 比如 ATI 回的厂商/型号/版本)
    AT_LINE_OK,             //"OK"          —— 命令被接受了。注意只代表"收到了", 不代表业务成功
    AT_LINE_ERROR,          //"ERROR"       —— 命令被拒绝
    AT_LINE_CME_ERROR,      //"+CME ERROR:" —— 设备侧错误, 后面跟错误码
    AT_LINE_CMS_ERROR,      //"+CMS ERROR:" —— 网络/SIM 侧错误
    AT_LINE_MATREADY,       //"+MATREADY"   —— 模块开机就绪(上电后自己上报, 拦不住)
    AT_LINE_CPIN,           //"+CPIN:"      —— SIM 卡状态
    AT_LINE_CEREG,          //"+CEREG:"     —— LTE 注网状态
    AT_LINE_CGATT,          //"+CGATT:"     —— 分组域附着状态
    AT_LINE_CSQ,            //"+CSQ:"       —— 信号质量
    AT_LINE_DIGITS,         //整行纯数字     —— 比如 AT+CIMI 回的 IMSI
    AT_LINE_MIPCALL,        //"+MIPCALL:"   —— PDP 激活结果(带分配到的 IP)
    AT_LINE_MPING,          //"+MPING:"     —— ping 结果(每包一条, 最后一条是 statistics 汇总)
    AT_LINE_MQTTURC,        //"+MQTTURC:"   —— MQTT 异步上报(连接状态/收到下行/发布结果...)
    AT_LINE_MQTT,           //其它 "+MQTT..." —— 查询类命令的应答(+MQTTCFG:/+MQTTSTATE: 等)
    AT_LINE_OVERFLOW,       //这一行太长被截断了 —— 内容不可信, 别拿去判断业务
} at_line_type_t;

//每解析出一行回调一次。line 是 '\0' 结尾的字符串, 已经去掉结尾的 \r/\n。
//注意: line 指向解析层内部的缓冲, 回调返回后内容随时会被下一行覆盖 —— 要留着用就自己拷走。
typedef void (*at_line_handler_t)(at_line_type_t type, const char *line);

//注册回调并清空解析状态。
//什么时候调都行, 但必须赶在**第一次 at_parser_feed() 之前** —— feed() 解析出来的行是
//当场回调出去的, 回调这时候要是空着, 这些行就没人接、直接没了。
//注意丢的是"行"不是"字节": 接收中断只负责往环形缓冲里塞字节, 塞进去就一直在那儿等着
//(直到被搬走, 或者缓冲满 256 字节被新数据覆盖 —— 那跟什么时候挂解析层无关)。
//所以"uart1_init() 之前"不是硬要求, 只是个**保守做法**: 挂在 init 前面, 就不用去推
//"第一口 feed 究竟落在哪"。挂晚一步(init 之后、第一次 uart1_rx_pump() 之前)其实一样安全,
//但那个安全是从别处推出来的, 哪天有人改了调用顺序就悄悄破了。
void at_parser_init(at_line_handler_t handler);

//把收到的原始字节喂进来。内部自己攒行, 攒满一行(遇到 \r 或 \n)就回调一次。
//怎么切块都行: 半行会留着等下一块, 断在行中间也不会解析错。
void at_parser_feed(const u8 *buf, u16 len);

//丢掉正在攒的半行, 回到干净状态。重新开始收一段新流时用(比如刚改完波特率)。
void at_parser_reset(void);

//类型名, 调试打印用。
const char *at_line_type_name(at_line_type_t type);

#endif  //_AT_PARSER_H
