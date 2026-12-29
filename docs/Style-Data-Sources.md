# 风格规则包来源

## mars_classic 4.0.0

- 数据：resources/styles/mars_classic.json，UTF-8，无 BOM，作为 Qt 资源内置。许可为 GPL-3.0-or-later。
- 覆盖：4099 条字符规则、38 条词组规则，共 4137 条；3818 条规则有多个候选，最多 5 个；共 8802 个候选；2 个成对行装饰。
- 权重：保留原规则的顺序与权重；词库按推荐顺序，第一到第三个写法为 80、40、20。
- 分组：core/extended/expressive 保留，dictionary 在三档强度中启用。轻度替换率 4500/10000；中度、重度 10000/10000；重度保留成对行装饰。
- SHA-256：848d6f99af6ef61a38419b8e3db36bb4b2dc37963a6c5451ccda21f591167b8d。

| 来源 | 位置或固定版本 | 许可 |
|---|---|---|
| 原有整理 | curation/mars_classic_base.json | MIT |
| [zang-ai-sans](https://github.com/vusiif/zang-ai-sans) | v1.5.0，93f8b624f32464a0e3c53cb4cbe0eeb53f6acc01，主库和扩展库 | GPL-3.0-or-later，声明见 curation/zang-ai-sans/NOTICE.txt |

以前的版本用过别的火星文词典，4.0.0 已全部移除。

## 更新词库

词条只在 zang-ai-sans 仓库里改，这里的文件是原样复制的，不要直接编辑。

1. 从新版本复制 `own_dictionary.tsv`、`own_dictionary_ext.tsv`、`NOTICE.txt` 和 `data/licenses/unicode-license.txt` 到 `resources/styles/curation/zang-ai-sans/`。
2. 改 `scripts/Merge-Martian-Dictionaries.py` 开头的 `DICTIONARY`（版本、提交、SHA-256）和 `VERSION`，并更新 `resources/styles/DATA-NOTICES.txt` 里的版本。
3. 运行 `python scripts/Merge-Martian-Dictionaries.py` 生成规则包，再运行 `python scripts/Generate-Style-Goldens.py` 更新固定样例。
4. 重新编译。测试从合并报告读取规则数，不用改测试。

## 合并与审计

scripts/Merge-Martian-Dictionaries.py 核对词库文件的 SHA-256，确定性生成规则包、merge_report.json 和 reverse_candidates.json；`--check` 验证生成文件，`--self-test` 另查映射覆盖、原词组保留、候选去重和顺序无关性。构建时执行校验，不联网。

反向索引有 7914 个目标，其中 800 个对应多个源文本。火星文本来就有大量重复写法，还原只能尽力，不保证无损；字形、谐音和趣味替换也不保证语义等价。

tests/data/style-demo.json 是演示规则，仅用于算法回归。正式包的固定样例在 style-release-goldens.json，由独立的 scripts/Generate-Style-Goldens.py 计算；该脚本只处理指定的简单样例，不是通用 Unicode 分段实现。
