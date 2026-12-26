# SPDX-License-Identifier: Apache-2.0
"""@file flash.py
@brief 从构建目录识别目标。只有指定 --flash 才写入，默认校验后复位。
"""
import argparse
from pathlib import Path
import time

from check import check
from target import DEFAULT, ROOT, add_target, from_build


def main(*, backup=False):
    """@brief 校验板型、运行模式和所有镜像后，才允许调用该系列的下载程序。"""
    parser = argparse.ArgumentParser(description="使用板型指定的备用下载程序" if backup else __doc__,
                                     allow_abbrev=False)
    parser.add_argument("directory", type=Path, help="CMake 构建目录")
    parser.add_argument("mode", help="目标板支持的运行模式")
    add_target(parser, default=None)
    actions = parser.add_mutually_exclusive_group(required=backup)
    actions.add_argument("--flash", action="store_true", help="覆盖板上固件")
    if not backup:
        actions.add_argument("--plan", action="store_true", help="只检查本地镜像和下载配置，不连接调试器")
    parser.add_argument("--log", type=Path, required=backup,
                        default=ROOT / "build/flash" / time.strftime("%Y%m%d-%H%M%S"))
    args = parser.parse_args()
    directory = args.directory.resolve()
    target = from_build(directory, args.target)
    modes = target.tool("layout").MODES
    if args.mode not in modes:
        parser.error(f"{target.name} 支持的模式为 {', '.join(modes)}")
    if backup and target.name != DEFAULT:
        parser.error("备用下载器只支持已验证的 CH32H417QEU6 官方板")
    plan = not backup and args.plan
    images = check(directory, target.name, write=not plan, allow_missing=plan)
    board = target.tool("flash").Board(directory, args.mode, args.log, checked=images)
    if backup:
        target.tool("evt_flash").program(board)
    elif plan:
        board.plan()
    else:
        board.program(args.flash)


if __name__ == "__main__":
    main()
