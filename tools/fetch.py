# SPDX-License-Identifier: Apache-2.0
"""@file fetch.py
@brief 按版本清单校验并准备原厂依赖。保留原始字节，禁止覆盖修改过的依赖。
"""
import argparse
import hashlib
import os
from pathlib import Path
import shutil
import urllib.request
import zipfile
from urllib.parse import urlsplit

from target import ROOT, TARGETS, add_target, select, require

MRS_ROOT = Path(os.environ.get("WCH_MRS_ROOT",
                "C:/MounRiver/MounRiver_Studio3/resources/app/resources/win32/components/WCH"))


def prepare(key, lock, root=ROOT):
    """@brief 下载并校验一个锁定的包。按清单中的前缀解包，缺少任何一组都要报错。"""
    label = lock["WCH_LABEL"] if key == "WCH" else "threadx"
    url = lock[key + "_URL"]
    source = urlsplit(url)
    local = key == "WCH" and source.scheme == "mrs"
    if local:
        templates = {"CH564MRS": "CH564/NoneOS/CH564Q.zip", "CH581MRS": "CH585/NoneOS/CH581M.zip"}
        part_name = label.partition("-")[0]
        require(source.netloc == "WCH" and part_name in templates and
                source.path == "/SDK/default/RISC-V/" + templates[part_name],
                "只允许使用清单锁定的 WCH 原厂模板")
    elif key == "WCH":
        require(source.scheme == "https" and source.netloc == "file.wch.cn", "请使用沁恒官网文件地址")
    include = tuple(lock[key + "_INCLUDE"].split(";"))
    require(all(include), f"{label}: 空的解压前缀")
    cache = root / ".cache"
    cache.mkdir(exist_ok=True)
    archive = cache / (label + ".zip")
    if not archive.exists():
        part = archive.with_suffix(".part")
        if local:
            package = MRS_ROOT / source.path.lstrip("/")
            require(package.is_file(), f"缺少 {package}，请设置 WCH_MRS_ROOT 指向 MRS3 的 components/WCH")
            shutil.copyfile(package, part)
        else:
            with urllib.request.urlopen(url, timeout=120) as src:
                if key == "WCH" and not src.geturl().startswith("https://file.wch.cn/"):
                    raise SystemExit("Unexpected WCH download host")
                with part.open("wb") as out:
                    shutil.copyfileobj(src, out)
        if hashlib.sha256(part.read_bytes()).hexdigest() != lock[key + "_SHA"]:
            raise SystemExit(f"Unexpected archive for {label}. Review upstream version before updating.")
        part.replace(archive)
    if hashlib.sha256(archive.read_bytes()).hexdigest() != lock[key + "_SHA"]:
        raise SystemExit(f"SHA256 mismatch: {archive}")
    with zipfile.ZipFile(archive) as z:
        if key == "TX" and z.comment.decode() != lock["TX_REV"]:
            raise SystemExit("Unexpected Git commit")
        base = (root / "third_party").resolve()
        if key == "WCH":
            base = base / label
        missing = set(include)
        for entry in z.infolist():
            relative = entry.filename if key == "WCH" else entry.filename.partition("/")[2]
            if entry.is_dir() or not relative.startswith(include):
                continue
            missing.difference_update(p for p in include if relative.startswith(p))
            target = (base / entry.filename).resolve()
            if not target.is_relative_to(base):
                raise SystemExit(entry.filename)
            data = z.read(entry)
            if target.exists():
                if target.read_bytes() != data:
                    raise SystemExit(f"Modified dependency: {target}")
            else:
                target.parent.mkdir(parents=True, exist_ok=True)
                target.write_bytes(data)
        require(not missing, f"{label}: 缺少 {sorted(missing)}")
        print(label, url, "OK")


def main():
    """@brief 只取指定板型需要的 EVT 和 ThreadX。列出目标时不下载文件。"""
    parser = argparse.ArgumentParser(description=__doc__)
    group = parser.add_mutually_exclusive_group()
    add_target(group)
    group.add_argument("--all", action="store_true", help="按 SDK 去重，准备全部目标的依赖")
    group.add_argument("--list-targets", action="store_true", help="列出已登记板型及对应的 SDK")
    args = parser.parse_args()
    if args.list_targets:
        for name in sorted(TARGETS):
            board = select(name)
            print(name, board.series, board.lock["WCH_LABEL"], board.lock["TX_TAG"])
        return
    lock = select(args.target).lock
    if args.all:
        packages = {select(name).sdk: select(name).lock for name in TARGETS}
        for package in sorted(packages.values(), key=lambda item: item["WCH_URL"]):
            prepare("WCH", package)
    else:
        prepare("WCH", lock)
    prepare("TX", lock)


if __name__ == "__main__":
    main()
