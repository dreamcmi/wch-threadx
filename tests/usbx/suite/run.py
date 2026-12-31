# SPDX-License-Identifier: Apache-2.0
"""@file run.py
@brief 每轮独立进程打开并关闭设备，保留失败进度、主机设置、描述符和逐轮判定。
"""
import json
import os
import platform
import subprocess
import sys
import time
from datetime import datetime, timezone

from . import AV, ECHO, check, digest
from .device import probe
from .firmware import candidate

# (次数, 每轮音频秒数 / 视频帧数 / 回显包数)。每次结束必须释放接口。
PROFILES = ("smoke", "standard", "long")


def plan(case, fps, profile):
    """@brief 视频按当前端点的帧率换算目标帧数。音频按秒计，回显按包计。"""
    check(profile in PROFILES, "未知测试组")
    check(case in ("audio", "loopback") or (case == "video" and fps in (1, 5, 15)),
          "示例或视频帧率不符")
    if case == "loopback":
        check(profile != "long", "回显按包校验，请用 smoke 或 standard")
        return [64] * (3 if profile == "smoke" else 10)
    unit = fps if case == "video" else 1
    if profile == "long":
        return [300 * unit]
    if profile == "smoke":
        return [10 if case == "video" else 1] * 3
    if case == "audio":
        return [60] + [1] * 5 + [300] + [1] * 3
    return [60 * fps] + [10] * 10 + [8 * fps] * 4 + [300 * fps] + [10] * 20 + [60 * fps]


def parse(raw):
    """@brief 逐行合并采集进度与末尾判定，超时时仍可保留最后一条完整统计。"""
    stats = {}
    for line in raw.splitlines():
        item = json.loads(line)
        check(isinstance(item, dict), "采集程序输出格式错误")
        stats.update(item)
    return stats


def validate(case, fps, target, s):
    """@brief 进程返回码之外独立复核数据，任何缺字段、异常或计数不一致都不能通过。"""
    if case == "loopback":
        check(s["sent"] == s["received"] == target == 64 and s["empty"] == 32
              and not any(s[k] for k in ("missing", "errors", "duplicate", "reordered")),
              "包数量、长度、状态、内容或顺序异常")
        return
    check(s.get("passed") == 1 and "error" not in s, s.get("error", "采集未完成"))
    if case == "audio":
        check(s["target"] == target * 16000 <= s["checked_samples"] and
              s["bytes"] == 2 * s["pcm_frames"] and
              s["pcm_frames"] == s["checked_samples"] + s["leading_zeros"] and
              s["requested_ms"] == 40 and s["buffer_samples"] == 640 and
              s["leading_zeros"] <= 1 and s["max_zeros"] == 1 and s["attenuation_db"] == 2,
              "音频采样数、幅度、连续零值或实际缓冲时长异常")
        check(not any(s[k] for k in ("tone_diff", "bad_samples", "position_gaps", "timestamp_errors",
                                     "silent_packets", "discontinuities", "flags")),
              "音频内容、位置或缓冲标志异常")
    elif case == "video":
        check(s["frames"] == s["good_frames"] == target and s["bytes"] == target * 38400
              and s["fps_den"] > 0 and abs(s["fps_num"] / s["fps_den"] - fps) <= 0.02
              and s["span_100ns"] > 0 and not any(s[k] for k in
                                                  ("bad_length", "bad_bytes", "non_monotonic")),
              "视频帧数、内容、帧率或时间戳异常")
    else:
        raise ValueError("未知项目")


def command(case, fps, target):
    if case == "loopback":
        return [sys.executable, str(ECHO), "--json"], 12
    if case == "audio":
        return [str(AV), "audio", str(target)], target + 15
    return [str(AV), "video", str(target), str(fps)], 16 + target // fps


def execute(case, fps, target, out):
    """@brief 设硬超时，保留未跑完时已交付的最后一条统计。无论成功与否均写日志。"""
    cmd, timeout = command(case, fps, target)
    row = dict(target=target, passed=False, utc=datetime.now(timezone.utc).isoformat())
    start = time.monotonic()
    raw, err = b"", b""
    try:
        try:
            p = subprocess.run(cmd, stdin=subprocess.DEVNULL, capture_output=True,
                               env=dict(os.environ, PYTHONUTF8="1"), timeout=timeout)
            raw, err = p.stdout, p.stderr
            row["returncode"] = p.returncode
        except subprocess.TimeoutExpired as exc:
            raw, err = exc.stdout or b"", exc.stderr or b""
            row.update(returncode=124, error=f"{timeout} 秒超时")
        stats = parse(raw.decode("utf-8"))
        row["stats"] = stats
        check(row["returncode"] == 0, stats.get("error", f"程序返回 {row['returncode']}"))
        validate(case, fps, target, stats)
        row["passed"] = True
    except (OSError, KeyError, ValueError, TypeError) as exc:
        row.setdefault("error", str(exc))
    finally:
        row["elapsed_ms"] = round((time.monotonic() - start) * 1000)
        out.with_suffix(".log").write_bytes(raw)
        if err:
            out.with_suffix(".err").write_bytes(err)
    return row


def write_report(folder, result):
    """@brief 每轮落盘。中断或未完成全部目标时不得显示通过。"""
    rows = result["runs"]
    good = sum(r["passed"] for r in rows)
    case = result["case"]
    total = len(result["targets"])
    device = result.get("device", {})
    state = result["status"]
    label, unit = {"audio": ("checked_samples", "采样点"), "video": ("good_frames", "帧"),
                   "loopback": ("received", "包")}[case]
    targets = {"audio": "秒", "video": "帧", "loopback": "包"}
    summary = [f"# USBX {case} · {result['speed'].upper()} · {state}", "",
               f"计划 {total} 轮，已执行 {len(rows)} 轮，通过 {good} 轮。",
               f"目标为 {result['profile']}。记录时间 {result['utc']}。", ""]
    if device:
        summary += [f"设备 \x60{device['instance']}\x60，连接到 \x60{device['upstream']}\x60 "
                    f"第 {device['port']} 口。", ""]
        if "fps" in device:
            summary += [f"视频按 {device['fps']} fps 检查。", ""]
    if "candidate" in result:
        image = result["candidate"]
        summary += [f"候选固件为 {image['target']} / {image['port']} / {image['name']}，"
                    f"SHA-256 为 \x60{image['sha256']}\x60。板上版本以烧录回读为准。", ""]
    if result.get("error"):
        summary += [f"停止原因为 {result['error']}。", ""]
    summary += [f"| 轮次 | 目标（{targets[case]}） | 实收（{unit}） | 耗时 ms | 判定 |",
                "| ---: | ---: | ---: | ---: | --- |"]
    for i, row in enumerate(rows, 1):
        count = row.get("stats", {}).get(label, "—")
        mark = "通过" if row["passed"] else "失败"
        summary.append(f"| [{i}](run-{i:03}.json) | {row['target']} | {count} "
                       f"| {row['elapsed_ms']} | {mark} |")
    summary.append("")
    for filename, contents in (("summary.json", json.dumps(result, ensure_ascii=False, indent=2)),
                               ("report.md", "\n".join(summary))):
        path = folder / filename
        tmp = path.with_suffix(".tmp")
        tmp.write_text(contents, encoding="utf-8")
        tmp.replace(path)


def run(args):
    """@brief 只在预检通过后启动主机程序。每次重新打开之前和整组结束时核实设备。"""
    case, speed = args.case, args.speed
    now = datetime.now(timezone.utc)
    folder = args.out.resolve() / f"{now:%Y%m%d-%H%M%S-%f}Z-{speed}-{case}"
    folder.mkdir(parents=True, exist_ok=False)
    print("报告", folder, flush=True)
    result = dict(schema=2, utc=now.isoformat(), case=case, speed=speed, profile=args.profile,
                  targets=[], status="INCOMPLETE", runs=[], os=platform.platform(),
                  python=platform.python_version())
    try:
        if args.image:
            result["candidate"] = candidate(args.image, case, speed)
        program = ECHO if case == "loopback" else AV
        check(program.is_file(), f"缺少 {program}，音视频程序可用 python tests/usbx/iso.py build 构建")
        result["tool_sha256"] = digest(program.read_bytes())
        device, config = probe(case, speed, args.route, args.wait)
        result["device"] = device
        (folder / "config.bin").write_bytes(config)
        fps = device.get("fps")
        targets = plan(case, fps, args.profile)
        result["targets"] = targets
        write_report(folder, result)
        if args.wait:
            time.sleep(2.5)  # USB 枚举早于 Windows 的媒体端点创建。
        for i, target in enumerate(targets, 1):
            if i > 1:
                time.sleep(0.6)
                check(probe(case, speed, args.route, 0) == (device, config), "连接路径或设备改变")
            print(f"第 {i}/{len(targets)} 轮，目标 {target}", flush=True)
            path = folder / f"run-{i:03}.json"
            row = execute(case, fps, target, path)
            result["runs"].append(row)
            path.write_text(json.dumps(row, ensure_ascii=False, indent=2), encoding="utf-8")
            write_report(folder, result)
            check(row["passed"], row.get("error", "未通过"))
        check(probe(case, speed, args.route, 0) == (device, config), "结束时无法确认设备和路径")
        result["status"] = "PASS"
    except (OSError, ValueError, KeyError, KeyboardInterrupt) as exc:
        result.update(status="FAIL", error=str(exc) or type(exc).__name__)
    finally:
        write_report(folder, result)
    print(result["status"], result.get("error", ""), flush=True)
    return 0 if result["status"] == "PASS" else 1
