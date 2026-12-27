# 风格规则包来源

## mars_classic 3.0.0

- 数据：resources/styles/mars_classic.json，UTF-8，无 BOM，作为 Qt 资源内置。
- 覆盖：3283 条字符规则、38 条词组规则，共 3321 条；304 条规则有多个候选，最多 4 个；共 3631 个候选；2 个成对行装饰。
- 权重：保留原规则的顺序与权重；自建词库的候选为 80，marspeak 新增的候选为 40。
- 分组：core/extended/expressive 保留，dictionary 在三档强度中启用。轻度替换率 4500/10000；中度、重度 10000/10000；重度保留成对行装饰。
- SHA-256：740f2f0fae74d6653c2d382cc82e6db5d15ce23f62fd281532fee8b6abf951f7。

| 来源 | 位置或固定版本 | 许可 |
|---|---|---|
| 原有整理 | curation/mars_classic_base.json | MIT |
| 自建词库 | curation/own_dictionary.tsv | MIT |
| [Natane0808/marspeak](https://github.com/Natane0808/marspeak) | 25899658398d799b33dbc924e69038db21a4ac88，lib/data/marspeak.tsv | MIT，保留 Natane 原许可 |

2.0.0 曾含一份 Gist 和 MartianText 仓库的数据，两者都没有许可声明，3.0.0 已移除。合并脚本遇到没有许可的来源会直接报错。

## 往自建词库里加词条

1. 编辑 `resources/styles/curation/own_dictionary.tsv`，每行一条：`原文<Tab>火星文`，多个写法用空格隔开。原文可以是单字或词组。
2. 运行 `python scripts/Merge-Martian-Dictionaries.py` 生成规则包，再运行 `python scripts/Generate-Style-Goldens.py` 更新固定样例。
3. 重新编译。测试从合并报告读取规则数，不用改测试。

只写自己整理的内容，或来源明确允许再分发的内容；不要从没有许可的词典里整批抄录。原文已有规则时，新写法会加到它的候选里。

## 合并与审计

curation/dictionary_references.json 保存来源、固定版本、原始文件 SHA-256 和每个映射。scripts/Merge-Martian-Dictionaries.py 确定性生成规则包、merge_report.json 和 reverse_candidates.json；`--check` 验证生成文件，`--self-test` 另查映射覆盖、原词组保留、候选去重和顺序无关性。构建时执行校验，不联网，不执行上游代码。

反向索引有 3619 个目标，其中 12 个对应多个源文本。多字对应同一火星字，或原输入本来就含火星字时，都不能凭映射保证无损往返；字形、谐音和趣味替换也不保证语义等价。

tests/data/style-demo.json 是演示规则，仅用于算法回归。正式包的固定样例在 style-release-goldens.json，由独立的 scripts/Generate-Style-Goldens.py 计算；该脚本只处理指定的简单样例，不是通用 Unicode 分段实现。
