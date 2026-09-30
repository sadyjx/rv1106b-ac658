#ifndef _PORT_CTP_H
#define _PORT_CTP_H

#if CHIP_PACKAGE_QFN40
#define PORT_CTP_SCL            IO_PB6
#define PORT_CTP_SDA            IO_PB5
#define PORT_CTP_INT            IO_PB4
#define PORT_CTP_INT_VECTOR     PORT_INT5_VECTOR
#define PORT_CTP_RST            IO_PB7
#define PORT_CTP_RST_H()        GPIOBSET = BIT(7);
#define PORT_CTP_RST_L()        GPIOBCLR = BIT(7);
#define PORT_CTP_MAP_GPIO_GX    4
#define PORT_CTP_IIC_HW         1
#else
#define PORT_CTP_SCL            IO_PF1
#define PORT_CTP_SDA            IO_PF2
#define PORT_CTP_INT            IO_PF3
#define PORT_CTP_INT_VECTOR     PORT_INT6_VECTOR
#define PORT_CTP_RST            IO_PE3
#define PORT_CTP_RST_H()        GPIOESET = BIT(3);
#define PORT_CTP_RST_L()        GPIOECLR = BIT(3);
#define PORT_CTP_MAP_GPIO_GX    5
#define PORT_CTP_IIC_HW         1


#endif // CHIP_PACKAGE_QFN40

void port_ctp_init(void);
void port_ctp_exit(void);

#endif
