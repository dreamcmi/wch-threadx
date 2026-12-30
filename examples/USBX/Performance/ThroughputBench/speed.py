# SPDX-License-Identifier: Apache-2.0
"""@file speed.py
@brief 用相同负载和计时口径测量 H417 CDC ACM 与 WinUSB 的单向吞吐和往返回显。
"""
import argparse
from array import array
from concurrent.futures import ThreadPoolExecutor
from contextlib import ExitStack
from datetime import datetime
import json
import math
from pathlib import Path
from statistics import median
import struct
import sys
from time import perf_counter_ns

DIRECTIONS = {"out": 1, "in": 2, "echo": 3}


def message(tag, direction, size, seed):
    """@brief 16 字节小端协议帧。数据与确认帧均携带本轮标识。"""
    return bytearray(struct.pack("<4sIII", tag, DIRECTIONS[direction], size, seed))


def prime(slots, data, chunk):
    """@brief 预挂一组请求，每个槽独占连续缓冲中的一个区间。"""
    for i, slot in enumerate(slots):
        slot.submit(data, i * chunk, min(chunk, len(data) - i * chunk))


def drain(slots, data, chunk):
    """@brief 每收回一笔就补一笔，直到处理完包括尾段在内的全部有效载荷。"""
    for i, offset in enumerate(range(0, len(data), chunk)):
        slot = slots[i % len(slots)]
        slot.finish()
        next_offset = offset + len(slots) * chunk
        if next_offset < len(data):
            slot.submit(data, next_offset, min(chunk, len(data) - next_offset))


def write_stream(slots, data, chunk):
    prime(slots, data, chunk)
    drain(slots, data, chunk)


def sample(dev, opts, direction, seed, pool):
    """@brief 每轮独立握手，计入首笔提交至完成应答，数据生成与主机比较在计时区间外。"""
    size = opts.mib << 20
    chunk = min(opts.chunk_kib << 10, size)
    depth = min(opts.depth, (size + chunk - 1) // chunk)
    source = bytearray(array("I", range(seed, seed + size // 4)))
    sink = bytearray(size) if direction != "out" else None
    request = message(b"USB1", direction, size, seed)
    go = message(b"GO!1", direction, size, seed)
    ready, done = bytearray(16), bytearray(20)
    with ExitStack() as stack:
        if direction != "out":
            reads = stack.enter_context(dev.queue(False, depth))
        if direction != "in":
            writes = stack.enter_context(dev.queue(True, depth))
        dev.message(request, True)
        dev.message(ready, False)
        if ready != message(b"RDY1", direction, size, seed):
            raise IOError(f"就绪帧不符 {ready.hex()}")
        # 异常退出时先取消和回收在途请求，再恢复 WinUSB 读策略。
        with dev.raw(direction != "out" and not opts.no_raw, chunk), ExitStack() as failure:
            failure.callback(stack.close)
            if sink is not None:
                prime(reads, sink, chunk)
            start = perf_counter_ns()
            if direction == "out":
                write_stream(writes, source, chunk)
            elif direction == "in":
                dev.message(go, True)
                drain(reads, sink, chunk)
            else:
                # 独立补写，避免小请求在收满板端首块前相互等待。
                writer = pool.submit(write_stream, writes, source, chunk)
                try:
                    drain(reads, sink, chunk)
                finally:
                    writer.result()
            failure.pop_all()
        dev.message(done, False)
        elapsed = perf_counter_ns() - start
    if done[:16] != message(b"END1", direction, size, seed):
        raise IOError(f"完成帧不符 {done.hex()}")
    errors = struct.unpack_from("<I", done, 16)[0]
    if errors:
        raise IOError(f"板端发现 {errors} 个错误字")
    if sink is not None and source != sink:
        pos = next(i for i, pair in enumerate(zip(source, sink)) if pair[0] != pair[1])
        raise IOError(f"主机比对失败，首个错误偏移 {pos} B")
    return {"seed": seed, "bytes": size, "elapsed_ns": elapsed, "mbps": size * 8000 / elapsed,
            "depth": depth, "chunk_bytes": chunk, "verified": True}


def options():
    parser = argparse.ArgumentParser(description="H417 P2 高速 USB 吞吐测试，速率为十进制 Mbps")
    parser.add_argument("--device", choices=("auto", "cdc", "winusb"), default="auto")
    parser.add_argument("--direction", choices=(*DIRECTIONS, "both", "all"), default="all",
                        help="电脑视角，both 为先写再读，all 另测回显")
    parser.add_argument("--mib", type=int, default=16, help="每轮大小，1 至 64 MiB")
    parser.add_argument("--rounds", type=int, default=8)
    parser.add_argument("--warmup", type=int, default=1)
    parser.add_argument("--depth", type=int, default=8, help="每方向同时排队笔数")
    parser.add_argument("--chunk-kib", type=int, default=1024, help="每笔大小，4 至 4096 KiB")
    parser.add_argument("--no-raw", action="store_true", help="关闭 WinUSB 数据读的 RAW_IO")
    parser.add_argument("--cdc-poll-cpu", type=int, metavar="N",
                        help="只测 CDC 读取时固定到逻辑处理器 N 并轮询，会占用一个核心")
    parser.add_argument("--target-mbps", type=float, default=360.0, help="按单向中位数判定，0 不设门槛")
    parser.add_argument("--json", type=Path, help="保存每轮耗时、校验结果和汇总")
    args = parser.parse_args()
    if not (1 <= args.mib <= 64 and 1 <= args.rounds <= 1000 and 0 <= args.warmup <= 100
            and 1 <= args.depth <= 32 and 4 <= args.chunk_kib <= 4096 and args.chunk_kib % 4 == 0
            and math.isfinite(args.target_mbps) and args.target_mbps >= 0):
        parser.error("请核对参数范围，请求长度必须为 4 KiB 的整数倍")
    if args.cdc_poll_cpu is not None and (args.device != "cdc" or args.direction != "in"
                                          or args.cdc_poll_cpu < 0):
        parser.error("--cdc-poll-cpu 要求 --device cdc --direction in 和非负的处理器编号")
    return args


def main():
    """@brief 退出码 0 为通过，1 为传输或校验失败，2 为参数有误或单向未达标。"""
    args = options()
    if sys.platform != "win32":
        raise SystemExit("请在 Windows 10/11 上使用 Python 3.10 或更高版本运行")
    from windows_usb import connect

    cases = {"all": list(DIRECTIONS), "both": ["out", "in"]}.get(args.direction, [args.direction])
    report = {"time": datetime.now().astimezone().isoformat(), "protocol": "USB1",
              "options": {k: v for k, v in vars(args).items() if k != "json"},
              "rounds": [], "summary": {}, "status": "incomplete"}
    result = 0
    try:
        with connect(args.device, args.cdc_poll_cpu) as dev, ThreadPoolExecutor(1) as pool:
            report.update(device=dev.mode, speed="high", raw_in=dev.mode == "winusb" and not args.no_raw)
            print(f"H417 P2  {dev.mode}  USB High Speed  {args.mib} MiB × {args.rounds}  "
                  f"队列 {args.depth}  请求 {args.chunk_kib} KiB", flush=True)
            if args.cdc_poll_cpu is not None:
                print(f"CDC 单口读取对照，逻辑处理器 {args.cdc_poll_cpu} 轮询等待", flush=True)
            for direction in cases:
                rates = []
                for i in range(-args.warmup, args.rounds):
                    # 方向和轮次共同确定种子，两种接口使用相同内容且区间不越过 UINT32。
                    seed = (0x41700000 + DIRECTIONS[direction] * 0x10000000 + i * 0x10001)
                    row = {"direction": direction, "round": i + 1, "warmup": i < 0, "verified": False}
                    report["rounds"].append(row)
                    row.update(sample(dev, args, direction, seed, pool))
                    label = "预热" if i < 0 else str(i + 1)
                    print(f"{direction:4} {label:>4}  {row['mbps']:7.2f} Mbps  校验通过", flush=True)
                    if i >= 0:
                        rates.append(row["mbps"])
                mid = median(rates)
                threshold = args.target_mbps if direction != "echo" else 0
                if mid < threshold:
                    result = 2
                hits = sum(speed >= threshold for speed in rates)
                report["summary"][direction] = dict(median_mbps=mid, min_mbps=min(rates),
                                                     max_mbps=max(rates), median_MBps=mid / 8,
                                                     target_mbps=threshold, passed=mid >= threshold,
                                                     at_target=hits if threshold else None)
                mark = "未达标" if mid < threshold else "通过"
                if threshold:
                    mark += f"（{hits}/{len(rates)} 轮 ≥ {threshold:g} Mbps）"
                print(f"{direction:4} 中位 {mid:.2f} Mbps ({mid/8:.2f} MB/s)，"
                      f"范围 {min(rates):.2f}～{max(rates):.2f} Mbps  {mark}", flush=True)
            report["status"] = "below_target" if result else "pass"
    except (OSError, ValueError, RuntimeError) as exc:
        report.update(status="error", error=str(exc))
        print(f"测试终止，{exc}", file=sys.stderr)
        result = 1
    finally:
        if args.json:
            args.json.write_text(json.dumps(report, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    return result


if __name__ == "__main__":
    # 打包后的解释器未必继承 PYTHONUTF8。重定向日志统一用 UTF-8。
    for stream in (sys.stdout, sys.stderr):
        if not stream.isatty():
            stream.reconfigure(encoding="utf-8")
    sys.exit(main())
