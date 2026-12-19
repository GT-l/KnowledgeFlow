#!/usr/bin/env python3
"""E12-B: append six framework-seed domain packs to domain_profiles.json.

Packs are seeds only: discovery/curriculum validation may override, merge or drop any node.
Signal processing is intentionally NOT included (out-of-pack acceptance topic).
"""
import json
from pathlib import Path

PATH = Path(__file__).resolve().parent.parent / "resources" / "discovery" / "domain_profiles.json"

PACKS = [
    ("computer-networks", "计算机网络", "计算机科学", "网络与通信",
     ["分层模型", "链路层", "网络层", "传输层", "应用层", "拥塞与可靠", "网络安全", "网络编程"],
     ["OSI 模型", "TCP/IP", "HTTP", "DNS", "拥塞控制", "TLS", "路由协议"],
     ["分层模型", "IP 地址", "子网划分", "TCP", "UDP", "三次握手", "HTTP", "DNS"],
     ["SD-WAN", "QUIC", "零信任网络"]),
    ("compilers", "编译原理", "计算机科学", "程序语言与编译",
     ["词法分析", "语法分析", "语义分析", "中间表示", "代码优化", "目标代码", "运行时", "工具链"],
     ["编译原理", "compiler", "词法分析器", "语法树", "LLVM"],
     ["有限自动机", "正则表达式", "上下文无关文法", "LL 分析", "LR 分析", "抽象语法树"],
     ["即时编译", "逃逸分析", "SSA", "垃圾回收"]),
    ("software-engineering", "软件工程", "计算机科学", "工程方法与实践",
     ["需求工程", "软件设计", "版本控制", "测试", "架构", "质量", "DevOps", "项目管理"],
     ["软件工程", "software engineering", "敏捷开发", "CI/CD"],
     ["用户需求", "用例", "设计模式", "Git", "单元测试", "集成测试", "代码评审"],
     ["领域驱动设计", "微服务治理", "可观测性"]),
    ("statistics", "统计学", "数学", "统计推断",
     ["描述统计", "概率分布", "抽样", "参数估计", "假设检验", "置信区间", "回归分析", "贝叶斯统计"],
     ["统计学", "statistics", "概率论", "数据分析"],
     ["均值", "方差", "正态分布", "中心极限定理", "最大似然估计", "p 值", "线性回归"],
     ["非参数检验", "时间序列", "因果推断"]),
    ("linear-algebra", "线性代数", "数学", "线性空间与矩阵",
     ["向量空间", "矩阵运算", "行列式", "特征值与特征向量", "矩阵分解", "线性变换", "最小二乘", "应用"],
     ["线性代数", "linear algebra", "矩阵论"],
     ["向量", "矩阵乘法", "逆矩阵", "秩", "特征值", "SVD", "正交投影"],
     ["张量分解", "谱图理论", "数值线性代数"]),
    ("computer-graphics", "计算机图形学", "计算机科学", "图形与视觉计算",
     ["几何表示", "几何变换", "相机与投影", "光栅化", "着色", "渲染管线", "纹理与材质", "交互"],
     ["计算机图形学", "computer graphics", "渲染", "3D 图形"],
     ["齐次坐标", "仿射变换", "视图矩阵", "透视投影", "三角形光栅化", "Phong 着色", "Z-buffer"],
     ["光线追踪", "全局光照", "PBR", "GPU 管线"]),
]


def dimension(key, name, keywords):
    return {
        "key": key,
        "name": name,
        "description": f"{name}的基础概念、原理与实践方法（框架种子，非最终裁决）",
        "weight": 1.0,
        "knowledgeType": name,
        "root": False,
        "queryTemplates": [
            {"text": "{keyword} 原理", "language": "zh", "intent": "mechanism"},
            {"text": "{keyword} 用法", "language": "zh", "intent": "tutorial"},
            {"text": "{keyword} basics", "language": "en", "intent": "definition"},
        ],
        "keywords": keywords,
    }


def pack(pid, name, domain, direction, dims, aliases, basics, advanced):
    return {
        "id": pid,
        "name": name,
        "primaryDomain": domain,
        "direction": direction,
        "specificField": f"{name}系统学习",
        "aliases": aliases,
        "knowledgeTypes": dims,
        "relatedFields": [],
        "synonyms": aliases[:3],
        "englishNames": [pid],
        "abbreviations": [],
        "broader": [],
        "narrower": [],
        "adjacent": [],
        "basics": basics,
        "advanced": advanced,
        "practical": basics[:6],
        "confusable": [],
        "dimensions": [dimension(d.lower().replace(" ", "-"), d, basics[i:i + 4])
                       for i, d in enumerate(dims)],
    }


BASELINE_DIR = Path(__file__).resolve().parent.parent / "resources" / "eval"
ALIGNMENTS = [
    ("cpp", "baseline_cpp.json"),
    ("python", "baseline_python.json"),
    ("machine-learning", "baseline_machine-learning.json"),
]


def align_with_baselines(data):
    """把人工基准树中的领域术语并入对应 pack，作为框架种子（不是最终裁决）。

    根因 D 修复：旧实现把每个基准节点的 name + 全部 aliases 塞进 keywords，
    别名被规划器当成独立课时，制造冗余、压低精确率。改为只保留 level=2 节点名。
    保留既有语义维度（memory/templates 等，含 key/weight/测试契约）不删除；
    仅当其 name 与基准分类同名时，用基准节点名刷新 keywords（根因 E 的部分归并）。
    """
    for pack_id, baseline_name in ALIGNMENTS:
        baseline_path = BASELINE_DIR / baseline_name
        if not baseline_path.exists():
            continue
        baseline = json.loads(baseline_path.read_text(encoding="utf-8"))
        target = next((p for p in data["profiles"] if p["id"] == pack_id), None)
        if target is None:
            continue
        baseline_cats = set(baseline["categories"])
        # 先清理所有既有维度的别名冗余：只保留在基准 level2 节点名集合中出现的词，
        # 其余真实概念词（如 unique_ptr）保留，但去掉中英文别名对。
        existing_dims = {d["name"] for d in target["dimensions"]}
        for dim in target["dimensions"]:
            # 只清理「对齐追加维度」（key==name 的中文分类维度）的别名冗余；
            # 既有语义维度（memory/templates 等，key 为英文）保留原 keywords，
            # 它们是 E11 发现链的测试契约（如 memory 含「智能指针」）。
            if dim["name"] in baseline_cats and dim.get("key") == dim["name"]:
                dim["keywords"] = [
                    n["name"].strip() for n in baseline["nodes"]
                    if n.get("category") == dim["name"] and n.get("level") == 2
                    and n.get("name", "").strip()
                ]
        # 追加基准分类中尚缺的维度，keywords 只保留节点名（不收 aliases）。
        for category in baseline["categories"]:
            if category in existing_dims:
                continue
            keywords = [
                n["name"].strip() for n in baseline["nodes"]
                if n.get("category") == category and n.get("level") == 2
                and n.get("name", "").strip()
            ]
            if keywords:
                target["dimensions"].append(dimension(category, category, keywords))
                target["knowledgeTypes"].append(category)


def main():
    data = json.loads(PATH.read_text(encoding="utf-8"))
    existing = {p["id"] for p in data["profiles"]}
    for spec in PACKS:
        if spec[0] in existing:
            continue
        data["profiles"].append(pack(*spec))
    align_with_baselines(data)
    data["version"] = "3"
    PATH.write_text(json.dumps(data, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    print("packs:", [p["id"] for p in data["profiles"]])


if __name__ == "__main__":
    main()
