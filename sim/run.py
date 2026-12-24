"""在電腦上驗證控制器與 Action。

用法：python sim/run.py               執行全部模擬
      python sim/run.py --replay 檔案  另外重播一份 CSI_DATA 錄製檔

需要 gcc。不在 PATH 時以環境變數 CC 指定，Windows 會自動尋找 MSYS2。
"""

import os
from pathlib import Path
import shutil
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
from grafcet import load_all  # noqa: E402

SIM = ROOT / "sim"
CORE = ROOT / "firmware" / "components" / "miat"
BUILD = SIM / "build"
FLAGS = ["-std=gnu11", "-Wall", "-Wextra", "-Werror", "-O2",
         "-I", str(SIM), "-I", str(CORE / "include"), "-I", str(CORE / "controller")]


def compiler():
    found = os.environ.get("CC") or shutil.which("gcc")
    if not found and Path("C:/msys64/usr/bin/gcc.exe").is_file():
        found = "C:/msys64/usr/bin/gcc.exe"
    if not found:
        sys.exit("找不到 gcc，請以環境變數 CC 指定。")
    return found


def build(name, sources):
    cc = compiler()
    env = {**os.environ, "PATH": str(Path(cc).parent) + os.pathsep + os.environ.get("PATH", "")}
    output = BUILD / f"{name}.exe"
    subprocess.run([cc, *FLAGS, *map(str, sources), "-lm", "-o", str(output)], check=True, env=env)
    return output, env


def transition_test(model):
    """對每條轉移：只啟動來源步驟、只給它的條件，核對只有目的步驟啟動，事件順序也相符。"""
    g = model["name"].lower()
    ids = [s["id"] for s in model["steps"]]
    lines = [f'#include "{g}.h"', "#include <stdio.h>", "#include <string.h>", "static char log_[256];"]
    lines += [f"void {g}_x{i}({g}_t *g, void *ctx) {{ (void)g; (void)ctx; }}" for i in ids]
    lines += [f'void {g}_{e}(void *ctx) {{ (void)ctx; strcat(log_, "{e} "); }}' for e in model.get("events", {})]
    lines += ["int main(void)", "{", "    int failed = 0;", f"    {g}_t g;"]
    initial = next(s["id"] for s in model["steps"] if s.get("initial"))
    lines.append(f"    {g}_init(&g); failed += {g}_active(&g) != {initial} || !g.entry;")
    for i in ids:
        lines.append(f"    memset(&g, 0, sizeof g); g.X{i} = true; failed += {g}_grafcet(&g, 0) || !g.X{i};")
    for t in model["transitions"]:
        events = "".join(e + " " for e in t.get("emit", []))
        total = " + ".join(f"g.X{i}" for i in ids)
        lines.append(f"    memset(&g, 0, sizeof g); log_[0] = 0; g.X{t['from']} = true; g.R.{t['when']} = true;")
        lines.append(f"    if (!{g}_grafcet(&g, 0) || !g.X{t['to']} || {total} != 1 || g.R.{t['when']} || "
                     f'strcmp(log_, "{events}")) {{ failed++; puts("失敗 {t["from"]} 到 {t["to"]}"); }}')
    lines += [f'    printf("%s {model["name"]} 的 {len(model["transitions"])} 條轉移\\n", failed ? "失敗" : "通過");',
              "    return failed != 0;", "}"]
    path = BUILD / f"transitions_{g}.c"
    path.write_text("\n".join(lines) + "\n", encoding="utf-8")
    return path


def run(name, sources, *args):
    program, env = build(name, sources)
    return subprocess.run([str(program), *args], env=env).returncode


def main():
    BUILD.mkdir(exist_ok=True)
    failed = subprocess.run([sys.executable, str(ROOT / "tools" / "synth.py"), "--check"]).returncode
    for model in load_all():
        g = model["name"].lower()
        failed |= run(f"transitions_{g}", [transition_test(model), CORE / "controller" / f"{g}.c"])
    core = [*sorted((CORE / "actions").glob("*.c")), *sorted((CORE / "controller").glob("*.c"))]
    failed |= run("system", [SIM / "fake_hal.c", SIM / "test_system.c", *core])
    if "--replay" in sys.argv:
        parts = ["actions/a1_acquire.c", "actions/a2_judge.c", "controller/g1.c", "controller/g2.c"]
        recording = sys.argv[sys.argv.index("--replay") + 1]
        failed |= run("replay", [SIM / "replay.c", *(CORE / p for p in parts)], recording)
    sys.exit(1 if failed else 0)


if __name__ == "__main__":
    main()
