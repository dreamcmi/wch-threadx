# SPDX-License-Identifier: Apache-2.0
"""@file mrs.py
@brief 按构建目录中记录的板型和工具链导出 MounRiver Studio 3 工程。
"""
import argparse
from pathlib import Path

from target import add_target, from_build


def generate(directory, expected=None):
    """@brief 校验目标身份，模板和编译单元的选择交给对应系列。"""
    target = from_build(directory, expected)
    target.tool("mrs").generate(directory, target)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path)
    add_target(parser, default=None)
    args = parser.parse_args()
    generate(args.directory.resolve(), args.target)
