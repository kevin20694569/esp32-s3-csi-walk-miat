"""把 GRAFCET 模型依固定規則合成為 C 控制器。

用法：python tools/synth.py          產生控制器
      python tools/synth.py --check  只檢查產生的檔案是否與模型一致

合成規則
1. 每個步驟是一個布林變數 X，初始步驟開機時為真。
2. 每個轉移條件是一個布林變數 R，由 Action 設定，用過即清除。
3. 轉移成立 = 來源步驟為真，且條件為真。同一步驟只取第一個成立的轉移。
4. 先算出所有成立的轉移，再一起關閉來源步驟、啟動目的步驟。
5. entry 只在剛進入步驟的那一次為真，一次性工作依它啟動。
"""

from pathlib import Path
import sys

from grafcet import ROOT, load_all

OUTPUT = ROOT / "firmware" / "components" / "miat" / "controller"
BANNER = "/* 由 tools/synth.py 依 model/{0}.toml 合成，請勿手動修改。 */\n"


def signals(model):
    return list(dict.fromkeys(t["when"] for t in model["transitions"]))


def header(model):
    g = model["name"].lower()
    lines = [BANNER.format(g), "#pragma once\n", "#include <stdbool.h>\n", "typedef struct {"]
    lines += [f"    bool X{s['id']};  /* {s['label']} */" for s in model["steps"]]
    lines += ["    bool entry;  /* 剛進入目前步驟 */", "    struct {"]
    lines += [f"        bool {name};" for name in signals(model)]
    lines += ["    } R;", f"}} {g}_t;", "",
              f"void {g}_init({g}_t *g);",
              "/* 執行目前步驟的 Action。 */",
              f"void {g}_action({g}_t *g, void *ctx);",
              "/* 依轉移條件更新步驟，有轉移時回傳 true。 */",
              f"bool {g}_grafcet({g}_t *g, void *ctx);",
              "/* 反覆執行，直到沒有轉移成立。 */",
              f"void {g}_run({g}_t *g, void *ctx);",
              f"int {g}_active(const {g}_t *g);", "",
              "/* 各步驟的 Action，由功能模組實作。 */"]
    lines += [f"void {g}_x{s['id']}({g}_t *g, void *ctx);" for s in model["steps"]]
    if model.get("events"):
        lines += ["", "/* 轉移附帶的事件，由功能模組實作。 */"]
        lines += [f"void {g}_{event}(void *ctx);" for event in model["events"]]
    return "\n".join(lines) + "\n"


def source(model):
    g = model["name"].lower()
    transitions = model["transitions"]
    initial = next(s["id"] for s in model["steps"] if s.get("initial"))
    lines = [BANNER.format(g), f'#include "{g}.h"\n',
             f"void {g}_init({g}_t *g)", "{",
             f"    *g = ({g}_t){{.X{initial} = true, .entry = true}};", "}", "",
             f"void {g}_action({g}_t *g, void *ctx)", "{"]
    lines += [f"    if (g->X{s['id']}) {g}_x{s['id']}(g, ctx);" for s in model["steps"]]
    lines += ["}", "", f"bool {g}_grafcet({g}_t *g, void *ctx)", "{", "    /* 成立的轉移 */"]
    earlier = {}
    for i, t in enumerate(transitions):
        guard = "".join(f" && !t{j}" for j in earlier.get(t["from"], []))
        lines.append(f"    const bool t{i} = g->X{t['from']} && g->R.{t['when']}{guard};  /* {t['label']} */")
        earlier.setdefault(t["from"], []).append(i)
    lines += ["", "    /* 關閉來源步驟 */"]
    lines += [f"    if (t{i}) g->X{t['from']} = false;" for i, t in enumerate(transitions)]
    lines += ["    /* 啟動目的步驟 */"]
    lines += [f"    if (t{i}) g->X{t['to']} = true;" for i, t in enumerate(transitions)]
    lines += ["", f"    g->R = (__typeof__(g->R)){{0}};",
              "    g->entry = " + " || ".join(f"t{i}" for i in range(len(transitions))) + ";"]
    emitting = [(i, t) for i, t in enumerate(transitions) if t.get("emit")]
    if emitting:
        lines += ["", "    /* 轉移附帶的事件 */"]
        for i, t in emitting:
            calls = " ".join(f"{g}_{event}(ctx);" for event in t["emit"])
            lines.append(f"    if (t{i}) {{ {calls} }}")
    else:
        lines.append("    (void)ctx;")
    lines += ["    return g->entry;", "}", "",
              f"void {g}_run({g}_t *g, void *ctx)", "{",
              "    do {", f"        {g}_action(g, ctx);", f"    }} while ({g}_grafcet(g, ctx));", "}", "",
              f"int {g}_active(const {g}_t *g)", "{"]
    lines += [f"    if (g->X{s['id']}) return {s['id']};" for s in model["steps"]]
    lines += ["    return -1;", "}"]
    return "\n".join(lines) + "\n"


def main():
    files = {}
    for model in load_all():
        g = model["name"].lower()
        files[OUTPUT / f"{g}.h"] = header(model)
        files[OUTPUT / f"{g}.c"] = source(model)
    if "--check" in sys.argv[1:]:
        stale = [p.name for p, text in files.items() if not p.is_file() or p.read_text(encoding="utf-8") != text]
        if stale:
            sys.exit("與模型不一致，請重新執行 tools/synth.py：" + "、".join(stale))
        print("控制器與模型一致")
        return
    OUTPUT.mkdir(parents=True, exist_ok=True)
    for path, text in files.items():
        path.write_text(text, encoding="utf-8", newline="\n")
    print("已合成", len(files) // 2, "個控制器")


if __name__ == "__main__":
    main()
