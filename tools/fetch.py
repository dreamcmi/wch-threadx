# SPDX-License-Identifier: Apache-2.0
"""@file fetch.py
@brief 按版本清单校验并准备原厂依赖。保留原始字节，禁止覆盖修改过的依赖。
"""
import argparse
from contextlib import contextmanager
import hashlib
import os
from pathlib import Path
import shutil
import tempfile
import urllib.request
import zipfile
from urllib.parse import urlsplit

from target import ROOT, TARGETS, VERSIONS, add_target, select, require

MRS_ROOT = Path(os.environ.get("WCH_MRS_ROOT",
                "C:/MounRiver/MounRiver_Studio3/resources/app/resources/win32/components/WCH"))
ECLIPSE_PACKAGES = {"TX": "threadx", "NX": "netxduo", "UX": "usbx", "FX": "filex", "LX": "levelx"}
SSH_PACKAGES = {"WS": "wolfssh", "WC": "wolfssl"}
PACKAGES = ECLIPSE_PACKAGES | SSH_PACKAGES


@contextmanager
def verified_zip(path, expected_sha):
    """@brief 分块核对 SHA-256，再从同一文件句柄读取 ZIP。返回的包仅在 with 块内有效。"""
    with path.open("rb") as source:
        digest = hashlib.sha256()
        for block in iter(lambda: source.read(1024 * 1024), b""):
            digest.update(block)
        require(digest.hexdigest() == expected_sha, f"原厂包摘要不符 {path} (SHA256 mismatch)")
        with zipfile.ZipFile(source) as archive:
            yield archive


@contextmanager
def package_zip(key, lock, root=ROOT):
    """@brief 按锁定来源补齐缓存，校验后交给解包或 MRS3 模板读取流程。"""
    label = lock["WCH_LABEL"] if key == "WCH" else PACKAGES[key]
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
    elif key in SSH_PACKAGES:
        require(url == f"https://codeload.github.com/wolfSSL/{label}/zip/refs/tags/" + lock[key + "_TAG"],
                f"{label} 地址与发布标签不一致")
    else:
        require(url == f"https://codeload.github.com/eclipse-threadx/{label}/zip/" + lock[key + "_TAG"],
                f"{label} 地址与发布标签不一致")
    cache = root / ".cache"
    cache.mkdir(exist_ok=True)
    archive = cache / (label + ".zip")
    # 多个工程首次并行导出时，下载和校验各自的临时文件，避免读到另一进程的半包。
    path = archive
    try:
        if not archive.exists():
            with tempfile.NamedTemporaryFile(dir=cache, prefix=label + "-", suffix=".part",
                                             delete=False) as out:
                path = Path(out.name)
                if local:
                    package = MRS_ROOT / source.path.lstrip("/")
                    require(package.is_file(), f"缺少 {package}，请设置 WCH_MRS_ROOT 指向 MRS3 的 components/WCH")
                    with package.open("rb") as src:
                        shutil.copyfileobj(src, out)
                else:
                    with urllib.request.urlopen(url, timeout=120) as src:
                        if key == "WCH" and not src.geturl().startswith("https://file.wch.cn/"):
                            raise SystemExit("Unexpected WCH download host")
                        shutil.copyfileobj(src, out)
        with verified_zip(path, lock[key + "_SHA"]) as z:
            if key != "WCH" and z.comment.decode() != lock[key + "_REV"]:
                raise SystemExit("Unexpected Git commit")
            yield z
        # Windows 要求先关闭句柄。已有其他进程完成发布时保留其校验过的缓存。
        if path != archive and not archive.exists():
            try:
                path.rename(archive)
            except FileExistsError:
                pass
    finally:
        if path != archive:
            path.unlink(missing_ok=True)


def check_storage_sources(key, archive, lock, root, *, nand=False):
    """@brief 先按官方 ZIP 核对整个源码目录，再筛选 FileX 或 LevelX 的编译单元。"""
    label = ECLIPSE_PACKAGES[key]
    prefix = label + "-" + lock[key + "_TAG"].removeprefix("v") + "/common/src/"
    src = root / "third_party" / prefix
    require(src.is_dir(), f"缺少 {src}，请先运行 python tools/fetch.py --{label}")
    expected = {name.removeprefix(prefix) for name in archive.namelist()
                if name.startswith(prefix) and name.endswith(".c")}
    actual = {p.name for p in src.glob("*.c") if p.is_file()}
    required = {"FX": {"fx_system_initialize.c", "fx_ram_driver.c"},
                "LX": {"lx_nor_flash_initialize.c", "lx_nor_flash_open.c", "lx_nor_flash_sector_write.c"}}
    require(required[key] <= expected and actual == expected,
            f"{src} 与官方源码清单不符，缺少 {sorted(expected - actual)}，多出 {sorted(actual - expected)}")
    if key == "LX":
        prefix = "lx_nand_flash_" if nand else "lx_nor_flash_"
        expected = {name for name in expected if name.startswith(prefix) and name != prefix + "simulator.c"}
        require(prefix + "open.c" in expected, f"缺少 LevelX 介质入口 {prefix}open.c")
    return {src / name for name in expected}


def filex_sources():
    """@brief 配置和导出共用本地 FileX 缓存，不下载或修改依赖。"""
    require((ROOT / ".cache/filex.zip").is_file(), "缺少 FileX 缓存，请先运行 python tools/fetch.py --filex")
    with package_zip("FX", VERSIONS) as archive:
        return check_storage_sources("FX", archive, VERSIONS, ROOT)


def levelx_sources(*, nand=False):
    """@brief 校验 LevelX 本地缓存，按需返回 NOR 或 NAND 源文件，排除上游模拟器。"""
    require((ROOT / ".cache/levelx.zip").is_file(), "缺少 LevelX 缓存，请先运行 python tools/fetch.py --levelx")
    with package_zip("LX", VERSIONS) as archive:
        return check_storage_sources("LX", archive, VERSIONS, ROOT, nand=nand)


def prepare(key, lock, root=ROOT):
    """@brief 按清单前缀解包，缺少任何一组都要报错。"""
    label = lock["WCH_LABEL"] if key == "WCH" else PACKAGES[key]
    include = tuple(lock[key + "_INCLUDE"].split(";"))
    require(all(include), f"{label}: 空的解压前缀")
    with package_zip(key, lock, root) as z:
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
        if key in ("FX", "LX"):
            check_storage_sources(key, z, lock, root)
    print(label, lock[key + "_URL"], "OK")


def main():
    """@brief 准备指定板型的 EVT、ThreadX 和选定的中间件。列出目标时不下载文件。"""
    parser = argparse.ArgumentParser(description=__doc__)
    group = parser.add_mutually_exclusive_group()
    add_target(group)
    group.add_argument("--all", action="store_true", help="按 SDK 去重，准备全部目标的依赖")
    group.add_argument("--list-targets", action="store_true", help="列出已登记板型及对应的 SDK")
    parser.add_argument("--netx", action="store_true", help="同时准备 NetX Duo 协议栈")
    parser.add_argument("--ssh", action="store_true", help="准备 NetX Duo 及可选的 wolfSSH 和 wolfSSL")
    parser.add_argument("--usbx", action="store_true", help="同时准备 USBX 设备栈")
    parser.add_argument("--filex", action="store_true", help="同时准备 FileX 文件系统")
    parser.add_argument("--levelx", action="store_true", help="同时准备 FileX 和 LevelX")
    args = parser.parse_args()
    if args.list_targets:
        for name in sorted(TARGETS):
            board = select(name)
            print(name, board.series, board.lock["WCH_LABEL"], board.lock["TX_TAG"])
        return
    board = select(args.target)
    packages = {board.sdk: board}
    if args.all:
        for item in map(select, TARGETS):
            packages.setdefault(item.sdk, item)
    for item in sorted(packages.values(), key=lambda item: item.lock["WCH_URL"]):
        prepare("WCH", item.lock)
    prepare("TX", board.lock)
    if args.netx or args.ssh:
        prepare("NX", VERSIONS)
    if args.ssh:
        for key in SSH_PACKAGES:
            prepare(key, VERSIONS)
    if args.usbx:
        prepare("UX", VERSIONS)
    if args.filex or args.levelx:
        prepare("FX", VERSIONS)
    if args.levelx:
        prepare("LX", VERSIONS)


if __name__ == "__main__":
    main()
