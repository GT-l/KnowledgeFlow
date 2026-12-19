#!/usr/bin/env python3
"""E12-B curriculum evaluation scorer.

Fixed formulas (never adjust per run):
  normalize text: casefold, remove whitespace/punctuation, unify aliases
  one-to-one greedy match: baseline node -> generated node by name/alias
  R = |M| / |B|                       recall
  P = |M| / |G|                       precision
  C = matched with same category / |M|
  H = matched whose baseline parent also matched to the generated parent / matched-with-parent
  E = generated nodes with evidence / |G|

Usage:
  python3 scripts/eval_curriculum.py --self-test
  python3 scripts/eval_curriculum.py --baseline resources/eval/baseline_cpp.json \
      --actual resources/eval/actual_cpp_ai.json --report docs/E12_B_EVAL_REPORT.md
"""
import argparse
import json
import re
import sys
import unicodedata
from pathlib import Path

PUNCT = re.compile(r"[\s\-\_\+\.\(\)\[\]\{\}\/\\:,;,'\"`~!@#$%^&*=]", re.UNICODE)


def normalize(text):
    text = unicodedata.normalize("NFKC", str(text or "")).casefold()
    return PUNCT.sub("", text)


def aliases(node):
    names = [node.get("name", "")] + list(node.get("aliases", []))
    return {normalize(n) for n in names if normalize(n)}


def match_nodes(baseline, actual):
    by_alias = {}
    for g in actual.get("nodes", []):
        for key in aliases(g):
            by_alias.setdefault(key, []).append(g)
    used = set()
    matches = {}
    for b in baseline.get("nodes", []):
        found = None
        for key in aliases(b):
            for g in by_alias.get(key, []):
                if id(g) not in used:
                    found = g
                    break
            if found is not None:
                break
        if found is not None:
            used.add(id(found))
            matches[b["id"]] = found
    return matches


def score(baseline, actual):
    bnodes = baseline.get("nodes", [])
    gnodes = actual.get("nodes", [])
    matches = match_nodes(baseline, actual)
    b_by_id = {n["id"]: n for n in bnodes}
    matched_pairs = [(b_by_id[bid], g) for bid, g in matches.items()]

    recall = len(matches) / len(bnodes) if bnodes else 0.0
    precision = len(matches) / len(gnodes) if gnodes else 0.0

    classified = [1 for b, g in matched_pairs if normalize(b.get("category")) == normalize(g.get("category"))]
    class_acc = sum(classified) / len(matched_pairs) if matched_pairs else 0.0

    with_parent = [(b, g) for b, g in matched_pairs if b.get("parent_id")]
    good_parent = 0
    for b, g in with_parent:
        bparent = b_by_id.get(b["parent_id"])
        gparent_id = g.get("parent_id")
        gparent = next((n for n in gnodes if n.get("id") == gparent_id), None)
        if not bparent:
            continue
        if gparent is not None:
            parent_aliases = aliases(gparent)
        else:
            parent_aliases = {normalize(gparent_id)}
        if normalize(bparent.get("name")) in parent_aliases:
            good_parent += 1
        elif any(normalize(a) in parent_aliases for a in aliases(bparent)):
            good_parent += 1
    parent_acc = good_parent / len(with_parent) if with_parent else 0.0

    evidenced = sum(1 for n in gnodes if n.get("evidence") or n.get("source") or n.get("origin"))
    evidence_cov = evidenced / len(gnodes) if gnodes else 0.0

    return {
        "baseline_nodes": len(bnodes),
        "generated_nodes": len(gnodes),
        "matched": len(matches),
        "recall": round(recall, 4),
        "precision": round(precision, 4),
        "classification_accuracy": round(class_acc, 4),
        "parent_accuracy": round(parent_acc, 4),
        "evidence_coverage": round(evidence_cov, 4),
        "pack_hit": bool(actual.get("pack_hit", False)),
        "legacy_fallback": int(actual.get("legacy_fallback", 0)),
    }


THRESHOLDS = {
    "cpp":            {"ai": (0.85, 0.75, 0.85, 0.75, 0.90), "degraded": (0.75, 0.70, 0.80, 0.70, 0.80)},
    "python":         {"ai": (0.80, 0.75, 0.80, 0.70, 0.90), "degraded": (0.70, 0.70, 0.75, 0.65, 0.80)},
    "machine-learning": {"ai": (0.80, 0.70, 0.80, 0.70, 0.90), "degraded": (0.70, 0.65, 0.75, 0.65, 0.80)},
    "signal-processing": {"ai": (0.70, 0.70, 0.70, 0.65, 0.85), "degraded": (0.60, 0.65, 0.65, 0.60, 0.75)},
}


def verify(result, topic, mode):
    t = THRESHOLDS.get(topic, THRESHOLDS["signal-processing"])[mode]
    values = (result["recall"], result["precision"], result["classification_accuracy"],
              result["parent_accuracy"], result["evidence_coverage"])
    passed = all(v >= x for v, x in zip(values, t))
    if result.get("pack_hit") and topic == "signal-processing":
        passed = False
    if result.get("legacy_fallback", 0) != 0:
        passed = False
    return passed, {"recall": t[0], "precision": t[1], "classification_accuracy": t[2],
                    "parent_accuracy": t[3], "evidence_coverage": t[4]}


def self_test():
    b = {"nodes": [
        {"id": "a", "name": "程序结构", "aliases": ["main函数"], "category": "基础", "parent_id": None},
        {"id": "b", "name": "指针", "aliases": [], "category": "内存", "parent_id": "a"},
    ]}
    g = {"nodes": [
        {"id": "x", "name": "main 函数", "aliases": [], "category": "基础", "parent_id": None, "origin": "model_generated"},
        {"id": "y", "name": "pointer", "aliases": ["指针"], "category": "内存", "parent_id": "x", "origin": "source_quote"},
        {"id": "z", "name": "无关节点", "aliases": [], "category": "其他", "parent_id": None},
    ]}
    r = score(b, g)
    assert r["matched"] == 2, r
    assert r["recall"] == 1.0, r
    assert abs(r["precision"] - 2 / 3) < 1e-4, r
    assert r["classification_accuracy"] == 1.0, r
    assert r["parent_accuracy"] == 1.0, r
    assert abs(r["evidence_coverage"] - 2 / 3) < 1e-4, r
    print("self-test OK: R=1.0 P=0.6667 C=1.0 H=1.0 E=0.6667")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--self-test", action="store_true")
    ap.add_argument("--baseline")
    ap.add_argument("--actual")
    ap.add_argument("--mode", choices=["ai", "degraded"], default="ai")
    ap.add_argument("--report")
    args = ap.parse_args()

    if args.self_test:
        self_test()
        return 0
    if not args.baseline or not args.actual:
        ap.error("--baseline and --actual required (or use --self-test)")

    baseline = json.loads(Path(args.baseline).read_text(encoding="utf-8"))
    actual = json.loads(Path(args.actual).read_text(encoding="utf-8"))
    topic = actual.get("topic") or baseline.get("topic")
    result = score(baseline, actual)
    passed, thresholds = verify(result, topic, args.mode)
    result.update(topic=topic, mode=args.mode, passed=passed, thresholds=thresholds,
                  baseline_file=str(args.baseline), actual_file=str(args.actual))

    print(json.dumps(result, ensure_ascii=False, indent=2))
    if args.report:
        lines = [
            f"# E12-B 评分结果：{topic} / {args.mode}",
            "",
            f"- 通过：{'是' if passed else '否'}",
            f"- 基准/生成/匹配节点：{result['baseline_nodes']}/{result['generated_nodes']}/{result['matched']}",
            f"- 召回 R：{result['recall']}（阈值 {thresholds['recall']}）",
            f"- 精确 P：{result['precision']}（阈值 {thresholds['precision']}）",
            f"- 分类 C：{result['classification_accuracy']}（阈值 {thresholds['classification_accuracy']}）",
            f"- 父子 H：{result['parent_accuracy']}（阈值 {thresholds['parent_accuracy']}）",
            f"- 证据 E：{result['evidence_coverage']}（阈值 {thresholds['evidence_coverage']}）",
            f"- pack_hit：{result['pack_hit']}；legacy_fallback：{result['legacy_fallback']}",
            "",
        ]
        with Path(args.report).open("a", encoding="utf-8") as fh:
            fh.write("\n".join(lines))
    return 0 if passed else 1


if __name__ == "__main__":
    sys.exit(main())
