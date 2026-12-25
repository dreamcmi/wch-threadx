# SPDX-License-Identifier: Apache-2.0
"""@file evt_flash.py
@brief 备用下载入口，必须显式提供 --flash 和 --log。常规烧录失败时不会自动执行。
"""
from flash import main

if __name__ == "__main__":
    main(backup=True)
