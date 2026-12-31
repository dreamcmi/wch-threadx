# SPDX-License-Identifier: Apache-2.0
"""@file test_suite.py
@brief 无硬件的正反例。防止错口、重复包、首段补零、超时和未完成轮次误判通过。
"""
import contextlib
import importlib.util
import io
import json
import struct
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from suite import CASES, ECHO, digest
from suite import device, firmware, review, run

spec = importlib.util.spec_from_file_location("echo", ECHO)
echo = importlib.util.module_from_spec(spec)
spec.loader.exec_module(echo)


def descriptor(case, speed):
    """手工生成一组预期接口，检查解析和测试配置是否一致。"""
    ep = {
        ("loopback", "fs"): [(2, 64, 1), (129, 64, 1)],
        ("loopback", "hs"): [(2, 64, 4), (129, 64, 4)],
        ("audio", "fs"): [(129, 64, 1)], ("audio", "hs"): [(129, 64, 4)],
        ("video", "fs"): [(131, 256, 1)], ("video", "hs"): [(129, 512, 3)],
    }[case, speed]
    interface = 0 if case == "loopback" else 1
    data = bytes([9, 4, interface, 1, len(ep), 0, 0, 0, 0])
    for address, size, interval in ep:
        data += struct.pack("<BBBBHB", 7, 5, address, 1, size, interval)
    return struct.pack("<BBHBBBBB", 9, 2, len(data)+9, 1, 1, 0, 128, 50) + data


class DescriptorTests(unittest.TestCase):
    def test_video_fs_variants(self):
        for ep, size, fps in ((131, 64, 1), (131, 256, 5), (129, 256, 5), (129, 64, None)):
            cfg = bytearray(descriptor("video", "fs"))
            cfg[-5] = ep
            struct.pack_into("<H", cfg, len(cfg)-3, size)
            with self.subTest(ep=ep, size=size):
                if fps:
                    self.assertEqual(device.profile("video", "fs", cfg)["fps"], fps)
                else:
                    with self.assertRaises(ValueError):
                        device.profile("video", "fs", cfg)
                with self.assertRaises(ValueError):
                    device.profile("video", "hs", cfg)

    def test_six_combinations(self):
        for case in CASES:
            for speed in ("fs", "hs"):
                with self.subTest(case=case, speed=speed):
                    cfg = descriptor(case, speed)
                    parsed = device.profile(case, speed, cfg)
                    self.assertEqual(len(parsed["endpoints"]), 2 if case == "loopback" else 1)
                    with self.assertRaises(ValueError):
                        device.profile(case, "hs" if speed == "fs" else "fs", cfg)

    def test_truncated_and_illegal_descriptor(self):
        good = descriptor("audio", "hs")
        for broken in (b"", good[:-1], good[:9]+b"\0"+good[10:],
                       good[:-2]+b"\x08\x04", good[:10]+b"\x07"+good[11:]):
            with self.assertRaises(ValueError):
                device.descriptors(broken)

    def test_wrong_speed_pid_interface_or_alt(self):
        raw = bytearray(35)
        struct.pack_into("<HH", raw, 12, 0x1a86, 0xfe30)
        raw[22:24] = b"\x01\x02"
        raw[31] = 1
        good = descriptor("audio", "hs")
        route = ("ROOT_HUB30", 4)
        ok = device.validate("audio", "hs", route, raw, good)
        self.assertEqual(ok["route"], "direct")
        for offset in (12, 14, 22, 23, 31):
            damaged = bytearray(raw)
            damaged[offset] ^= 1
            with self.assertRaises(ValueError):
                device.validate("audio", "hs", route, damaged, good)
        for offset in (11, 12, 20, 21, 22, 24):
            cfg = bytearray(good)
            cfg[offset] ^= 1
            with self.assertRaises(ValueError):
                device.validate("audio", "hs", route, raw, cfg)

    def test_route_required(self):
        with patch("suite.device.read_device", return_value=({"route": "direct"}, b"")):
            with self.assertRaises(ValueError):
                device.probe("audio", "hs", "hub")


class EchoTests(unittest.TestCase):
    def test_identity_and_command(self):
        self.assertEqual(device.instance("loopback"), echo.INSTANCE)
        self.assertEqual(run.command("loopback", None, 64)[0][1:], [str(ECHO), "--json"])

    def test_contiguous_or_segmented_offsets(self):
        expected = [bytes([x])*64 for x in range(64)]
        for group in (96, 50, 32, 48):
            for fault in (None, "missing", "short", "offset", "status", "contents",
                          "duplicate", "order", "empty_status"):
                with self.subTest(group=group, fault=fault):
                    data = bytearray(16*64) + bytearray(b"".join(expected)) + bytearray(16*64)
                    packets = (echo.Packet * 96)()
                    for n, packet in enumerate(packets):
                        packet.Offset = (n % group)*64
                        packet.Length = 64 if 16 <= n < 80 else 0
                    if fault == "missing":
                        packets[16].Length = 0
                    if fault == "short":
                        packets[21].Length = 63
                    if fault == "offset":
                        packets[30].Offset += 64
                    if fault == "status":
                        packets[22].Status = 1
                    if fault == "contents":
                        data[33*64+1] ^= 2
                    if fault == "duplicate":
                        data[30*64:31*64] = expected[15]
                    if fault == "order":
                        data[30*64:32*64] = expected[15]+expected[14]
                    if fault == "empty_status":
                        packets[81].Status = 1
                    out = io.StringIO()
                    with contextlib.redirect_stdout(out):
                        passed = echo.verify(expected, data, packets, as_json=True)
                    self.assertEqual(passed, fault is None)
                    info = run.parse(out.getvalue())
                    if fault is None:
                        run.validate("loopback", None, 64, info)
                    else:
                        with self.assertRaises(ValueError):
                            run.validate("loopback", None, 64, info)


class PolicyTests(unittest.TestCase):
    def test_audio_flags_and_wave(self):
        good = dict(passed=1, target=16000, checked_samples=16639, pcm_frames=16640,
                    bytes=33280, buffer_samples=640, requested_ms=40, leading_zeros=1,
                    max_zeros=1, attenuation_db=2, tone_diff=0, bad_samples=0, position_gaps=0,
                    timestamp_errors=0, silent_packets=0, discontinuities=0, flags=0)
        run.validate("audio", None, 1, good)
        for k in good:
            with self.subTest(field=k), self.assertRaises(ValueError):
                run.validate("audio", None, 1, {**good, k: good[k]+1})

    def test_video_counts_and_timestamps(self):
        good = dict(passed=1, frames=10, good_frames=10, bytes=384000, fps_num=15, fps_den=1,
                    bad_length=0, bad_bytes=0, span_100ns=6000000, non_monotonic=0)
        run.validate("video", 15, 10, good)
        with self.assertRaises(ValueError):
            run.validate("video", 5, 10, good)
        for key in good:
            with self.subTest(field=key), self.assertRaises(ValueError):
                run.validate("video", 15, 10, {**good, key: 0 if good[key] else 1})

    def test_standard_plans(self):
        self.assertEqual(sum(run.plan("video", 15, "standard")), 7080)
        self.assertEqual(len(run.plan("video", 15, "standard")), 37)
        self.assertEqual(sum(run.plan("loopback", None, "standard")), 640)
        self.assertEqual(sum(run.plan("audio", None, "standard")), 368)
        self.assertEqual(run.plan("video", 5, "long"), [1500])
        self.assertEqual(run.plan("video", 1, "long"), [300])
        self.assertEqual(run.command("video", 1, 300)[1], 316)
        with self.assertRaises(ValueError):
            run.plan("video", None, "smoke")
        with self.assertRaises(ValueError):
            run.plan("loopback", None, "long")

    def test_partial_output_is_not_success(self):
        with tempfile.TemporaryDirectory() as temp:
            error = subprocess.TimeoutExpired(["test"], 20, output=b'{"frames":55}\n')
            with patch("suite.run.subprocess.run", side_effect=error):
                row = run.execute("video", 15, 120, Path(temp)/"run.json")
            self.assertEqual(row["returncode"], 124)
            self.assertEqual(row["stats"]["frames"], 55)
            self.assertFalse(row["passed"])

    def test_preflight_error_stops_before_capture(self):
        with tempfile.TemporaryDirectory() as temp:
            args = SimpleNamespace(out=Path(temp), case="loopback", speed="hs", image=None,
                                   profile="smoke", route="any", wait=0)
            with patch("suite.run.probe", side_effect=ValueError("测试拒绝错口")), \
                 patch("suite.run.execute") as execute, contextlib.redirect_stdout(io.StringIO()):
                self.assertEqual(run.run(args), 1)
                execute.assert_not_called()
            result = json.loads(next(args.out.glob("*/summary.json")).read_bytes())
            self.assertEqual((result["status"], result["runs"]), ("FAIL", []))
            self.assertIn("错口", result["error"])

    def test_separate_candidate_targets(self):
        with tempfile.TemporaryDirectory() as temp, contextlib.redirect_stdout(io.StringIO()):
            directory = Path(temp)
            for target in ("one", "two"):
                folder = directory / target
                folder.mkdir()
                data = dict(case="video", speed="fs", utc="2026-01-01", profile="smoke",
                            candidate=dict(target=target, port="fs"), runs=[], targets=[],
                            status="FAIL")
                (folder / "summary.json").write_text(json.dumps(data))
            review.matrix(directory)
            text = (directory / "matrix.md").read_text(encoding="utf-8")
            self.assertIn("(one/report.md)", text)
            self.assertIn("(two/report.md)", text)
            self.assertEqual(text.count("[FAIL]"), 2)

    def test_evidence_and_latest_failure(self):
        """原始统计变化必须阻止复核通过。新失败不能被历史通过覆盖。"""
        with tempfile.TemporaryDirectory() as temp, contextlib.redirect_stdout(io.StringIO()):
            directory = Path(temp)
            args = SimpleNamespace(out=directory, case="loopback", speed="fs", image=None,
                                   profile="smoke", route="any", wait=0)
            text = json.dumps(dict(sent=64, received=64, missing=0, errors=0, duplicate=0,
                                   reordered=0, empty=32))
            result = subprocess.CompletedProcess([], 0, text.encode(), b"")
            data = descriptor("loopback", "fs")
            info = dict(instance=device.instance("loopback"), speed="fs", upstream="ROOT_HUB30",
                        route="direct", port=1, **device.profile("loopback", "fs", data))
            with patch("suite.run.probe", return_value=(info, data)), \
                 patch("suite.run.time.sleep"), patch("suite.run.platform.platform", return_value="test"), \
                 patch("suite.run.subprocess.run", return_value=result):
                self.assertEqual(run.run(args), 0)
            folder = next(directory.glob("*/summary.json")).parent
            self.assertEqual(review.audit(folder)["status"], "PASS")
            (folder/"run-001.log").write_text(text.replace('"missing": 0', '"missing": 1'),
                                             encoding="utf-8")
            with self.assertRaises(ValueError):
                review.audit(folder)
            with patch("suite.run.probe", side_effect=ValueError("断开")):
                self.assertEqual(run.run(args), 1)
            review.matrix(directory)
            table = (directory/"matrix.md").read_text(encoding="utf-8")
            self.assertIn("[FAIL]", table)
            self.assertNotIn("[PASS]", table)


class FirmwareTests(unittest.TestCase):
    def test_controller_options(self):
        """按仓库实际清单检查每个端口开关，禁止跨控制器混用构建目录。"""
        catalog = firmware.target.CATALOG
        directories = set()
        for name in catalog["usbx_iso"]:
            board, ports = firmware.select(name, "all")
            self.assertEqual(set(board.iso_ports), {firmware.PORTS[p].upper() for p in ports})
            self.assertEqual("usbd" in ports, name in (catalog["usbx_usbd"]["optional"] +
                                                        catalog["usbx_usbd"]["only"]))
            self.assertEqual("fs2" in ports, name in catalog["usbx_fs2"])
            self.assertEqual("hs2" in ports, name in catalog["usbx_hs2"])
            if name in catalog["usbx_usbd"]["only"]:
                with self.assertRaises(ValueError):
                    firmware.select(name, "fs")
            for port in ports:
                for case in CASES:
                    cmd = firmware.configure(board, port, case)
                    self.assertIn("-DWCH_TARGET=" + name, cmd)
                    self.assertIn("-DWCH_USBX_PORT=" + firmware.PORTS[port].upper(), cmd)
                    if port not in ("fs", "hs"):
                        self.assertIn("-DWCH_USBX_" + port.upper() + "=ON", cmd)
                    self.assertNotIn(cmd[4], directories)
                    directories.add(cmd[4])

    def test_candidate_file_and_case(self):
        with tempfile.TemporaryDirectory() as temp:
            path = Path(temp) / "test.bin"
            path.write_bytes(b"example")
            name = next(iter(firmware.target.CATALOG["usbx_iso"]))
            board, ports = firmware.select(name, "all")
            port = ports[0]
            record = dict(target=dict(target=board.name), case="audio", name=path.name,
                          port=port, speed=firmware.PORTS[port], sha256=digest(b"example"))
            path.with_name("iso-manifest.json").write_text(json.dumps(dict(image=record)))
            self.assertEqual(firmware.candidate(path, "audio", "fs")["target"], name)
            with self.assertRaises(ValueError):
                firmware.candidate(path, "video", "fs")
            path.write_bytes(b"modified")
            with self.assertRaises(ValueError):
                firmware.candidate(path, "audio", "fs")


if __name__ == "__main__":
    unittest.main()
