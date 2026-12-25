# SPDX-License-Identifier: Apache-2.0
## @file versions.cmake
# @brief 锁定官方 EVT 和 ThreadX 来源，供构建和依赖核对共用。
# @see https://www.wch.cn/downloads/CH32H417EVT_ZIP.html
set(WCH_H417_LABEL "CH32H417EVT-1.81")
set(WCH_H417_DATE "2026-11-17")
set(WCH_H417_URL "https://file.wch.cn/download/file?id=530")
set(WCH_H417_SHA "1c0d6ea723c2cf6caf4b069aa16e2d2a283d8296c5efc26521bf07bf44dcd4da")
set(WCH_H417_ROOT "EVT/EXAM")
set(WCH_H417_INCLUDE "EVT/EXAM/SRC/;EVT/EXAM/GPIO/GPIO_Toggle/;EVT/CH32H417_List")

# @brief 所有板共用同一份上游归档。INCLUDE 按包内相对路径的前缀选取。
set(TX_TAG "v6.5.2.202603b_rel")
set(TX_REV "b2868c3d2849aab95d04cedcf8885d3f81798c86")
set(TX_SHA "7399b8b778c0befb2301664cc4ef9335cbb41696411764a358f144b45453bfbe")
set(TX_URL "https://codeload.github.com/eclipse-threadx/threadx/zip/v6.5.2.202603b_rel")
set(TX_INCLUDE "common/;ports/risc-v32/;test/tx/regression/;LICENSE;README")
