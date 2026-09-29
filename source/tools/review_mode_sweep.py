"""Promote reviewed NukeX/Studio GUI strings without altering project data."""

import json
from pathlib import Path
from build_dictionary import write

ROOT = Path(__file__).resolve().parents[2]
SOURCE = ROOT / "source/review/gui_inventory_modes_20260928.json"
DEST = ROOT / "source/translations/live_gui_review_zh.json"
RETAINED = ROOT / "source/translations/retained_terms.json"

EDITORIAL_SUFFIX = (
    "All editorial toolbar items are accessed by multiple taps of a hotkey\n"
    "specific to that sub menu. Each tap corresponds to the next one on\n"
    "the list - one tap for the first, two taps for the second, etc."
)
EDITORIAL_ZH = "编辑工具栏中的工具可通过连续按对应子菜单的快捷键切换：按一次选第一项，按两次选第二项，依此类推。"

TOOLTIP_BODIES = {
    "Effects Selector:": "特效选择：单击时间线中的轨道项或软特效；只选择软特效，可配合 Shift 或框选多项。双击所选特效可打开属性。",
    "Join:": "连接：单击带红色连接箭头的成对入点和出点，可将同一源素材中相邻的两段合为一段。",
    "Move/Trim:": "移动/修剪：将光标移到片段或剪辑点上，可移动片段或修剪片段边界。",
    "Multi Tool:": "多功能工具：可移动、滑移、滑动片段，也可修剪、波纹编辑和滚动编辑。将光标移到片段中央可移动；移到片段底部可滑移；移到顶部可滑动；移到剪辑点内侧可修剪，按住 Alt 可进行波纹编辑；移到成对剪辑点可滚动编辑。待光标变化后拖动。",
    "Razor All:": "全部切割：在时间线的目标帧单击，将该位置的所选片段切为两段。",
    "Razor:": "切割：在目标轨道和帧单击，将该帧处的片段切为两段。",
    "Retime Clip:": "片段重定时：拖动入点或出点，调整片段时长并相应改变播放速度。",
    "Ripple Edit:": "波纹编辑：拖动入点或出点以延长或缩短片段，后续轨道项会随之移动；遇到片段碰撞时停止。",
    "Roll Edit:": "滚动编辑：拖动成对的出点和入点，在保持两段总时长不变的情况下移动剪辑点；达到可用素材边界时停止。",
    "Select All Tracks Left:": "选择所有轨道左侧：在时间线的目标帧单击，选择所有轨道中该位置之前的片段；可拖动所选片段。",
    "Select All Tracks Right:": "选择所有轨道右侧：在时间线的目标帧单击，选择所有轨道中该位置之后的片段；可拖动所选片段。",
    "Select All in Track:": "选择轨道全部片段：单击目标轨道，选择其中全部片段；可拖动所选片段。",
    "Select Track to Left:": "选择轨道左侧：单击目标轨道和帧，选择该轨道中此位置之前的片段；可拖动所选片段。",
    "Select Track to Right:": "选择轨道右侧：单击目标轨道和帧，选择该轨道中此位置之后的片段；可拖动所选片段。",
    "Select:": "选择：单击时间线中的片段，也可框选或按住 Shift 选择多个片段；此工具不修改所选片段。",
    "Slide Clip:": "滑动片段：拖动片段可改变它在时间线上的位置，所显示的素材区间不变；相邻片段会调整边界以填补空隙，达到可用素材边界时停止。",
    "Slip Clip:": "滑移片段：拖动片段可改变所显示的素材区间，片段在时间线上的位置不变；达到可用素材边界时停止。",
}

EXACT = {
    "<b>monitorOutViewer</b><br>Select the Timeline Viewer to feed to the output monitor using the source viewer dropdown. Selecting Active Viewer always displays the Viewer that is currently selected in the workspace.": "<b>monitorOutViewer</b><br>通过源检视器下拉菜单选择向输出监视器发送画面的时间线检视器。选择“活动检视器”时，始终显示工作区中当前选中的检视器。",
    "<p>Add a note: a space to follow up on an annotation.</p><ul><li>Use Ctrl/Cmd + Enter to finish writing</li><li>Use *text* for italic, **text** for bold</li><li>Create numbered lists by using 1., 2. etc, and for bullet list use a dash followed by a space</li><li>A new line requires two enters</li><li>Write in any language</li></ul>": "<p>添加备注：在此补充批注的后续内容。</p><ul><li>按 Ctrl/Cmd + Enter 完成输入</li><li>用 *文本* 表示斜体，**文本** 表示粗体</li><li>用 1.、2. 等创建编号列表；用短横线加空格创建项目符号列表</li><li>按两次 Enter 换行</li><li>可使用任意语言输入</li></ul>",
    "Active Viewer (Viewer)": "活动检视器（Viewer）",
    "Planar-track": "平面跟踪",
    "Save Project (Tag Presets)": "保存工程（标签预设）",
    "Save Project As (Tag Presets)": "工程另存为（标签预设）",
    "Save Project As (Tag Presets)...": "工程另存为（标签预设）...",
    "Timeline Tool Group 1": "时间线工具组 1",
    "Timeline Tool Group 2": "时间线工具组 2",
    "Timeline Tool Group 3": "时间线工具组 3",
    "Timeline Tool Group 4": "时间线工具组 4",
    "Timeline Tool Group 5": "时间线工具组 5",
    "Untitled - NukeX": "未命名 - NukeX",
    "Untitled [modified] - NukeX": "未命名 [已修改] - NukeX",
    "cycleContactSheetMode": "切换接触表模式",
    "invert & add": "反相并添加",
    "invert && add": "反相并添加",
    "resetContactSheet": "重置接触表",
    "sendToContactSheet": "发送到接触表",
    "toggleSelectionModeContactSheet": "切换接触表选择模式",
}

TECHNICAL = {
    "NukeStudio 17.1v2", "TC", "ms", "rec1886 (default)",
    "rec709 (default)", "sRGB (default)", "sRGBf (default)",
    "1024x778 1K_Super_35(full-ap)", "1280x720 HD_720",
    "1828x1556 (2.00) 2K_Cinemascope", "1920x1080 HD_1080",
    "2048x1080 2K_DCP", "2048x1556 2K_Super_35(full-ap)",
    "3656x3112 (2.00) 4K_Cinemascope", "3840x2160 UHD_4K",
    "4096x2160 4K_DCP", "4096x3112 4K_Super_35(full-ap)",
    "720x486 (0.91) NTSC", "720x486 (1.21) NTSC_16:9",
    "720x576 (1.09) PAL", "720x576 (1.46) PAL_16:9",
    "914x778 (2.00) 1K_Cinemascope",
}


def main():
    # Use the durable captured inventory. The generated uncovered report becomes
    # empty after review and must not be the input to a repeatable review step.
    observed = json.loads(SOURCE.read_text(encoding="utf-8"))["words"]
    payload = json.loads(DEST.read_text(encoding="utf-8"))
    translations = payload["translations"]
    earlier_reviews = {}
    for name in (
        "resource_pairs_zh.json", "official_documentation_notes_zh.json",
        "official_toolset_notes_zh.json", "live_tooltip_wrappers_zh.json",
        "reviewed_terms_zh.json",
    ):
        path = DEST.with_name(name)
        earlier_reviews.update(json.loads(path.read_text(encoding="utf-8"))["translations"])
    # Some captured tooltips already have a detailed human translation. Keep
    # those entries in their original source, with no conflicting duplicate.
    for source in list(translations):
        if source in earlier_reviews and translations[source] != earlier_reviews[source]:
            del translations[source]
    retained = json.loads(RETAINED.read_text(encoding="utf-8"))
    if not set(EXACT).issubset(observed):
        raise ValueError(f"Missing exact mode labels: {set(EXACT) - set(observed)}")
    keep = set()
    reviewed_tooltips = set()
    reviewed_pages = set()
    for source in observed:
        if source in earlier_reviews:
            continue
        if source in EXACT:
            translations[source] = EXACT[source]
        elif source.startswith("Contact Sheet Go To Page "):
            page = source.removeprefix("Contact Sheet Go To Page ")
            if page.isdecimal():
                translations[source] = f"接触表跳转到第 {page} 页"
                reviewed_pages.add(page)
        elif EDITORIAL_SUFFIX in source:
            prefix = source.split(":", 1)[0] + ":"
            if prefix not in TOOLTIP_BODIES:
                raise ValueError(f"Unreviewed editorial tooltip: {prefix}")
            shortcut = source.split(EDITORIAL_SUFFIX, 1)[1]
            if shortcut and shortcut not in {" E", " Q", " R", " T", " W"}:
                raise ValueError(f"Unreviewed editorial shortcut: {shortcut!r}")
            translations[source] = TOOLTIP_BODIES[prefix] + "\n\n" + EDITORIAL_ZH + shortcut
            reviewed_tooltips.add(prefix)
        elif source in TECHNICAL:
            keep.add(source)
    if reviewed_tooltips != TOOLTIP_BODIES.keys() or not {
        str(i) for i in range(1, 11)
    }.issubset(reviewed_pages):
        raise ValueError("Incomplete captured editorial tooltips or page actions")
    if not TECHNICAL.issubset(keep) or len(keep) != 22:
        raise ValueError("Changed technical identifier set requires review")
    retained["mode_sweep_technical_values"] = sorted(keep)
    write(DEST, payload)
    write(RETAINED, retained)
    print(f"reviewed={len(translations)} retained={len(retained['mode_sweep_technical_values'])}")


if __name__ == "__main__":
    main()
