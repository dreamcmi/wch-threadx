/**
 * SPDX-License-Identifier: Apache-2.0
 * @file storage_pins.h
 * @brief CH32V307RC 开发板的 SPI NOR 接线。换板时一并核对端口时钟和引脚复用。
 */
#ifndef WCH_V307_STORAGE_PINS_H
#define WCH_V307_STORAGE_PINS_H

/* SPI1 默认映射。片选可用任意空闲 GPIO，若换到其他端口要追加相应的时钟。 */
#define WCH_SPI_GPIO_CLOCKS RCC_IOPAEN
#define WCH_SPI_CS_PORT GPIOA
#define WCH_SPI_CS_PIN 2u
#define WCH_SPI_PORT GPIOA
#define WCH_SPI_SCK_PIN 5u
#define WCH_SPI_MISO_PIN 6u
#define WCH_SPI_MOSI_PIN 7u

#ifndef WCH_SPI_DIVIDER
#define WCH_SPI_DIVIDER 2
#endif

#endif
