"""Consolidate coverage evidence; unverified candidates are never called covered."""

import csv
import json
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]


def main():
    sys.path.insert(0, str(ROOT / 'source'))
    from tools.build_dictionary import (
        collect_display_candidates,
        is_retained,
        native_node_instance_pattern,
        retained_groups,
    )
    out = ROOT / 'source/review/consolidated'
    out.mkdir(exist_ok=True)
    inv, priority, categories = collect_display_candidates()
    ui = json.loads(
        (ROOT / 'source/translations/dictionary_ui_zh.json').read_text(encoding='utf-8')
    )['translations']
    qt = json.loads(
        (ROOT / 'source/translations/dictionary_qm_zh.json').read_text(encoding='utf-8')
    )['translations']
    lookup = {**qt, **ui}
    groups = retained_groups()
    membership = {}
    for group, terms in groups.items():
        for term in terms:
            membership.setdefault(term, []).append(group)
    retained_set = set(membership)
    native_instance = native_node_instance_pattern()
    category = {}
    for name, terms in categories.items():
        for term in terms:
            category.setdefault(term, []).append(name)

    def origins(s):
        value = inv.get(s, [])
        return value if isinstance(value, list) else [str(value)]

    def row(s, state):
        return {
            'source': s,
            'translation': lookup.get(s, ''),
            'state': state,
            'categories': ' | '.join(category.get(s, [])),
            'origins': ' | '.join(map(str, origins(s))),
            'retained_groups': ' | '.join(membership.get(s, [])),
        }

    def write_csv(name, rows):
        with (out / name).open('w', encoding='utf-8-sig', newline='') as f:
            writer = csv.DictWriter(f, fieldnames=[
                'source', 'translation', 'state', 'categories', 'origins', 'retained_groups',
            ])
            writer.writeheader()
            writer.writerows(rows)

    identified = []
    retained = []
    uncovered = []
    raw = []
    readable = []
    for s in sorted(inv):
        if s in priority:
            if s in lookup:
                state = 'translated_catalog_only'
            elif native_instance.fullmatch(s):
                state = 'display_rule_node_instance'
            elif s in membership:
                state = 'retained_needs_semantic_review'
            elif is_retained(s, retained_set):
                state = 'notation_retained'
            else:
                state = 'confirmed_candidate_untranslated'
            record = row(s, state)
            identified.append(record)
            if state == 'retained_needs_semantic_review':
                retained.append(record)
            elif state == 'confirmed_candidate_untranslated':
                uncovered.append(record)
        elif s not in lookup:
            raw.append(row(s, 'resource_candidate_not_confirmed_ui'))
            if (
                re.search(r'[A-Za-z]{3,}\s+[A-Za-z]{3,}', s)
                and not re.search(r'::|[{}]|\\|https?://|#include|\b(?:class|struct|template)\b', s)
                and len(s) < 700
            ):
                readable.append(row(s, 'readable_resource_candidate_requires_ui_confirmation'))
    core = {'Nuke17.1.exe', 'UI.dll', 'nuke-17.1.2.dll', 'studio-17.1.2.dll', 'DDImage.dll'}
    core_rows = [r for r in readable if any(o in core for o in origins(r['source']))]
    write_csv('identified_ui.csv', identified)
    write_csv('retained_display_review.csv', retained)
    write_csv('confirmed_missing.csv', uncovered)
    write_csv('resource_candidates.csv', raw)
    write_csv('readable_resource_candidates.csv', readable)
    write_csv('core_readable_candidates.csv', core_rows)
    summary = {
        'ui_catalog_entries': len(ui),
        'qt_catalog_entries': len(qt),
        'identified_ui': len(identified),
        'identified_translated': sum(r['state'] == 'translated_catalog_only' for r in identified),
        'identified_node_instance_rule': sum(r['state'] == 'display_rule_node_instance' for r in identified),
        'retained_for_review': len(retained),
        'identified_missing': len(uncovered),
        'outside_priority_untranslated_resource_candidates': len(raw),
        'readable_resource_candidates': len(readable),
        'core_readable_candidates': len(core_rows),
        'category_counts': {k: len(v) for k, v in categories.items()},
        'limits': [
            'Catalog coverage is not visual verification.',
            'Resources include diagnostics, libraries, metadata and non-UI strings.',
            'Retained groups record prior decisions, not proof that every term should remain English.',
            'Conditional dialogs and third-party plugin UI are not exhaustively exercised.',
        ],
    }
    (out / 'summary.json').write_text(json.dumps(summary, ensure_ascii=False, indent=2) + '\n', encoding='utf-8')
    text = f"# Nuke 汉化缺口总清单\n\n本清单合并现有界面采集与安装资源，不以词典条数证明界面完整。\n\n| 核查范围 | 数量 | 状态 |\n|---|---:|---|\n| 已识别界面候选 | {len(identified)} | 见 identified_ui.csv |\n| 已有翻译的界面候选 | {summary['identified_translated']} | 词典命中，未等同逐项显示验证 |\n| 旧保留决定待复审 | {len(retained)} | 见 retained_display_review.csv |\n| 已识别且没有翻译或保留决定 | {len(uncovered)} | 见 confirmed_missing.csv |\n| 优先范围之外的未译资源候选 | {len(raw)} | 包含非界面内容，不算确认缺词 |\n| 其中可读英文候选 | {len(readable)} | 见 readable_resource_candidates.csv |\n| 其中主程序与核心模块候选 | {len(core_rows)} | 见 core_readable_candidates.csv |\n\n## 后续批量核查顺序\n\n1. 核心模块的可读资源候选：确认菜单、弹窗、提示和说明，剔除调试与库内部消息；确认后进入强制覆盖检查。\n2. 旧保留决定：结合记录的实际控件和用途复审，不以英文标识外观决定保留。\n3. 插件资源候选：按模块核查，记录无法加载、依赖缺失及条件触发页面。\n4. 实际显示验证：区分词典缺词与绘制路径漏接；验证中文切换和模型原始值。\n5. 汇总完成后统一打包。\n\n## 尚未覆盖验证的范围\n\n动态注册菜单的完整运行时树；首选项的条件页面；文件打开、导入、导出、渲染与许可相关弹窗；Hiero/Studio 工作区；第三方插件；按输入数据出现的下拉选项。已有节点面板采集并不能替代这些范围。\n\n## 使用清单\n\n每份 CSV 保存英文原文、翻译、状态、类别、安装资源或控件来源及旧保留分组。全部候选均保留，不将筛选后未处理的部分称为覆盖完成。词典现有 {len(ui)} 条 UI 与 {len(qt)} 条 Qt 翻译；本轮整理清单并更新翻译源词典，未重新生成安装包。\n"
    (out / 'README.md').write_text(text, encoding='utf-8')
    print(json.dumps(summary, ensure_ascii=False))


if __name__ == '__main__':
    main()
