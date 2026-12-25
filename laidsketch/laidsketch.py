#!/usr/bin/env python3
"""LaidSketch — desktop IDE bhal Arduino IDE, walakin kat-kteb b Lailang.

Kteb sketch b Lailang (dalla ibda / dalla dawr), w l-backend kay-hawwlo
directement l Arduino C/C++ b `lailang arduino` (nafs l-transpiler dyal
src/stdlib_arduino.cpp). Zero dependencies: ghir Python 3 + tkinter.

Tcheghil:  python3 laidsketch.py
"""
import os
import re
import threading
import tkinter as tk
from tkinter import filedialog, messagebox, ttk

import backend

BG = "#0a0f0d"        # khalfiya kahla-khadra
PANEL = "#101915"
FG = "#e6f2ea"
NEON = "#39ff88"      # akhdar neon Lailang
CYAN = "#22d3ee"
MUTED = "#7d938a"
FONT = ("Consolas", 12)
FONT_UI = ("Segoe UI", 10)

STARTER = '''# Blink — awel sketch dyalek b Lailang
# ibda() = setup() | dawr() = loop()

led = 13

dalla ibda():
    pin_mode(led, "khrej")
    serial_bda(9600)

dalla dawr():
    kteb_raqmi(led, "ch3el")
    tba3("LED ch3el")
    tsenna(1000)
    kteb_raqmi(led, "tfi")
    tsenna(1000)
'''

KEYWORDS = (
    "dalla|dir|ila|awla|wla_ila|wla|madam|kol|f|fi|rja3|rd|klas|jib|mn|"
    "sah|ghalat|walo|w|aw|machi|hbas|kml|jareb|khata|doz|armi|"
    "if|elif|else|while|for|in|def|function|return|class|import|from|"
    "true|false|none|and|or|not|break|continue|try|except|pass|raise"
)
BUILTINS = (
    "pin_mode|kteb_raqmi|qra_raqmi|kteb_tanazuri|qra_tanazuri|tsenna|"
    "tsenna_micro|serial_bda|tba3|ktb|nas|raqm|tol|zid|hata|waqt|"
    "servo_rbet|servo_zawiya|masafa|lcd_bda|lcd_kteb|lcd_msa7|lcd_mawd3|"
    "dht_bda|dht_harara|dht_rotoba|ibda|dawr"
)


class LaidSketch(tk.Tk):
    def __init__(self):
        super().__init__()
        self.title("LaidSketch — Lailang Arduino IDE")
        self.geometry("1100x720")
        self.configure(bg=BG)
        self.current_file = None
        self._highlight_job = None
        self._build_ui()
        self.editor.insert("1.0", STARTER)
        self._refresh_all()
        self._log("Marhba bik f LaidSketch! Kteb b Lailang, "
                  "w doz 3la Verify bach tchof l-C li ghadi yt-generer.")

    # ---------------------------------------------------------- UI
    def _build_ui(self):
        style = ttk.Style(self)
        style.theme_use("clam")
        style.configure("TFrame", background=BG)
        style.configure("TLabel", background=BG, foreground=FG, font=FONT_UI)
        style.configure("TCombobox", fieldbackground=PANEL, background=PANEL,
                        foreground=FG)
        style.configure("TNotebook", background=BG, borderwidth=0)
        style.configure("TNotebook.Tab", background=PANEL, foreground=MUTED,
                        padding=(12, 4))
        style.map("TNotebook.Tab", background=[("selected", BG)],
                  foreground=[("selected", NEON)])

        # Toolbar (bhal Arduino IDE: Verify / Upload / board / port)
        bar = ttk.Frame(self)
        bar.pack(fill="x", padx=8, pady=6)
        tk.Label(bar, text="</> LaidSketch", bg=BG, fg=NEON,
                 font=("Segoe UI", 14, "bold")).pack(side="left", padx=(0, 14))
        for label, cmd, color in (
                ("📂 Ftah", self.open_file, PANEL),
                ("💾 Hfed", self.save_file, PANEL),
                ("✓ Verify / Hawwel l C", self.verify, "#14532d"),
                ("➜ Upload", self.upload, "#164e63")):
            tk.Button(bar, text=label, command=cmd, bg=color, fg=FG,
                      activebackground=color, activeforeground=NEON,
                      relief="flat", font=FONT_UI, padx=12, pady=5,
                      cursor="hand2").pack(side="left", padx=3)

        ttk.Label(bar, text="Board:").pack(side="left", padx=(16, 4))
        self.board_var = tk.StringVar(value="Arduino Uno")
        ttk.Combobox(bar, textvariable=self.board_var, state="readonly",
                     values=list(backend.BOARDS), width=16).pack(side="left")
        ttk.Label(bar, text="Port:").pack(side="left", padx=(12, 4))
        self.port_var = tk.StringVar()
        self.port_box = ttk.Combobox(bar, textvariable=self.port_var, width=16)
        self.port_box.pack(side="left")
        tk.Button(bar, text="⟳", command=self.refresh_ports, bg=PANEL, fg=CYAN,
                  relief="flat", font=FONT_UI, cursor="hand2").pack(side="left", padx=3)
        self.refresh_ports()

        # Editor + line numbers
        edit_frame = tk.Frame(self, bg=BG)
        edit_frame.pack(fill="both", expand=True, padx=8)
        self.linenos = tk.Text(edit_frame, width=5, bg=PANEL, fg=MUTED,
                               font=FONT, relief="flat", state="disabled",
                               padx=6, pady=8)
        self.linenos.pack(side="left", fill="y")
        self.editor = tk.Text(edit_frame, bg="#0d1512", fg=FG, font=FONT,
                              insertbackground=NEON, relief="flat",
                              undo=True, wrap="none", padx=10, pady=8)
        self.editor.pack(side="left", fill="both", expand=True)
        scroll = ttk.Scrollbar(edit_frame, command=self._on_scroll)
        scroll.pack(side="right", fill="y")
        self.editor.configure(yscrollcommand=self._sync_scroll(scroll))
        self.editor.tag_configure("keyword", foreground=NEON)
        self.editor.tag_configure("builtin", foreground=CYAN)
        self.editor.tag_configure("string", foreground="#fbbf24")
        self.editor.tag_configure("number", foreground="#f472b6")
        self.editor.tag_configure("comment", foreground=MUTED)
        self.editor.bind("<KeyRelease>", self._on_edit)
        self.editor.bind("<Tab>", self._on_tab)

        # Bottom: generated C + console
        tabs = ttk.Notebook(self)
        tabs.pack(fill="both", padx=8, pady=(6, 8))
        self.c_view = self._make_pane(tabs, "Arduino C (.ino)")
        self.console = self._make_pane(tabs, "Console")
        tabs.configure(height=190)

        self.status = tk.Label(self, text="", bg=PANEL, fg=MUTED,
                               font=FONT_UI, anchor="w", padx=10, pady=3)
        self.status.pack(fill="x", side="bottom")

    def _make_pane(self, tabs, title):
        frame = ttk.Frame(tabs)
        text = tk.Text(frame, bg="#0d1512", fg=FG, font=("Consolas", 11),
                       relief="flat", wrap="none", padx=10, pady=6,
                       state="disabled")
        text.pack(fill="both", expand=True)
        tabs.add(frame, text=title)
        return text

    # ---------------------------------------------------------- editor
    def _on_scroll(self, *args):
        self.editor.yview(*args)
        self.linenos.yview(*args)

    def _sync_scroll(self, scrollbar):
        def sync(first, last):
            scrollbar.set(first, last)
            self.linenos.yview_moveto(first)
        return sync

    def _on_tab(self, _event):
        self.editor.insert("insert", "    ")
        return "break"

    def _on_edit(self, _event=None):
        if self._highlight_job:
            self.after_cancel(self._highlight_job)
        self._highlight_job = self.after(150, self._refresh_all)

    def _refresh_all(self):
        self._update_linenos()
        self._highlight()
        lines = int(self.editor.index("end-1c").split(".")[0])
        name = os.path.basename(self.current_file) if self.current_file else "sketch.lai (jdid)"
        self.status.configure(
            text=f"{name}  •  {lines} ster  •  Board: {self.board_var.get()}")

    def _update_linenos(self):
        count = int(self.editor.index("end-1c").split(".")[0])
        self.linenos.configure(state="normal")
        self.linenos.delete("1.0", "end")
        self.linenos.insert("1.0", "\n".join(str(i) for i in range(1, count + 1)))
        self.linenos.configure(state="disabled")

    def _highlight(self):
        text = self.editor.get("1.0", "end-1c")
        for tag in ("keyword", "builtin", "string", "number", "comment"):
            self.editor.tag_remove(tag, "1.0", "end")
        patterns = (
            ("comment", r"#[^\n]*"),
            ("string", r'"(?:[^"\\]|\\.)*"'),
            ("keyword", r"\b(?:" + KEYWORDS + r")\b"),
            ("builtin", r"\b(?:" + BUILTINS + r")\b"),
            ("number", r"\b\d+(?:\.\d+)?\b"),
        )
        for tag, pattern in patterns:
            for match in re.finditer(pattern, text):
                start = "1.0+%dc" % match.start()
                end = "1.0+%dc" % match.end()
                if tag != "comment" and "comment" in self.editor.tag_names(start):
                    continue
                self.editor.tag_add(tag, start, end)

    # ---------------------------------------------------------- actions
    def _source(self):
        return self.editor.get("1.0", "end-1c")

    def _board(self):
        return backend.BOARDS[self.board_var.get()]

    def _log(self, message):
        self.console.configure(state="normal")
        self.console.insert("end", message + "\n")
        self.console.see("end")
        self.console.configure(state="disabled")

    def _show_c(self, code):
        self.c_view.configure(state="normal")
        self.c_view.delete("1.0", "end")
        self.c_view.insert("1.0", code)
        self.c_view.configure(state="disabled")

    def _run_async(self, work, done):
        def runner():
            try:
                result = work()
            except Exception as exc:  # noqa: BLE001 - shown to the user
                self.after(0, lambda: self._log("❌ " + str(exc)))
            else:
                self.after(0, lambda: done(result))
        threading.Thread(target=runner, daemon=True).start()

    def verify(self):
        self._log("⏳ Kan-hawwel Lailang -> Arduino C...")
        source, board = self._source(), self._board()

        def done(result):
            ino, messages = result
            self._show_c(ino)
            for msg in messages:
                self._log(msg)
        self._run_async(lambda: backend.verify(source, board), done)

    def upload(self):
        source, board, port = self._source(), self._board(), self.port_var.get()
        self._log(f"⏳ Upload l {self.board_var.get()} 3la {port or '(ma kayn port)'}...")
        self._run_async(
            lambda: backend.upload(source, board, port),
            lambda log: self._log("✅ Upload najah!\n" + log))

    def refresh_ports(self):
        ports = backend.list_ports()
        self.port_box.configure(values=ports)
        if ports and not self.port_var.get():
            self.port_var.set(ports[0])

    def open_file(self):
        path = filedialog.askopenfilename(
            title="Ftah sketch Lailang",
            filetypes=[("Lailang sketch", "*.lai"), ("Kolchi", "*.*")])
        if not path:
            return
        with open(path, encoding="utf-8") as fh:
            content = fh.read()
        self.editor.delete("1.0", "end")
        self.editor.insert("1.0", content)
        self.current_file = path
        self._refresh_all()
        self._log("📂 Tftah: " + path)

    def save_file(self):
        path = self.current_file or filedialog.asksaveasfilename(
            title="Hfed sketch Lailang", defaultextension=".lai",
            filetypes=[("Lailang sketch", "*.lai"), ("Kolchi", "*.*")])
        if not path:
            return
        with open(path, "w", encoding="utf-8") as fh:
            fh.write(self._source())
        self.current_file = path
        self._refresh_all()
        self._log("💾 Thfed: " + path)
        # Hfed hta l-.ino jnab l-.lai, bhal Arduino IDE
        try:
            ino = backend.convert(self._source(), self._board())
        except Exception as exc:  # noqa: BLE001
            self._log("⚠ Ma thfedch l-.ino: " + str(exc))
        else:
            ino_path = os.path.splitext(path)[0] + ".ino"
            with open(ino_path, "w", encoding="utf-8") as fh:
                fh.write(ino)
            self._show_c(ino)
            self._log("💾 Thfed l-Arduino C: " + ino_path)


if __name__ == "__main__":
    LaidSketch().mainloop()
