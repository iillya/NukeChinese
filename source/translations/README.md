# Nuke 显示词库

`dictionary_ui_zh.json` 和 `dictionary_qm_zh.json` 由 `source/tools/build_dictionary.py` 生成并用于安装，不直接编辑。原先分成八批的 `terms_*.txt` 已合并到 `reviewed_terms_zh.json`；它和 `resource_pairs_zh.json` 是精确译文来源。`numbered_patterns.json` 是编号模板来源，`retained_terms.json` 记录有意保留原文的标识。

其余 `official_*`、`live_*` 和 `furnace_*` JSON 仍分别保存官方示例、实机控件和 Furnace 提示的审校结果；相应采集工具和回归测试直接使用这些文件，因此保留其来源边界。最终安装包只收录生成的界面词典和 Qt 词典，不包含这些审校输入。

`numbered_patterns.json` 保存已核对的编号系列。每条原文和译文各含一个 `%1`；运行时只对**整段原文**中的 1～6 位 ASCII 数字匹配，并原样保留数字（包括前导零）。精确词条优先，因此个别编号若有不同译法，仍可单独覆盖。这个规则只替换界面显示，不修改节点、参数、工程或模型数据。

剩余的同形数字词条逐组复核后保留精确匹配：相机型号、胶片规格、色彩空间和预设名称是具体标识；`Axis1`、`Camera1` 等节点名已有独立的原生节点规则；`point2d` 与 `point3d` 含义不同；`user1`～`user4` 的现有译法不一致；`Channel Count: 25` 等个别数值有与通用模板不同的审校译法。新增编号模板前，先核对同系列每条译文，再运行 `python source/tools/build_dictionary.py`、`python source/tests/test_dictionary.py` 和运行时测试。
