# Nuke 显示词库

`dictionary_ui_zh.json` 和 `dictionary_qm_zh.json` 由 `source/tools/build_dictionary.py` 生成，不直接编辑。`terms_*.txt` 是人工审校的短词条；其他 `*_zh.json` 保存从 Nuke 资源、官方文档和实机控件核对过的精确原文与译文。

`numbered_patterns.json` 保存已核对的编号系列。每条原文和译文各含一个 `%1`；运行时只对**整段原文**中的 1～6 位 ASCII 数字匹配，并原样保留数字（包括前导零）。精确词条优先，因此个别编号若有不同译法，仍可单独覆盖。这个规则只替换界面显示，不修改节点、参数、工程或模型数据。

剩余的同形数字词条逐组复核后保留精确匹配：相机型号、胶片规格、色彩空间和预设名称是具体标识；`Axis1`、`Camera1` 等节点名已有独立的原生节点规则；`point2d` 与 `point3d` 含义不同；`user1`～`user4` 的现有译法不一致；`Channel Count: 25` 等个别数值有与通用模板不同的审校译法。新增编号模板前，先核对同系列每条译文，再运行 `python source/tools/build_dictionary.py`、`python source/tests/test_dictionary.py` 和运行时测试。
