#include "include.h"
#include "at_parser.h"

//上层注册进来的回调, 没注册时为 NULL(这时候解析照做, 只是没人接)
static at_line_handler_t at_line_handler = NULL;

//正在攒的这一行。+1 是给结尾的 '\0' 留位置
static char at_line_buf[AT_LINE_BUF_SIZE + 1];
static u16  at_line_len;
static bool at_line_overflow;       //这一行超长被截断过

void at_parser_reset(void)
{
    at_line_len = 0;
    at_line_overflow = false;
}

void at_parser_init(at_line_handler_t handler)
{
    at_line_handler = handler;
    at_parser_reset();
}

//整行都是数字? AT+CIMI 的 IMSI 就是这么回的, 没有任何前缀可以认。
static bool at_line_is_digits(const char *line)
{
    u16 i;

    if (line[0] == '\0') {
        return false;
    }
    for (i = 0; line[i] != '\0'; i++) {
        if (line[i] < '0' || line[i] > '9') {
            return false;
        }
    }
    return true;
}

//给一行贴类型标签, 然后回调出去。
//判断顺序有讲究: 前缀匹配必须从长到短, 否则 "+MQTTURC:" 会先被 "+MQTT" 吃掉。
static void at_parser_line_out(const char *line)
{
    at_line_type_t type;

    if (strcmp(line, "OK") == 0) {
        type = AT_LINE_OK;
    } else if (strcmp(line, "ERROR") == 0) {
        type = AT_LINE_ERROR;
    } else if (strncmp(line, "+CME ERROR:", 11) == 0) {
        type = AT_LINE_CME_ERROR;
    } else if (strncmp(line, "+CMS ERROR:", 11) == 0) {
        type = AT_LINE_CMS_ERROR;
    } else if (strncmp(line, "+MATREADY", 9) == 0) {
        type = AT_LINE_MATREADY;
    } else if (strncmp(line, "+CPIN:", 6) == 0) {
        type = AT_LINE_CPIN;
    } else if (strncmp(line, "+CEREG:", 7) == 0) {
        type = AT_LINE_CEREG;
    } else if (strncmp(line, "+CGATT:", 7) == 0) {
        type = AT_LINE_CGATT;
    } else if (strncmp(line, "+CSQ:", 5) == 0) {
        type = AT_LINE_CSQ;
    } else if (strncmp(line, "+MIPCALL:", 9) == 0) {
        type = AT_LINE_MIPCALL;
    } else if (strncmp(line, "+MPING:", 7) == 0) {
        type = AT_LINE_MPING;
    } else if (strncmp(line, "+MQTTURC:", 9) == 0) {     //必须排在 "+MQTT" 前面
        type = AT_LINE_MQTTURC;
    } else if (strncmp(line, "+MQTT", 5) == 0) {
        type = AT_LINE_MQTT;
    } else if (at_line_is_digits(line)) {
        type = AT_LINE_DIGITS;
    } else {
        type = AT_LINE_UNKNOWN;
    }

    if (at_line_handler != NULL) {
        at_line_handler(type, line);
    }
}

void at_parser_feed(const u8 *buf, u16 len)
{
    u16 i;
    u8  c;

    if (buf == NULL) {
        return;
    }

    for (i = 0; i < len; i++) {
        c = buf[i];

        //\r 和 \n 都算行结束, 不用管模块到底回的是 "\r\n" 还是 "\n"
        if (c == '\r' || c == '\n') {
            if (at_line_len == 0 && !at_line_overflow) {
                continue;                   //空行(比如 "\r\n" 里的第二个字符), 不当成一行
            }
            at_line_buf[at_line_len] = '\0';
            if (at_line_overflow) {
                //截断的行不贴类型: 内容都不全了, 让上层误判成 OK/URC 比丢掉更糟
                if (at_line_handler != NULL) {
                    at_line_handler(AT_LINE_OVERFLOW, at_line_buf);
                }
            } else {
                at_parser_line_out(at_line_buf);
            }
            at_line_len = 0;
            at_line_overflow = false;
            continue;
        }

        //不可打印字符不直接丢, 换成 '?' 存 ——
        //丢了的话 "\x01O\x02K" 会缩成 "OK" 被当成真回应; 换成 "?O?K" 就匹配不上任何类型。
        //(波特率不对时的排查依据是 [RX] 那行十六进制, 不是这一行文本)
        if (c < 0x20 || c >= 0x7f) {
            c = '?';
        }
        
        if (at_line_len < AT_LINE_BUF_SIZE) {
            at_line_buf[at_line_len++] = (char)c;
        } else {
            //超长了: 内容已经不可信, 但得继续收到行尾, 不能就地放弃 ——
            //否则剩下的半截会被当成新的一行
            at_line_overflow = true;
        }
    }
}

const char *at_line_type_name(at_line_type_t type)
{
    switch (type) {
        case AT_LINE_OK:        return "OK";
        case AT_LINE_ERROR:     return "ERROR";
        case AT_LINE_CME_ERROR: return "CME_ERROR";
        case AT_LINE_CMS_ERROR: return "CMS_ERROR";
        case AT_LINE_MATREADY:  return "MATREADY";
        case AT_LINE_CPIN:      return "CPIN";
        case AT_LINE_CEREG:     return "CEREG";
        case AT_LINE_CGATT:     return "CGATT";
        case AT_LINE_CSQ:       return "CSQ";
        case AT_LINE_DIGITS:    return "DIGITS";
        case AT_LINE_MIPCALL:   return "MIPCALL";
        case AT_LINE_MPING:     return "MPING";
        case AT_LINE_MQTTURC:   return "MQTTURC";
        case AT_LINE_MQTT:      return "MQTT";
        case AT_LINE_OVERFLOW:  return "OVERFLOW";
        default:                return "UNKNOWN";
    }
}
