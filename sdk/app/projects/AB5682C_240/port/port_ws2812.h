#ifndef _PORT_WS2812_H
#define _PORT_WS2812_H


#include "include.h"

#define WS2812_MAX_LED      64      //最多支持的灯珠数(SPI1DMACNT 单次上限 2047 字节 -> 227 颗)
#define WS2812_RESET_US     300     //帧间复位低电平时间(WS2812B >50us, V5 系列需 >=280us, 这里统一取 300us)
#define WS2812_BAUD         72      //SPI1BAUD 值, Baud = 176MHz / (72 + 1)

void ws2812_init(void);


void ws2812_show(const u8 *grb, u16 cnt);


void ws2812_demo(void);

#endif  //_PORT_WS2812_H
