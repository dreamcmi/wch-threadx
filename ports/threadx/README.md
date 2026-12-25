<!-- @file README.md
     @brief ThreadX 不同处理器端口的选择依据。 -->

# ThreadX 端口目录

目前这里有一套青稞 RV32 端口：

- [qingke/](qingke/README.md)：适配标准的 32 寄存器青稞内核，同时支持单精度硬件浮点（`rv32imafc / ilp32f`）和纯整数（`rv32imac / ilp32`）。CH32H417 的 V3F 和 V5F 两个核共用这套代码，各自独立链接一份 ThreadX。

以后往别的沁恒芯片移植时，先确认内核是不是 32 个通用寄存器（RV32I）：
- 青稞 V4F / V4C 等 RV32I 内核要先核对 PFIC、异常返回、硬件压栈、FPU 和 ABI。确认兼容后再复用 `qingke/`，并按[新增目标](../../docs/add-target.md)接入板级代码、芯片、构建、工具和测试。
- 如果是 RV32E（只有 16 个通用寄存器，如 CH32V003），寄存器数量和栈帧布局完全不同，不能直接套 `qingke/`，要单独建一套端口目录。
