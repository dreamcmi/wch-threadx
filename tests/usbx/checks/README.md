<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief USBX 等时传输离线用例及运行方式。 -->

# 离线检查

[test_suite.py](test_suite.py) 在内存中构造描述符、等时包和采集统计，检查端口选择、视频帧率、缺包、乱序、异常采样、超时和不完整报告。用例不访问 USB 设备。

在仓库根目录运行 `python tests/usbx/iso.py build`，再运行 `python tests/usbx/iso.py selftest`。仅检查 Python 脚本时，在 `tests/usbx/` 目录执行 `python -m unittest discover -s checks -v`。
