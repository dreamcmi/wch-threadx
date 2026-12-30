# SPDX-License-Identifier: Apache-2.0
"""@file assistant_gui.py
@brief Windows 七路 WinUSB 调试助手。界面只负责显示，设备读写和文件发送在后台执行。
"""
import tkinter as tk
from collections import deque
from concurrent.futures import ThreadPoolExecutor
from contextlib import suppress
from datetime import datetime
from pathlib import Path
from threading import Event
from time import monotonic
from tkinter import filedialog, messagebox, ttk

from winusb_serial import CHANNELS, Serial

BG, WHITE, INK, MUTED = "#eef2f6", "#ffffff", "#14283d", "#53677e"
TEAL, BLUE, PALE = "#007b71", "#1358bc", "#dceafe"
FONT = "Microsoft YaHei UI"
MONO = "Consolas"
LIMIT = 1024 * 1024
HISTORY_LIMIT = 300


def label(parent, text="", size=10, fg=INK, bg=None, bold=False, **kwargs):
    return tk.Label(parent, text=text, font=(FONT, size, "bold" if bold else "normal"),
                    bg=bg or parent["bg"], fg=fg, **kwargs)


def button(parent, text, action, color=PALE, fg=BLUE, **kwargs):
    return tk.Button(parent, text=text, command=action, bg=color, fg=fg, relief="flat",
                     activebackground="#bdd6f8", activeforeground=INK, cursor="hand2",
                     font=(FONT, 10, "bold"), padx=12, pady=5, bd=0, **kwargs)


class Lane:
    """@brief 每路各自保存编辑区、定时任务和最近收发记录，切换选中项不关通道。"""

    def __init__(self, number):
        self.n = number
        self.port = self.closing_port = self.job = None
        self.cancel = Event()
        self.dtr, self.rts = tk.BooleanVar(value=True), tk.BooleanVar()
        self.baud = tk.StringVar(value="115200")
        self.fmt = tk.StringVar(value="8N1")
        self.applied = (self.baud.get(), self.fmt.get())
        self.hex_tx, self.hex_rx = tk.BooleanVar(), tk.BooleanVar()
        self.repeat, self.interval = tk.BooleanVar(), tk.StringVar(value="1000")
        self.auto = tk.BooleanVar(value=True)
        self.draft = f"Hello, CH{number}"
        self.retry = self.due = 0
        self.history = deque(maxlen=HISTORY_LIMIT)
        self.reset()
        self.message = "准备就绪"

    def reset(self):
        self.history.clear()
        self.log = {"RX": bytearray(), "TX": bytearray()}
        self.rx = self.tx = self.prev_rx = self.prev_tx = 0
        self.rate = (0, 0)

    def coding(self):
        bits, parity, stop = self.fmt.get()
        try:
            baud = int(self.baud.get())
        except ValueError:
            raise ValueError("波特率请输入整数。") from None
        return baud, int(bits), "NOEMS".index(parity), 2 if stop == "2" else 0

    def payload(self):
        return bytes.fromhex(self.draft) if self.hex_tx.get() else self.draft.encode("utf-8")


class App:
    def __init__(self, root):
        self.root = root
        root.title("WinUsbSerial  ·  七路调试助手")
        root.geometry("1070x720")
        root.minsize(960, 630)
        root.configure(bg=BG)
        root.option_add("*TCombobox*Listbox.font", (FONT, 10))
        self.lanes = [Lane(i) for i in CHANNELS]
        self.pool = ThreadPoolExecutor(len(self.lanes), "send")
        self.lane = self.lanes[0]
        self.last = monotonic()
        self.closing = False
        bar = tk.Frame(root, bg=INK, padx=22, pady=13)
        bar.pack(fill="x")
        label(bar, "WinUsbSerial", 16, WHITE, bold=True).pack(side="left")
        label(bar, "  /   七路调试助手", 11, "#afc4d9").pack(side="left")
        self.summary = label(bar, size=10, fg="#9feadb")
        self.summary.pack(side="right")
        box = tk.Frame(root, bg=BG)
        box.pack(fill="both", expand=True, padx=16, pady=14)
        nav = tk.Frame(box, bg=WHITE, width=195, padx=9, pady=8)
        nav.pack(side="left", fill="y", padx=(0, 14))
        nav.pack_propagate(False)
        label(nav, "通道", 11, bold=True).pack(anchor="w", padx=9, pady=(0, 6))
        for s in self.lanes:
            row = tk.Frame(nav, cursor="hand2", padx=10, pady=7)
            row.pack(fill="x", pady=2)
            s.title = label(row, bold=True)
            s.detail = label(row, size=9, fg=MUTED)
            s.title.pack(anchor="w")
            s.detail.pack(anchor="w")
            for widget in (row, s.title, s.detail):
                widget.bind("<Button-1>", lambda e, lane=s: self.select(lane))
        button(nav, "全部打开", self.open_all).pack(side="bottom", fill="x", pady=4)
        button(nav, "全部关闭", self.close_all, BG, MUTED).pack(side="bottom", fill="x")
        main = tk.Frame(box, bg=BG)
        main.pack(side="left", fill="both", expand=True)
        config = tk.Frame(main, bg=WHITE, padx=14, pady=10)
        config.pack(fill="x")
        self.heading = label(config, size=13, bold=True)
        self.heading.pack(side="left", padx=(0, 10))
        self.baud = ttk.Combobox(config, width=9, font=(MONO, 11),
                                 values=[9600, 57600, 115200, 460800, 921600, 3000000])
        self.fmt = ttk.Combobox(config, width=5, font=(MONO, 11), state="readonly",
                                values=["8N1", "8N2", "8E1", "8O1", "7E1", "7O1"])
        for w in (self.baud, self.fmt):
            w.pack(side="left", padx=3)
            w.bind("<<ComboboxSelected>>", self.settings)
            w.bind("<Return>", self.settings)
        self.dtr = self.check(config, "DTR 回显", self.settings)
        self.rts = self.check(config, "RTS", self.settings)
        self.connect = button(config, "", self.toggle)
        self.connect.pack(side="right")
        self.auto = self.check(config, "重连", side="right")
        metrics = tk.Frame(main, bg=WHITE, padx=14, pady=6)
        metrics.pack(fill="x", pady=(2, 9))
        self.stats = label(metrics, fg=TEAL, size=10, bold=True)
        self.stats.pack(side="left")
        button(metrics, "清空", self.clear, BG, MUTED).pack(side="right")
        button(metrics, "保存 RX / TX", self.save, BG, MUTED).pack(side="right", padx=6)
        self.hex_rx = self.check(metrics, "HEX", self.redraw, "right")
        bottom = tk.Frame(main, bg=WHITE, padx=12, pady=10)
        bottom.pack(side="bottom", fill="x", pady=(10, 0))
        options = tk.Frame(bottom, bg=WHITE)
        options.pack(fill="x", side="bottom", pady=(8, 0))
        self.hex_tx = self.check(options, "HEX 发送")
        self.repeat = self.check(options, "定时发送", self.timer)
        self.interval = ttk.Entry(options, width=7, font=(MONO, 11))
        self.interval.pack(side="left")
        label(options, "ms", fg=MUTED).pack(side="left", padx=(4, 10))
        button(options, "发送文件", self.file).pack(side="left")
        self.send_button = button(options, "发 送   Ctrl+Enter", self.send, TEAL, WHITE)
        self.send_button.pack(side="right")
        self.editor = tk.Text(bottom, height=3, bg="#f3f6fa", fg=INK, font=(MONO, 12),
                              padx=9, pady=8, relief="flat", undo=True, wrap="char")
        self.editor.pack(fill="x")
        self.editor.bind("<Control-Return>", lambda e: (self.send(), "break")[1])
        self.note = label(main, fg=MUTED, anchor="w", justify="left", wraplength=720)
        self.note.pack(side="bottom", fill="x", pady=(5, 0))
        self.view = tk.Text(main, bg="#102236", fg="#dceafa", font=(MONO, 11), padx=14, pady=12,
                            wrap="char", state="disabled", relief="flat", height=5)
        scroll = ttk.Scrollbar(main, command=self.view.yview)
        self.view.configure(yscrollcommand=scroll.set)
        scroll.pack(side="right", fill="y")
        self.view.pack(fill="both", expand=True)
        for tag, c in (("RX", "#65e4c6"), ("TX", "#ffc486"), ("stamp", "#94acc6")):
            self.view.tag_configure(tag, foreground=c)
        self.select(self.lane, True)
        self.refresh()
        root.protocol("WM_DELETE_WINDOW", self.shutdown)

    def check(self, parent, text, action=None, side="left"):
        w = tk.Checkbutton(parent, text=text, command=action, font=(FONT, 10), fg=INK,
                           bg=WHITE, activebackground=WHITE, cursor="hand2")
        w.pack(side=side, padx=3)
        return w

    def select(self, s, first=False):
        if not first:
            self.lane.draft = self.editor.get("1.0", "end-1c")
        self.lane = s
        self.heading.config(text=f"CH {s.n:02}")
        for key in ("baud", "fmt", "interval"):
            getattr(self, key).configure(textvariable=getattr(s, key))
        for key in ("dtr", "rts", "auto", "repeat", "hex_tx", "hex_rx"):
            getattr(self, key).configure(variable=getattr(s, key))
        self.editor.delete("1.0", "end")
        self.editor.insert("1.0", s.draft)
        self.editor.edit_reset()
        self.redraw()
        self.indicators()

    def settings(self, event=None):
        """@brief 下拉框和回车只更新线路参数，勾选控制线不提交编辑中的波特率。"""
        s = self.lane
        if not s.port:
            return
        try:
            if s.job and not s.job.done():
                raise ValueError("本路发送中，请等本次发送完成再应用设置。")
            if event is not None:
                s.port.configure(*s.coding())
                s.applied = (s.baud.get(), s.fmt.get())
                s.message = "参数已更新。波特率不限制 USB 速度。"
            else:
                s.port.set_lines(s.dtr.get(), s.rts.get())
                s.message = "控制线已更新。DTR 切换时清除在途回显。"
        except ValueError as e:
            if event is not None:
                s.baud.set(s.applied[0])
                s.fmt.set(s.applied[1])
            s.dtr.set(s.port.dtr)
            s.rts.set(s.port.rts)
            s.message = str(e)
        except OSError as e:
            self.lost(s, e)

    def open(self, s):
        if s.port or s.job:
            return
        try:
            baud, bits, parity, stop = s.coding()
            s.port = Serial(s.n, timeout=0, baudrate=baud, bits=bits, parity=parity, stop=stop,
                            dtr=s.dtr.get(), rts=s.rts.get())
            s.applied = (s.baud.get(), s.fmt.get())
            s.message = "已打开。接收和发送各保留最近 1 MiB，窗口显示最近的收发片段。"
            s.retry = 0
        except ValueError as e:
            self.close(s)
            s.message = f"请检查 CH{s.n} 的参数。{e}"
        except OSError as e:
            self.close(s)
            s.message = f"无法打开 CH{s.n}，请检查 P2 和设备占用。{e}"
            if s.auto.get():
                s.retry = monotonic() + 2

    def close(self, s):
        """@brief 先停止派发，等当前分块写完再释放。其他通道仍可刷新和收发。"""
        s.retry = 0
        s.repeat.set(False)
        if s.port:
            s.closing_port, s.port = s.port, None
        if s.job:
            s.cancel.set()
        else:
            self.finish_close(s)
        s.message = "通道已关闭"

    @staticmethod
    def finish_close(s):
        if s.closing_port:
            # 断线时控制请求也可能失败，Serial.close 已在 finally 中释放本地资源。
            with suppress(OSError):
                s.closing_port.close()
            s.closing_port = None

    def lost(self, s, error):
        self.close(s)
        s.message = f"连接中断或传输失败。{error}"
        if s.auto.get() and not self.closing:
            s.retry = monotonic() + 2

    def open_all(self):
        for s in self.lanes:
            self.open(s)

    def close_all(self):
        for s in self.lanes:
            self.close(s)

    def toggle(self):
        s = self.lane
        if s.port or s.retry:
            self.close(s)
        else:
            self.open(s)
        self.indicators()

    def record(self, s, tag, data, length=None):
        length = len(data) if length is None else length
        if tag == "RX":
            s.rx += length
        else:
            s.tx += length
        block = s.log[tag]
        block.extend(data[-LIMIT:])
        if len(block) > LIMIT:
            del block[:-LIMIT]
        row = (datetime.now().strftime("%H:%M:%S.%f")[:-3], tag, length, data[:256])
        s.history.append(row)
        if self.lane == s:
            self.draw(row)

    def draw(self, row):
        stamp, tag, length, data = row
        if self.lane.hex_rx.get():
            text = data.hex(" ").upper()
        else:
            text = data.decode("utf-8", "replace").replace("\x00", r"\0").replace("\r", r"\r")
        if len(data) != length:
            text += f"  …  ({length:,} B)"
        v = self.view
        follow = v.yview()[1] >= .995
        v.configure(state="normal")
        if len(self.row_lines) == HISTORY_LIMIT:
            v.delete("1.0", f"{1 + self.row_lines.popleft()}.0")
        self.row_lines.append(1 + text.count("\n"))
        v.insert("end", f"{stamp}  ", "stamp")
        v.insert("end", f"{tag}  ", tag)
        v.insert("end", text + "\n")
        if follow:
            v.see("end")
        v.configure(state="disabled")

    def redraw(self):
        self.row_lines = deque()
        self.view.configure(state="normal")
        self.view.delete("1.0", "end")
        self.view.configure(state="disabled")
        for row in self.lane.history:
            self.draw(row)
        self.view.see("end")

    def clear(self):
        self.lane.reset()
        self.redraw()

    def save(self):
        s = self.lane
        name = filedialog.asksaveasfilename(initialfile=f"CH{s.n}-RX.bin",
                                            defaultextension=".bin", title="保存接收数据")
        if not name:
            return
        try:
            path = Path(name)
            tx = path.with_name(path.stem + "-sent.bin")
            if tx.exists() and not messagebox.askyesno("发送记录", f"覆盖 {tx.name}？"):
                return
            path.write_bytes(s.log["RX"])
            tx.write_bytes(s.log["TX"])
            s.message = f"已保存 {path.name} 和 {tx.name}，每个方向最多 1 MiB。"
        except OSError as error:
            s.message = str(error)

    @staticmethod
    def transfer(port, data, filename, cancel):
        """@brief 关闭只等待正在发送的分块，不把旧任务带入下一次打开。"""
        if cancel.is_set():
            return
        if filename is None:
            count = port.write(data)
            return data, count
        tail = bytearray()
        count = 0
        with open(filename, "rb") as f:
            while block := f.read(65536):
                if cancel.is_set():
                    return
                count += port.write(block)
                tail.extend(block)
                if len(tail) > LIMIT:
                    del tail[:-LIMIT]
        return bytes(tail), count

    def enqueue(self, s, filename=None):
        if not s.port:
            s.message = "请先打开本路。"
            s.repeat.set(False)
            return
        if s.job:
            s.message = "本路正在发送。"
            return
        try:
            if s is self.lane:
                s.draft = self.editor.get("1.0", "end-1c")
            data = None if filename else s.payload()
            if not filename and not data:
                raise ValueError("发送内容为空")
            s.cancel.clear()
            s.job = self.pool.submit(self.transfer, s.port, data, filename, s.cancel)
            s.message = "发送中…"
        except ValueError as error:
            s.message = f"检查输入，HEX 格式示例为 00 41 0D FF。{error}"
            s.repeat.set(False)

    def file(self):
        s = self.lane
        name = filedialog.askopenfilename(title="按原始字节发送文件")
        if name:
            s.repeat.set(False)
            self.enqueue(s, name)

    def send(self):
        self.enqueue(self.lane)

    def timer(self):
        self.lane.due = 0

    def indicators(self):
        s = self.lane
        for p in self.lanes:
            bg = PALE if p is s else WHITE
            state = "关闭中" if p.closing_port else "重连中" if p.retry else "未打开"
            if p.port:
                state = "DTR 开" if p.port.dtr else "DTR 关"
            p.title.master.config(bg=bg)
            p.title.config(text=f"CH {p.n:02}    {state}", bg=bg, fg=TEAL if p.port else MUTED)
            p.detail.config(text=f"RX {p.rx:,} B" if p.port else f"0{p.n}  →  8{p.n}", bg=bg)
        opened = sum(bool(x.port) for x in self.lanes)
        self.summary.config(text=f"WCHSER0701     ·     已打开  {opened} / {len(self.lanes)}")
        action = "关闭" if s.port else "停止重连" if s.retry else "打开"
        self.connect.config(text="关闭中" if s.closing_port else action,
                            state="disabled" if s.closing_port else "normal",
                            bg=PALE if s.port or s.retry else BLUE,
                            fg=BLUE if s.port or s.retry else WHITE)
        self.stats.config(text=f"RX  {s.rx:,} B   ·   {s.rate[0]:.1f} KiB/s       "
                               f"TX  {s.tx:,} B   ·   {s.rate[1]:.1f} KiB/s")
        self.note.config(text="正在结束本次发送…" if s.closing_port else s.message)
        self.send_button.config(state="normal" if s.port and not s.job else "disabled")

    def finish_send(self, s):
        """@brief 旧会话已关闭时只回收资源，忽略迟到的成功或失败通知。"""
        job, s.job = s.job, None
        if s.closing_port:
            self.finish_close(s)
            return
        try:
            data, length = job.result()
            self.record(s, "TX", data, length)
            s.message = f"发送完成，共 {length:,} 字节。"
        except (OSError, ValueError) as error:
            s.repeat.set(False)
            s.message = f"发送失败，未自动重发。{error}"

    def refresh(self):
        now = monotonic()
        for s in self.lanes:
            if s.job and s.job.done():
                self.finish_send(s)
            if s.retry and not s.auto.get():
                s.retry = 0
            if s.retry and now >= s.retry:
                self.open(s)
            # 关闭时也要取走已回显的数据，否则满缓存可能阻塞最后一次写入。
            port = s.port or s.closing_port
            if port:
                try:
                    n = port.in_waiting
                    if n:
                        data = port.read(n)
                        if s.port:
                            self.record(s, "RX", data)
                except OSError as error:
                    if s.port:
                        self.lost(s, error)
            if s.repeat.get() and now >= s.due and not s.job:
                try:
                    period = int(s.interval.get())
                    if period < 50:
                        raise ValueError()
                    s.due = now + period / 1000
                    self.enqueue(s)
                except (ValueError, OverflowError):
                    s.repeat.set(False)
                    s.message = "定时间隔至少为 50 ms，请输入整数。"
            if now - self.last >= 1:
                elapsed = (now - self.last) * 1024
                s.rate = ((s.rx - s.prev_rx) / elapsed, (s.tx - s.prev_tx) / elapsed)
                s.prev_rx, s.prev_tx = s.rx, s.tx
        if now - self.last >= 1:
            self.last = now
        self.indicators()
        self.root.after(35, self.refresh)

    def shutdown(self):
        self.closing = True
        self.close_all()
        self.pool.shutdown(wait=True, cancel_futures=True)
        for s in self.lanes:
            self.finish_close(s)
        self.root.destroy()


if __name__ == "__main__":
    App(tk.Tk()).root.mainloop()
