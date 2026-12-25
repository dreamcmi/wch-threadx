<!-- @file README.md
     @brief 内核与处理器相关的移植文件目录说明。 -->

# 内核端口目录（`ports/`）

这里只放跟 CPU 内核架构绑定的 RTOS 移植代码（寄存器压栈、线程切换、临界区开关中断），不掺杂具体芯片的外设地址或开发板引脚。

- [threadx/](threadx/README.md)：Eclipse ThreadX 的处理器端口层。

如果你要找芯片的定时器驱动、中断向量表和双核通信，去 [soc/](../soc/README.md)；要找开发板时钟、串口和启动顺序，去 [boards/](../boards/README.md)。
