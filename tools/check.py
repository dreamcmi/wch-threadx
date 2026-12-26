# SPDX-License-Identifier: Apache-2.0
"""@file check.py
@brief 按构建目标校验全部 ELF。通过后再生成此板需要的组合镜像。
"""
import argparse
from pathlib import Path

from target import add_target, from_build, require


def combine(images, names):
    """@brief 依据每段独立校验过的 Flash 地址拼接，拒绝重叠或顺序错误。"""
    require(len(names) >= 2 and len(names) == len(set(names)), "组合镜像清单错误")
    first = images[names[0]].flash
    output = bytearray()
    for name in names:
        part = images[name]
        gap = part.flash - first - len(output)
        require(gap >= 0, f"{name}: 组合镜像重叠")
        output.extend(b"\xff" * gap)
        output.extend(part.binary)
    return bytes(output)


def check(directory, expected=None, *, write=True, allow_missing=False):
    """@brief 校验全部镜像。只读复核默认要求组合文件齐全，下载预览允许尚未生成的组合文件。"""
    board = from_build(directory, expected)
    layout = board.tool("layout")
    image_type = board.tool("image").Image
    images = {name: image_type(directory, name, target=board) for name in layout.IMAGES}
    for image in images.values():
        image.verify()
    if layout.COMBINED:
        layout.check_combination(images, archive=not write and not allow_missing)
    outputs = {path: combine(images, names) for path, names in layout.COMBINED.items()}
    for name, data in outputs.items():
        path = directory / name
        if write:
            path.write_bytes(data)
        elif not allow_missing or path.exists():
            require(path.read_bytes() == data, f"{name}: 组合镜像与各段原始数据不一致")
    return images


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path)
    parser.add_argument("--check-only", action="store_true", help="只读核对已有组合镜像")
    add_target(parser, default=None)
    args = parser.parse_args()
    check(args.directory.resolve(), args.target, write=not args.check_only)
