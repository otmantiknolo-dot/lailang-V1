"""LaidSketch backend: converts Lailang sketches to Arduino C/C++.

The real conversion is done by the Lailang binary itself
(`lailang arduino sketch.lai --board uno`), which reuses the same
transpiler as the `arduino_ino` / `arduino_hawwel` builtins in
src/stdlib_arduino.cpp. This module only locates the binary, feeds it
the editor contents, and (optionally) compile-checks / uploads the
generated sketch with arduino-cli when it is installed.
"""
import glob
import os
import shutil
import subprocess
import sys
import tempfile

BOARDS = {
    "Arduino Uno": "uno",
    "Arduino Nano": "nano",
    "Arduino Mega": "mega",
    "Arduino Leonardo": "leonardo",
    "ESP32": "esp32",
    "ESP8266 (NodeMCU)": "esp8266",
}
FQBN = {
    "uno": "arduino:avr:uno",
    "nano": "arduino:avr:nano",
    "mega": "arduino:avr:mega",
    "leonardo": "arduino:avr:leonardo",
    "esp32": "esp32:esp32:esp32",
    "esp8266": "esp8266:esp8266:nodemcuv2",
}


def find_lailang():
    """Locate the lailang binary: $LAILANG_BIN, repo root, then PATH."""
    env = os.environ.get("LAILANG_BIN")
    if env and os.path.isfile(env):
        return env
    here = os.path.dirname(os.path.abspath(__file__))
    for cand in (os.path.join(here, "..", "lailang"),
                 os.path.join(here, "lailang"),
                 os.path.join(os.getcwd(), "lailang")):
        if os.path.isfile(cand) and os.access(cand, os.X_OK):
            return os.path.abspath(cand)
    return shutil.which("lailang")


def convert(source, board="uno"):
    """Lailang sketch source -> Arduino C/C++ (.ino) text.

    Raises RuntimeError with a readable message on failure.
    """
    binary = find_lailang()
    if not binary:
        raise RuntimeError(
            "Ma lqinach binary 'lailang'. Bnih b 'make' f l-repo "
            "wla dir LAILANG_BIN=/path/lailang")
    with tempfile.TemporaryDirectory() as tmp:
        lai = os.path.join(tmp, "sketch.lai")
        with open(lai, "w", encoding="utf-8") as fh:
            fh.write(source)
        proc = subprocess.run(
            [binary, "arduino", lai, "--board", board],
            capture_output=True, text=True, timeout=60)
    if proc.returncode != 0:
        raise RuntimeError(proc.stderr.strip() or proc.stdout.strip()
                           or "Conversion failed")
    return proc.stdout


def sanity_check(ino_code):
    """Cheap structural checks when arduino-cli is not available."""
    problems = []
    if "void setup()" not in ino_code:
        problems.append("Ma kaynach dalla ibda() -> void setup()")
    if "void loop()" not in ino_code:
        problems.append("Ma kaynach dalla dawr() -> void loop()")
    if ino_code.count("{") != ino_code.count("}"):
        problems.append("Aqwas { } ma mt9adminch (indentation?)")
    return problems


def verify(source, board="uno"):
    """Convert + check. Returns (ino_code, messages list)."""
    ino = convert(source, board)
    messages = []
    problems = sanity_check(ino)
    messages.extend("⚠ " + p for p in problems)
    cli = shutil.which("arduino-cli")
    if cli:
        with tempfile.TemporaryDirectory() as tmp:
            sketch_dir = os.path.join(tmp, "sketch")
            os.makedirs(sketch_dir)
            with open(os.path.join(sketch_dir, "sketch.ino"), "w",
                      encoding="utf-8") as fh:
                fh.write(ino)
            proc = subprocess.run(
                [cli, "compile", "--fqbn", FQBN.get(board, board), sketch_dir],
                capture_output=True, text=True, timeout=300)
            if proc.returncode == 0:
                messages.append("✅ arduino-cli compile: najah")
            else:
                messages.append("❌ arduino-cli compile fchel:\n"
                                + (proc.stdout + proc.stderr)[-2000:])
    else:
        messages.append("ℹ arduino-cli ma mthabbatsh: t-checkina ghir "
                        "l-binya (setup/loop). Thabto bach t-compile b sah.")
    if not problems:
        messages.insert(0, "✅ Conversion najha: Lailang -> Arduino C")
    return ino, messages


def list_ports():
    """Serial ports that look like Arduino boards."""
    if sys.platform.startswith("win"):
        return ["COM%d" % i for i in range(1, 21)]
    ports = []
    for pattern in ("/dev/ttyUSB*", "/dev/ttyACM*", "/dev/tty.usbmodem*",
                    "/dev/tty.usbserial*"):
        ports.extend(sorted(glob.glob(pattern)))
    return ports


def upload(source, board, port):
    """Convert and upload with arduino-cli. Returns log text."""
    cli = shutil.which("arduino-cli")
    if not cli:
        raise RuntimeError(
            "arduino-cli ma mthabbatsh. Thabto men "
            "https://arduino.github.io/arduino-cli/ bach t-refe3 l-board.")
    if not port:
        raise RuntimeError("Khtar port (USB) qbel ma t-refe3.")
    ino = convert(source, board)
    with tempfile.TemporaryDirectory() as tmp:
        sketch_dir = os.path.join(tmp, "sketch")
        os.makedirs(sketch_dir)
        with open(os.path.join(sketch_dir, "sketch.ino"), "w",
                  encoding="utf-8") as fh:
            fh.write(ino)
        fqbn = FQBN.get(board, board)
        proc = subprocess.run(
            [cli, "compile", "--fqbn", fqbn, sketch_dir],
            capture_output=True, text=True, timeout=300)
        log = proc.stdout + proc.stderr
        if proc.returncode != 0:
            raise RuntimeError("Compile fchel:\n" + log[-2000:])
        proc = subprocess.run(
            [cli, "upload", "-p", port, "--fqbn", fqbn, sketch_dir],
            capture_output=True, text=True, timeout=300)
        log += proc.stdout + proc.stderr
        if proc.returncode != 0:
            raise RuntimeError("Upload fchel:\n" + log[-2000:])
    return log
