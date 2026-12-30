# SPDX-License-Identifier: Apache-2.0
"""@file check_result.py
@brief 离线复算 ThroughputBench USB1 记录，区分标准测速、未达标、专项和无效记录。
"""
import argparse
import json
import math
from pathlib import Path
from statistics import median
import sys

DIRECTIONS = {"out": 1, "in": 2, "echo": 3}
GROUPS = {key: (key,) for key in DIRECTIONS}
GROUPS.update(both=("out", "in"), all=tuple(DIRECTIONS))
STANDARD = dict(mib=16, warmup=1, rounds=32, chunk_kib=1024, depth=8, target_mbps=360,
                no_raw=False, cdc_poll_cpu=None)


def require(ok, message):
    if not ok:
        raise ValueError(message)


def number(value):
    return type(value) in (float, int) and math.isfinite(value)


def same(value, expected):
    return number(value) and math.isclose(value, expected, rel_tol=1e-9, abs_tol=1e-9)


def audit(data, device=None, direction=None):
    """@brief 核对实测设置、每轮原始值与汇总，不修改记录，也不跳过失败轮次。"""
    require(data.get("status") in ("pass", "below_target"),
            data.get("error") or "测速未完成或缺少状态")
    require(data["protocol"] == "USB1" and data["speed"] == "high", "协议或协商速度不匹配")
    opts = data["options"]
    actual, selected = data["device"], opts["direction"]
    require(actual in ("cdc", "winusb") and opts["device"] in ("auto", actual), "接口不匹配")
    require(device is None or actual == device, "记录与待测设备不符")
    require(direction is None or selected == direction, "记录与指定方向不符")
    cases = GROUPS[selected]
    require(type(opts["no_raw"]) is bool and
            data["raw_in"] is (actual == "winusb" and not opts["no_raw"]), "RAW_IO 状态不符")
    cpu = opts.get("cdc_poll_cpu")
    require(cpu is None or (actual == "cdc" and selected == "in" and type(cpu) is int and cpu >= 0),
            "轮询参数不合法")
    for key, low, high in (("mib", 1, 64), ("warmup", 0, 100), ("rounds", 1, 1000),
                           ("chunk_kib", 4, 4096), ("depth", 1, 32)):
        require(type(opts[key]) is int and low <= opts[key] <= high, f"{key} 超出范围")
    target = opts["target_mbps"]
    require(number(target) and target >= 0 and opts["chunk_kib"] % 4 == 0, "目标或分块不合法")
    size = opts["mib"] << 20
    chunk = min(opts["chunk_kib"] << 10, size)
    depth = min(opts["depth"], (size + chunk - 1) // chunk)
    n, warm = opts["rounds"], opts["warmup"]
    rows = data["rounds"]
    require(len(rows) == (n + warm) * len(cases), "轮数不符，有缺失或重复的记录")
    require(set(data["summary"]) == set(cases), "汇总方向不符")
    differences = [f"{key}={opts.get(key)}" for key, val in STANDARD.items() if opts.get(key) != val]
    lines = [f"{data['time']}  {actual}  " + ("专项  " + ", ".join(differences)
                                              if differences else "标准参数")]
    all_passed = True
    position = 0
    for case in cases:
        rates = []
        seconds = 0
        for index in range(-warm, n):
            row = rows[position]
            position += 1
            label = f"{case} 第 {position} 条记录"
            require(row["direction"] == case and row["round"] == index + 1 and
                    row["warmup"] is (index < 0), label + " 顺序或预热标志不符")
            require(row["verified"] is True, label + " 校验未通过")
            expected_seed = 0x41700000 + DIRECTIONS[case] * 0x10000000 + index * 0x10001
            require(row["seed"] == expected_seed, label + " 种子不符")
            require(row["bytes"] == size and row["chunk_bytes"] == chunk and row["depth"] == depth,
                    label + " 载荷、请求长度或队列深度不符")
            ns = row["elapsed_ns"]
            require(type(ns) is int and ns > 0, label + " 耗时无效")
            rate = size * 8000 / ns
            require(same(row["mbps"], rate), label + " 速率与字节数、耗时不符")
            if index >= 0:
                rates.append(rate)
                seconds += ns
        mid = median(rates)
        low, high = min(rates), max(rates)
        limit = 0 if case == "echo" else target
        hits = sum(rate >= limit for rate in rates) if limit else None
        passed = mid >= limit
        summary = data["summary"][case]
        for key, val in dict(median_mbps=mid, min_mbps=low, max_mbps=high,
                             median_MBps=mid / 8, target_mbps=limit).items():
            require(same(summary[key], val), f"{case} 汇总 {key} 与复算值不符")
        # 早期 USB1 文件未保存 at_target，仍根据全部正式样本复算。
        require(summary["passed"] is passed and summary.get("at_target", hits) == hits,
                f"{case} 达标判定或轮数不符")
        all_passed &= passed
        result = f"≥{limit:g} Mbps {hits}/{n}，中位数{'达标' if passed else '未达标'}" if limit else "仅判完整性"
        lines.append(f"{case}  校验 {n}/{n}  中位 {mid:.2f} Mbps  范围 {low:.2f}～{high:.2f} Mbps"
                     f"  计时 {seconds / 1e9:.3f} s  {result}")
    require(data["status"] == ("pass" if all_passed else "below_target"), "整体状态与复算不符")
    return (3 if differences else 0 if all_passed else 2), lines


def main():
    parser = argparse.ArgumentParser(description="复核 USB1 测速记录，仅读取 JSON")
    parser.add_argument("file", type=Path)
    parser.add_argument("--device", choices=("cdc", "winusb"), help="预期接口")
    parser.add_argument("--direction", choices=GROUPS, help="预期的 --direction 参数")
    args = parser.parse_args()
    try:
        data = json.loads(args.file.read_text(encoding="utf-8-sig"))
        code, lines = audit(data, args.device, args.direction)
    except (ValueError, OSError, KeyError, TypeError, AttributeError, OverflowError) as exc:
        print(f"记录无效或未完成，{exc}", file=sys.stderr)
        return 1
    print(*lines, sep="\n")
    return code


if __name__ == "__main__":
    sys.exit(main())
