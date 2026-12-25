# SPDX-License-Identifier: Apache-2.0
## @file wch.cmake
# @brief 按板型选择 MRS3 自带的 WCH GCC，允许用环境变量指定同版本工具链。
set(CMAKE_SYSTEM_NAME Generic)
set(CMAKE_SYSTEM_PROCESSOR riscv32)
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)
set(_bin "C:/MounRiver/MounRiver_Studio3/resources/app/resources/win32/components/WCH/Toolchain/RISC-V Embedded GCC${WCH_GCC_MAJOR}/bin")
find_program(CMAKE_C_COMPILER NAMES riscv-wch-elf-gcc HINTS ENV WCH_GCC_BIN "${_bin}" REQUIRED)
set(CMAKE_ASM_COMPILER "${CMAKE_C_COMPILER}")
get_filename_component(_bin "${CMAKE_C_COMPILER}" DIRECTORY)
find_program(CMAKE_OBJCOPY riscv-wch-elf-objcopy HINTS "${_bin}" NO_DEFAULT_PATH REQUIRED)
find_program(WCH_SIZE riscv-wch-elf-size HINTS "${_bin}" NO_DEFAULT_PATH REQUIRED)
