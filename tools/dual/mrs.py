# SPDX-License-Identifier: Apache-2.0
"""@file mrs.py
@brief 根据实际 CMake 编译清单和 CH32H417EVT-1.81 模板生成 MRS3 审阅工程。
"""
import json
import os
import re
import shutil
from pathlib import Path

from target import ROOT
from .layout import IMAGES, KERNELS, LOCK, MODES

EVT = ROOT / "third_party" / LOCK["WCH_LABEL"] / LOCK["WCH_ROOT"]
EXAMPLE = EVT / "GPIO/GPIO_Toggle"
TX = ROOT / "third_party" / ("threadx-" + LOCK["TX_TAG"].lstrip("v"))
PROJECT = "${project}/"


def rel(path, base):
    """@brief 保留相对路径，避免将开发机的绝对目录写入工程。"""
    return Path(os.path.relpath(path, base)).as_posix()


def export(directory, folder, commands, target, mode, board):
    """@brief 继承 EVT 芯片和调试设置，仅纳入此目标实际使用的源文件。"""
    core = "V5F" if IMAGES[target].index else "V3F"
    output = folder / core
    output.mkdir(parents=True, exist_ok=True)
    name = f"ThreadX_{folder.name}_{core}"
    template = "GPIO_Toggle_" + core
    raw = (EXAMPLE / core / (template + ".wvproj")).read_text("utf-8-sig")
    proj = json.loads(raw.replace(template, name))
    basic = proj["basic"]
    basic["chipInfo"]["mcu"] = board.name[:-1].upper()
    basic["chipInfo"]["description"] = f"@file {name}.wvproj @brief {LOCK['WCH_LABEL']} 双核系列适配工程。"
    basic["projectName"] = name
    if mode == 0:
        basic["kernel"]["mate"] = ""
        basic["kernel"]["debugOptions"]["dualCoreDebug"] = False
        basic["kernel"]["mergedOptions"]["mergedList"]["files"] = []
    config, = proj["buildConfig"]["configurations"]
    toolchain = "${WCH:Toolchain:GCC" + str(board.gcc) + "}"
    config["component_toolchain"] = toolchain
    proj["debugConfigurations"]["gdbCfg"]["executable"] = toolchain
    config["ccompiler"]["optimization"]["language_standard"] = "gnu11"
    config["optimization"]["level"] = "size"
    units = {target, target + "_evt"}
    if target in KERNELS:
        use_v5_kernel = core == "V5F" and any(" -DWCH_SINGLE_CSR_RESTORE" in c["command"]
                                              for c in commands)
        units.update(("threadx_v5f" if use_v5_kernel else "threadx", board.port))
    entries = [c for c in commands if any("/CMakeFiles/" + unit + ".dir/" in
               c["output"].replace("\\", "/") for unit in units)]
    sources = {Path(c["file"]).resolve() for c in entries}
    defines = sorted({d for c in entries for d in re.findall(r" -D([\w=]+)", c["command"])})
    keys = {d.split("=")[0] for d in defines}
    fp = "single" if any(re.search(r" -mabi=ilp32f\b", c["command"]) for c in entries) else "none"
    config["riscvTargetProcessor"].update(floating_point=fp, floating_point_ABI=fp,
                                         extra_compressed_extension=False, bit_extension=False,
                                         small_data_limit=0, save_restore=False)
    if not {"TX_INCLUDE_USER_DEFINE_FILE", "WCH_V3F_TIM", "WCH_V5F_TIM", f"Core_{core}"} <= keys or f"Run_Core={mode}" not in defines:
        raise ValueError(f"{target}: {defines}")
    groups = {"Core": EVT / "SRC/Core", "Debug": EVT / "SRC/Debug",
              "Startup": EVT / "SRC/Startup", "Driver": EVT / "SRC/Peripheral/src",
              "System": EXAMPLE / core / "User", "Board": ROOT / "boards" / board.series,
              "SoC": ROOT / "soc" / board.series, "Kernel": TX / "common/src",
              "RV32": TX / "ports/risc-v32/gnu/src", "Port": board.port_dir, "Context": board.arch_dir,
              "Example": ROOT / "examples" / board.series, "Tests": ROOT / "tests" / board.series,
              "CommonTests": ROOT / "tests/common",
              "Profile": ROOT / "tests" / board.series / "profile"}
    startup = directory / (target + "_startup.S")
    linked, excluded, selected = [], [], {startup}
    for label, src in groups.items():
        if not any(p.parent == src for p in sources):
            continue
        linked.append({"name": label, "location": rel(src, output)})
        for item in sorted(src.iterdir()):
            if item in sources:
                selected.add(item)
            elif item.is_dir() or item.suffix.lower() in {".c", ".s", ".cpp", ".cc"}:
                excluded.append(PROJECT + label + "/" + item.name)
    if selected != sources:
        raise ValueError(sources - selected)
    basic["linkedFolders"] = linked
    config["excludeResources"] = excluded
    includes = [ROOT / "configs" / board.series, groups["Context"], groups["Port"],
                TX / "common/inc", TX / "ports/risc-v32/common",
                groups["SoC"], groups["System"], groups["Core"], groups["Debug"], EVT / "SRC/Peripheral/inc"]
    if "WCH_PROFILE" in keys:
        includes.extend((groups["Tests"], groups["Profile"]))
    elif "WCH_ECALL_TIMING" in keys:
        includes.append(groups["Tests"])
    for kind in ("assembler", "ccompiler"):
        config[kind]["includes"]["include_paths"] = [PROJECT + "Generated"] + [
            PROJECT + rel(p, output) for p in includes]
        config[kind]["preprocessor"]["defined_symbols"] = defines
    generated = output / "Generated"
    generated.mkdir(exist_ok=True)
    shutil.copyfile(startup, generated / startup.name)
    shutil.copyfile(directory / "firmware_versions.h", generated / "firmware_versions.h")
    shutil.copyfile(directory / (target + ".ld"), generated / "layout.ld")
    for kind in ("clinker", "cpplinker"):
        config[kind]["general"]["scriptFiles"] = [PROJECT + "Generated/layout.ld"]
        if {"WCH_USER_MODE", "WCH_USER_TESTS"} <= keys:
            # 混合态回归读取硬件 MPP，并在服务返回前改写临时寄存器。普通示例和引导镜像不参与。
            options = config[kind]["miscellaneous"]
            options["other_linker_flags"] = (options["other_linker_flags"] +
                                              " -Wl,--wrap=wch_irq_dispatch,--wrap=wch_user_dispatch").strip()
    project = output / (name + ".wvproj")
    project.write_text(json.dumps(proj, indent=2, ensure_ascii=False) + "\n", encoding="utf8")
    print(target, len(selected), "sources", rel(project, ROOT))


def generate(directory, board):
    """@brief 分开生成三个模式的工程，避免一个核误用另外一种模式的宏或链接脚本。"""
    commands = json.loads((directory / "compile_commands.json").read_text(encoding="utf8"))
    sources = {Path(c["file"]) for c in commands}
    if not {board.arch_dir / "context.S", ROOT / "boards" / board.series / "boot.c"} <= sources:
        raise ValueError("旧清单仍使用原目录，请重新配置并构建后再导出")
    template = (EXAMPLE / "GPIO_Toggle.wvsln").read_text(encoding="utf-8-sig")
    groups = (("V3Only", MODES["v3f"]), ("V5Only", ("v5f_boot", *MODES["v5f"])), ("AMP", MODES["amp"]))
    for mode, (name, targets) in enumerate(groups):
        folder = directory / "mrs3" / name
        for target in targets:
            export(directory, folder, commands, target, mode, board)
        lines = [line for line in template.splitlines() if mode or not line.endswith("V5F")]
        (folder / ("ThreadX_" + name + ".wvsln")).write_text("\n".join(lines) + "\n", encoding="utf8")
