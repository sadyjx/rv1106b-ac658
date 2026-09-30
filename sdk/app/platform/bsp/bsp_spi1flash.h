#ifndef _BSP_SPI1FLASH_H
#define _BSP_SPI1FLASH_H

void bsp_spi1flash_init(void);
bool spi1flash_read(void *buf, u32 addr, uint len);
void spi1flash_erase(u32 addr);
void spi1flash_program(void *buf, u32 addr, uint len);
void bsp_spi1flash_init(void);

#endif
