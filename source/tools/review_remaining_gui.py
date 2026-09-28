"""Materialize human-reviewed GUI captions from the native 534-node sweep."""

import json
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "source"))
from tools.build_dictionary import checked_pair, read_reviewed_json, write

BOLD_LABELS = {
    "create_group_toolbar": "创建组", "interactMode": "交互模式",
    "meta_key_toolbar": "修饰键", "toolbarPreviewTexture": "预览纹理",
    "toolbar_addmatte_panelDropped": "添加遮罩", "toolbar_addoverlay_panelDropped": "添加叠加区域",
    "toolbar_holdShadow_panelDropped": "保留阴影", "toolbar_key": "键控",
    "toolbar_matchcolor_panelDropped": "匹配颜色", "toolbar_matchshadow_panelDropped": "匹配阴影",
    "toolbar_paint_color_panelDropped": "绘制颜色", "toolbar_removenoise_panelDropped": "去除噪点",
    "toolbar_removeoverlay_panelDropped": "移除叠加区域", "toolbar_removespill_panelDropped": "去除溢色",
    "toolbar_restoreDetail_panelDropped": "恢复细节", "toolbar_restorespill_panelDropped": "恢复溢色",
    "toolbar_screen_panelDropped": "背景屏幕", "toolbar_show_transform_handle": "显示变换手柄",
    "toolbar_source_reset": "重置源图像", "toolbar_source_transform_rotate": "旋转源图像",
    "toolbar_source_transform_scale": "缩放源图像", "toolbar_source_transform_skewX": "沿 X 倾斜源图像",
    "toolbar_source_transform_skewY": "沿 Y 倾斜源图像",
    "toolbar_source_transform_translate": "移动源图像", "toolbox": "工具箱",
    "userTracksMatchEnforcedLink": "强制匹配用户轨迹", "zoomMagnification": "缩放倍率",
}

TRACK_MOTION = (
    "约束序列中跟踪的运动类型。使用{sep}<b>T</b> 跟踪平移，{sep}<b>S</b> 跟踪缩放，"
    "{sep}<b>R</b> 跟踪旋转，{sep}<b>Sh</b> 跟踪剪切，{sep}<b>P</b> 跟踪透视变化（默认）。"
)


def rich_body(source):
    label, body = source.split("</b><br>", 1)
    name = label.removeprefix("<b>")
    if body == "Stop tracking.<br>Hot key: Esc":
        return "停止跟踪。<br>快捷键：Esc"
    if body == "Stop Tracking.":
        return "停止跟踪。"
    if body == "Track the next frame.<br>Hot key: C":
        return "跟踪下一帧。<br>快捷键：C"
    if body == "Track the previous frame.<br>Hot key: X":
        return "跟踪上一帧。<br>快捷键：X"
    if body == "Track to the first frame.<br>Hot key: Z":
        return "跟踪到首帧。<br>快捷键：Z"
    if body == "Track to the last frame.<br>Hot key: V":
        return "跟踪到末帧。<br>快捷键：V"
    if body == "Reset rotation.":
        return "重置旋转。"
    if name == "grab_pattern":
        if not body.startswith("Use this when auto-tracking to grab the pattern"):
            raise ValueError(f"Different grab_pattern tooltip: {source}")
        return ("自动跟踪时，抓取当前帧中选定跟踪器的图案。<p>如果图案已变化，且希望强制跟踪器使用"
                "当前图案而不设置关键帧，可使用此功能。")
    if name == "key_track_all":
        return "对所有选定跟踪器跨全部关键帧开始基于关键帧的跟踪。<br>快捷键：Shift+V"
    if name == "key_track_current":
        return "对所有选定跟踪器，仅在与当前帧相关的关键帧之间开始基于关键帧的跟踪。<br>快捷键：Shift+C"
    if name == "rigidity":
        return ("数值越高，跟踪网格越刚性。<br>数值越低，网格越贴合 SmartVector 运动。")
    if name == "toolbar_visibility_auto":
        return ("覆盖样条线的显示方式。'auto' 会按当前输出显示相关网格："
                "<br>&nbsp;- source -&gt; 源网格"
                "<br>&nbsp;- source warped -&gt; 目标网格"
                "<br>&nbsp;- destination -&gt; 目标网格"
                "<br>&nbsp;- destination warped -&gt; 源网格"
                "<br>&nbsp;- morph -&gt; 两个网格")
    if name.startswith("track_motion_"):
        sep = "<p>" if "<p>" in body else "<br>"
        return TRACK_MOTION.format(sep=sep)
    raise ValueError(f"Unreviewed rich tooltip: {source}")


def main():
    observed = json.loads((ROOT / "source/review/gui_inventory_native_20260928.json").read_text(encoding="utf-8"))["words"]
    out = ROOT / "source/translations/live_gui_review_zh.json"
    payload = read_reviewed_json(out) if out.exists() else {
        "schema": "sp-translation-v1", "translations": {},
    }
    translations = dict(payload["translations"])

    def add(source, target):
        checked_pair(source, target, "native GUI review")
        if source in translations and translations[source] != target:
            raise ValueError(f"Conflicting reviewed GUI translation: {source!r}")
        translations[source] = target

    for source in observed:
        simple = re.fullmatch(r"<b>([^<]+)</b>", source)
        if simple and simple.group(1) in BOLD_LABELS:
            add(source, "<b>" + BOLD_LABELS[simple.group(1)] + "</b>")
        elif source.startswith("<b>") and "</b><br>" in source:
            try:
                translated_body = rich_body(source)
            except ValueError:
                continue
            label, _ = source.split("</b><br>", 1)
            add(source, label + "</b><br>" + translated_body)
        elif source.startswith(("Persistent Preview\n\nPreview options:",
                                "Preview off\n\nPreview options:",
                                "Preview on\n\nPreview options:")):
            title = source.split("\n", 1)[0]
            title_zh = {"Persistent Preview": "持续预览", "Preview off": "预览关闭",
                        "Preview on": "预览开启"}[title]
            add(source, (
                title_zh + "\n\n预览选项：\n"
                "        off：不显示预览，适用于预览较慢的复杂脚本\n"
                "         on：拖动点时显示实时 OpenGL 预览，便于定位\n"
                " persistent：渲染时继续显示预览，便于反复调整"
            ))
    payload["translations"] = translations
    write(out, payload)
    print(f"reviewed rich and identifier display labels {len(translations)}")


if __name__ == "__main__":
    main()
