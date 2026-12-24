"""讀取並檢查 model/ 的 GRAFCET 模型，產生步驟 4 的說明，並核對圖與模型一致。

用法：python tools/grafcet.py
"""

from pathlib import Path
import re
import sys
import tomllib
from xml.etree import ElementTree
from zipfile import ZipFile

ROOT = Path(__file__).resolve().parents[1]
FIGURES = ROOT / "docs" / "figures" / "figures.pptx"
P = "{http://schemas.openxmlformats.org/presentationml/2006/main}"
A = "{http://schemas.openxmlformats.org/drawingml/2006/main}"
NAMES = ("g0", "g1", "g2", "g3", "g4")
IDENTIFIER = re.compile(r"[a-z][a-z0-9_]*")


def check(model):
    """建模規則：一個初始步驟、每步可到達且有出口、每個轉移都有可辨識的條件。"""
    ids = [step["id"] for step in model["steps"]]
    problems = []
    if len(set(ids)) != len(ids):
        problems.append("步驟編號重複")
    initial = [step["id"] for step in model["steps"] if step.get("initial")]
    if len(initial) != 1:
        problems.append("必須剛好有一個初始步驟")
    exits = {}
    for t in model["transitions"]:
        where = f"{t.get('from')} → {t.get('to')}"
        if t.get("from") not in ids or t.get("to") not in ids:
            problems.append(f"{where} 指向不存在的步驟")
        if not IDENTIFIER.fullmatch(t.get("when", "")) or not t.get("label", "").strip():
            problems.append(f"{where} 沒有轉移條件")
        if t.get("when") in exits.setdefault(t.get("from"), set()):
            problems.append(f"{where} 與同步驟的其他轉移條件相同")
        exits[t.get("from")].add(t.get("when"))
        for event in t.get("emit", []):
            if event not in model.get("events", {}):
                problems.append(f"{where} 使用未定義的事件 {event}")
    problems += [f"步驟 {i} 沒有出口" for i in ids if not exits.get(i)]
    reached, frontier = set(initial), list(initial)
    while frontier:
        step = frontier.pop()
        for t in model["transitions"]:
            if t["from"] == step and t["to"] not in reached:
                reached.add(t["to"])
                frontier.append(t["to"])
    problems += [f"步驟 {i} 無法到達" for i in ids if i not in reached]
    if problems:
        raise ValueError(f"{model['name']}：" + "；".join(problems))
    return model


def load(name, directory=ROOT / "model"):
    return check(tomllib.loads((directory / f"{name}.toml").read_text(encoding="utf-8")))


def load_all():
    return [load(name) for name in NAMES]


def drawn(path=FIGURES):
    """讀出圖檔每一頁畫了哪些步驟與轉移。圖形名稱為「步驟 10」與「轉移 10→11」，轉移的文字就是條件。"""
    pages = []
    with ZipFile(path) as deck:
        for name in filter(re.compile(r"ppt/slides/slide\d+\.xml").fullmatch, deck.namelist()):
            steps, transitions = set(), {}
            for shape in ElementTree.fromstring(deck.read(name)).iter(P + "sp"):
                kind, _, key = shape.find(f"{P}nvSpPr/{P}cNvPr").get("name").partition(" ")
                if kind == "步驟":
                    steps.add(int(key))
                elif kind == "轉移":
                    transitions[tuple(map(int, key.split("→")))] = "".join(t.text or "" for t in shape.iter(A + "t"))
            pages.append((steps, transitions))
    return pages


def compare(model, pages):
    """列出圖與模型不一致的地方。"""
    steps = {step["id"] for step in model["steps"]}
    transitions = {(t["from"], t["to"]): t["label"] for t in model["transitions"]}
    pages = [page for page in pages if page[0] & steps]
    problems = [] if pages else [f"{model['name']}：沒有圖"]
    for drawn_steps, drawn_transitions in pages:
        problems += [f"{model['name']}：步驟 {i} 與模型不一致" for i in sorted(steps ^ drawn_steps)]
        problems += [f"{model['name']}：轉移 {a} → {b} 與模型不一致"
                     for a, b in sorted(transitions.keys() | drawn_transitions.keys())
                     if transitions.get((a, b)) != drawn_transitions.get((a, b))]
    return problems


def tables(model):
    lines = ["| 步驟 | 名稱 | 啟用時的工作 |", "| --- | --- | --- |"]
    lines += [f"| {s['id']}{'（初始）' if s.get('initial') else ''} | {s['label']} | {s['work']} |"
              for s in model["steps"]]
    events = model.get("events", {})
    lines += ["", "| 轉移 | 條件 | 訊號 |" + (" 依序送出的事件 |" if events else ""),
              "| --- | --- | --- |" + (" --- |" if events else "")]
    for t in model["transitions"]:
        row = f"| {t['from']} → {t['to']} | {t['label']} | `{t['when']}` |"
        if events:
            row += f" {'、'.join(events[e] for e in t.get('emit', [])) or '無'} |"
        lines.append(row)
    return "\n".join(lines)


def document(models):
    text = ["# 步驟 4　離散事件建模（GRAFCET）", "",
            "本頁由 `python tools/grafcet.py` 依 [`model/`](../model) 產生。圖的原始檔是 "
            "[`figures.pptx`](figures/figures.pptx)，工具會核對圖上的步驟、轉移與條件是否和模型一致。"
            "要改變行為時先改模型，再改圖、匯出 PNG 並重新執行。", "",
            "雙框代表初始步驟，步驟右側的方框是啟用時的工作，左右各有一條直線的方框代表子模型。"
            "短橫線旁是轉移條件，條件成立才會移到下一步。", "",
            "G0 監督 G1 至 G4。四個子模型各自記住目前步驟，互不等待：G1 由封包驅動，"
            "G2 由視窗與計時器驅動，G3 與 G4 由請求驅動。"]
    for model in models:
        name = model["name"]
        text += ["", f"## {name} {model['title']}", "", model["note"], "",
                 f"![{name} {model['title']}](figures/{name.lower()}.png)", "", tables(model)]
    return "\n".join(text) + "\n"


def main():
    models = load_all()
    (ROOT / "docs" / "04-grafcet.md").write_text(document(models), encoding="utf-8", newline="\n")
    pages = drawn()
    problems = [problem for model in models for problem in compare(model, pages)]
    if problems:
        sys.exit("圖需要更新：\n" + "\n".join(problems))
    print("已產生 docs/04-grafcet.md，圖與", len(models), "個模型一致")


if __name__ == "__main__":
    main()
