"""讀取並檢查 model/ 的 GRAFCET 模型，產生步驟 4 的圖與表。

用法：python tools/grafcet.py
"""

from html import escape
from pathlib import Path
import re
import tomllib

ROOT = Path(__file__).resolve().parents[1]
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


def width_of(text, size):
    return sum(size if ord(c) > 0x2E7F else size * 0.56 for c in text)


def draw(model):
    """每欄一個來源步驟，下端的同號方框指回對應步驟。雙框是初始步驟，短橫線是轉移條件。"""
    ink, bar, fill = "#1f4e79", "#00695c", "#eaf2f8"
    size, gap = 14, 28
    parts, x, height = [], 20, 200
    for step in model["steps"]:
        leaving = [t for t in model["transitions"] if t["from"] == step["id"]]
        slots = [max(48, width_of(t["label"], size) + 36) for t in leaving]
        box = width_of(step["label"], size) + 20
        column = max(sum(slots), 54 + box)
        left = x
        parts.append(f'<rect x="{left}" y="20" width="36" height="34" fill="#fff" stroke="{ink}"/>')
        if step.get("initial"):
            parts.append(f'<rect x="{left + 4}" y="24" width="28" height="26" fill="none" stroke="{ink}"/>')
        parts.append(f'<text x="{left + 18}" y="42" text-anchor="middle">{step["id"]}</text>')
        parts.append(f'<path d="M{left + 36} 37h16" stroke="{ink}"/>')
        parts.append(f'<rect x="{left + 52}" y="20" width="{box:.0f}" height="34" fill="{fill}" stroke="{ink}"/>')
        parts.append(f'<text x="{left + 52 + box / 2:.0f}" y="42" text-anchor="middle">{escape(step["label"])}</text>')
        at, centers = left, []
        for t, slot in zip(leaving, slots):
            c = at + 18
            centers.append(c)
            parts.append(f'<path d="M{c:.0f} 80V146" stroke="{ink}"/>')
            parts.append(f'<path d="M{c - 9:.0f} 108h18" stroke="{bar}" stroke-width="3"/>')
            parts.append(f'<text x="{c + 13:.0f}" y="113" fill="{bar}">{escape(t["label"])}</text>')
            parts.append(f'<path d="M{c - 4:.0f} 139l4 7l4 -7" fill="none" stroke="{ink}"/>')
            parts.append(f'<rect x="{c - 16:.0f}" y="146" width="32" height="30" fill="#fff" stroke="{ink}"/>')
            parts.append(f'<text x="{c:.0f}" y="166" text-anchor="middle">{t["to"]}</text>')
            at += slot
        parts.append(f'<path d="M{left + 18} 54V80H{centers[-1]:.0f}" fill="none" stroke="{ink}"/>')
        x += column + gap
    return (f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {x:.0f} {height}" width="{x:.0f}" '
            f'height="{height}" font-family="Noto Sans TC, Microsoft JhengHei, sans-serif" font-size="{size}" '
            f'fill="{ink}">\n<rect width="100%" height="100%" fill="#fff"/>\n' + "\n".join(parts) + "\n</svg>\n")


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
            "本頁由 `python tools/grafcet.py` 依 [`model/`](../model) 產生。要改變行為時先改模型，再重新產生。", "",
            "圖中每欄是一個步驟，雙框代表初始步驟，短橫線旁是轉移條件，下端的同號方框指回對應步驟。", "",
            "G0 監督 G1 至 G4。四個子模型各自記住目前步驟，互不等待：G1 由封包驅動，"
            "G2 由視窗與計時器驅動，G3 與 G4 由請求驅動。"]
    for model in models:
        name = model["name"]
        text += ["", f"## {name} {model['title']}", "", model["note"], "",
                 f"![{name} {model['title']}](figures/{name.lower()}.svg)", "", tables(model)]
    return "\n".join(text) + "\n"


def main():
    models = load_all()
    for model in models:
        path = ROOT / "docs" / "figures" / f"{model['name'].lower()}.svg"
        path.write_text(draw(model), encoding="utf-8", newline="\n")
    (ROOT / "docs" / "04-grafcet.md").write_text(document(models), encoding="utf-8", newline="\n")
    print("已產生 docs/04-grafcet.md 與", len(models), "張圖")


if __name__ == "__main__":
    main()
