#ifndef _API_FLASH_H
#define _API_FLASH_H

uint os_spiflash_read(void *buf, u32 addr, uint len);
void os_spiflash_program(void *buf, u32 addr, uint len);
void os_spiflash_erase(u32 addr);
void os_spiflash_erase_32k(u32 addr);
void os_spiflash_erase_64k(u32 addr);

/**
 * @brief 读取4Bytes的flash唯一ID, 可作为cpu id
 * @param[in] buf:读取存入ID buf
 * @return 无
 **/
void spiflash_readuid(uint8_t *buf);

#endif // _API_FLASH_H
