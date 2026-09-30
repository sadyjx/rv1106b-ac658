#include "include.h"
#include "port_ctp.h"

#if TFT_EN

void port_tft_init(void)
{
    GPIOAFEN &= ~BIT(5);                        // CS
    GPIOADE  |=  BIT(5);
    GPIOASET  =  BIT(5);
    GPIOADIR &= ~BIT(5);

    GPIOAFEN |=  BIT(4);                        // CLK
    GPIOADE  |=  BIT(4);
    GPIOACLR  =  BIT(4);
    GPIOADIR &= ~BIT(4);

#if (GUI_MODE_SELECT == MODE_4WIRE_8BIT || GUI_MODE_SELECT == MODE_3WIRE_9BIT_2LINE)
    GPIOAFEN |= BIT(2);                         // D0
    GPIOADE  |= BIT(2);
    GPIOADIR |= BIT(2);

    DC_ENABLE();
#else
    GPIOAFEN |= (BIT(2)|BIT(3)|BIT(1)|BIT(0));  // D0/D1/D2/D3
    GPIOADE  |= (BIT(2)|BIT(3)|BIT(1)|BIT(0));
    GPIOADIR |= (BIT(2)|BIT(3)|BIT(1)|BIT(0));
#endif

    FUNCMCON2 = BIT(28);
}

void port_tft_reset(void)
{
    GPIOAFEN &= ~BIT(7);                            //RESET
    GPIOADE  |= BIT(7);
    GPIOASET = BIT(7);
    GPIOADIR &= ~BIT(7);
    delay_ms(10);
    GPIOACLR = BIT(7);
    delay_ms(20);
    GPIOASET = BIT(7);
    delay_ms(50);
}

void port_tft_exit(void)
{
    GPIOADE  &= ~(BIT(2)|BIT(3)|BIT(1)|BIT(0)|BIT(4)|BIT(5)|BIT(7));
    GPIOADIR |= (BIT(2)|BIT(3)|BIT(1)|BIT(0)|BIT(4)|BIT(5)|BIT(7));
}

#else   //TFT_EN == 0

//不用屏幕: port_tft_init/reset 不再占用 PA0~PA5, 也不再设置 DESPIMAP,
//把 PA2(SPI1DO)/PA3(SPI1DI)/PA4(SPI1CLK) 让给 WS2812 灯珠使用。
//port_tft_exit 由 tft_sleep() 调用, 同样必须留空, 否则会清掉 PA2/PA3/PA4 的数字使能。

void port_tft_init(void)
{
}

void port_tft_reset(void)
{
}

void port_tft_exit(void)
{
}

#endif  //TFT_EN
