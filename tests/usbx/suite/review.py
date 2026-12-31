# SPDX-License-Identifier: Apache-2.0
"""@file review.py
@brief 从各轮原始统计复核历史判定，按速率和示例列出最近结果。不连接板卡。
"""
import json
from pathlib import Path

from . import CASES, check
from .device import instance, profile
from .run import parse, plan, validate


def read(path):
    return json.loads(path.read_bytes())


def audit(folder):
    """@brief 已标为 PASS 的记录须有完整的轮次和匹配的原始统计。"""
    folder = Path(folder)
    summary = read(folder / "summary.json")
    case, speed = summary["case"], summary["speed"]
    check(summary["status"] == "PASS", "报告未通过")
    config = profile(case, speed, (folder / "config.bin").read_bytes())
    fps = config.get("fps")
    targets = plan(case, fps, summary["profile"])
    check(summary["targets"] == targets and
          len(summary["runs"]) == len(targets), "测试未完成或轮次不匹配")
    info = summary["device"]
    check(info["instance"] == instance(case) and info["speed"] == speed and
          all(info.get(k) == v for k, v in config.items()),
          "实例、速率或端点不符")
    for i, (r, target) in enumerate(zip(summary["runs"], targets), 1):
        path = folder / f"run-{i:03}.json"
        check(read(path) == r and r["returncode"] == 0 and r["passed"] and r["target"] == target,
              f"第 {i} 轮记录不符")
        raw = parse(path.with_suffix(".log").read_text(encoding="utf-8"))
        check(raw == r["stats"], f"第 {i} 轮原始统计不符")
        validate(case, fps, target, raw)
    return summary


def table(found):
    """@brief 按总线速率和示例排表，标明实际采用的候选固件控制器。"""
    lines = ["| 总线速率 | 示例 | 控制器 | 组别 | 上游 | 通过 / 计划 | 结果 |",
             "| --- | --- | --- | --- | --- | ---: | --- |"]
    for speed in ("fs", "hs"):
        for case in CASES:
            prefix = f"| {speed.upper()} | {CASES[case][0]} |"
            if (speed, case) not in found:
                lines.append(prefix + " — | — | — | — | NOT_RUN |")
                continue
            folder, item = found[speed, case]
            if item["status"] == "PASS":
                audit(folder)
            passed = sum(r["passed"] for r in item["runs"])
            route = item.get("device", {}).get("upstream", "—")
            port = item.get("candidate", {}).get("port", "—")
            lines.append(prefix + f" {port} | {item['profile']} | {route} | "
                         f"{passed} / {len(item['targets'])} | "
                         f"[{item['status']}]({folder.name}/report.md) |")
    return lines


def matrix(directory):
    """@brief 不同候选目标分开汇总，同一组合的新失败不能被旧成功覆盖。"""
    directory.mkdir(exist_ok=True, parents=True)
    groups = {}
    for f in sorted(directory.glob("*/summary.json")):
        item = read(f)
        key = item["speed"], item["case"]
        check(key[0] in ("fs", "hs") and key[1] in CASES, f"未知的记录 {f}")
        target = item.get("candidate", {}).get("target", "")
        found = groups.setdefault(target, {})
        if key not in found or item["utc"] > found[key][1]["utc"]:
            found[key] = (f.parent, item)
    lines = ["# USBX 等时测试结果", "",
             "每项仅列最近一组。短测通过不能替代标准组。未测试的组合标为 NOT_RUN。"]
    for target in sorted(groups or [""]):
        if target or len(groups) > 1:
            title = f"候选固件目标 {target}" if target else "未指定候选固件"
            lines += ["", f"## {title}"]
        lines += ["", *table(groups.get(target, {}))]
    path = directory / "matrix.md"
    path.write_text("\n".join(lines) + "\n", encoding="utf-8")
    print(path)
