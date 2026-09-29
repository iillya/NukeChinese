"""Run only in a new disposable GUI script; deletes its fixture nodes.

Reads native Qt display properties for confirmed node factories. Never open a
user composition for this inventory. Does not save a Nuke script or preferences.
"""

import json
import os
from pathlib import Path
import nuke
try:
    from PySide6 import QtCore, QtWidgets
except ImportError:  # Nuke 15 uses Qt 5 / PySide2.
    from PySide2 import QtCore, QtWidgets

if os.environ.get("NUKE_CHINESE_INVENTORY") != "1" or nuke.root().name() != "Root":
    raise RuntimeError(
        "GUI inventory requires an explicitly enabled empty disposable session"
    )
if any(node.Class() != "Viewer" for node in nuke.allNodes()):
    raise RuntimeError("GUI inventory refuses a session containing existing scene nodes")

root = Path(__file__).resolve().parents[2]
work = root / "build/extraction"
output_name = os.environ.get("NUKE_CHINESE_INVENTORY_OUTPUT", "gui_full.json")
if not output_name.startswith("gui_") or not output_name.endswith(".json") or "\\" in output_name or "/" in output_name:
    raise RuntimeError("GUI inventory output must be a gui_*.json filename")
out = work / output_name
report = {"nodes": [], "errors": [], "modal_warnings": [], "words_added": 0}
words = {}
width_audit = os.environ.get("NUKE_CHINESE_WIDTH_AUDIT") == "1"
if width_audit:
    try:
        from PySide6 import QtGui
    except ImportError:
        from PySide2 import QtGui
translations = (json.loads((root / "source/translations/dictionary_ui_zh.json").read_text(encoding="utf-8"))
                ["translations"] if width_audit else {})
width_rows = {}
height_rows = {}
owned_node = None
finished = False
classes = iter(
    json.loads((work / "knobs.json").read_text(encoding="utf-8"))["classes"]
)


def add(text, origin):
    if isinstance(text, str) and text.strip() and len(text) < 5000:
        origins = words.setdefault(text.strip(), [])
        if origin not in origins:
            origins.append(origin)

def save():
    out.write_text(
        json.dumps({"words": words}, ensure_ascii=False, indent=2) + "\n",
        encoding="utf-8",
    )
    (work / "full_panel_exploration.json").write_text(
        json.dumps(report, ensure_ascii=False, indent=2) + "\n", encoding="utf-8"
    )
    if width_audit:
        (work / "gui_width_audit.json").write_text(
            json.dumps({"rows": list(width_rows.values()), "count": len(width_rows)},
                       ensure_ascii=False, indent=2) + "\n", encoding="utf-8"
        )
        (work / "gui_height_audit.json").write_text(
            json.dumps({"rows": list(height_rows.values()), "count": len(height_rows)},
                       ensure_ascii=False, indent=2) + "\n", encoding="utf-8"
        )


def record_width(widget, source, available, kind):
    if not width_audit or not isinstance(source, str) or len(source) > 250:
        return
    target = translations.get(source)
    if not target and source.startswith("<b>"):
        body = source[3:]
        if "<" not in body and ">" not in body and body in translations:
            target = "<b>" + translations[body]
    if not target or target == source:
        return
    if isinstance(widget, QtWidgets.QLabel) and (widget.wordWrap() or "\n" in source):
        return  # A wrapped paragraph needs height review, not single-line width.
    rich = (source.startswith("<") or
            (isinstance(widget, QtWidgets.QLabel) and
             widget.textFormat() == QtCore.Qt.RichText) or
            (widget.metaObject().className() == "KnobScriptButton" and
             "<i>" in source and "</i>" in source))
    if rich:
        target_doc = QtGui.QTextDocument()
        target_doc.setDocumentMargin(0)
        target_doc.setDefaultFont(widget.font())
        target_doc.setHtml(target)
        required = int(target_doc.idealWidth() + 0.999)
    else:
        required = widget.fontMetrics().horizontalAdvance(target)
    if required <= available:
        return
    parent = (widget.parentWidget().metaObject().className()
              if widget.parentWidget() else "")
    key = (kind, widget.metaObject().className(), parent, source, target)
    if key not in width_rows or required - available > width_rows[key]["shortfall"]:
        width_rows[key] = {"node": owned_node.Class() if owned_node else "base",
                           "kind": kind, "class": key[1], "parent": parent,
                           "source": source, "translation": target,
                           "available": available, "required": required,
                           "shortfall": required - available}


def button_paints_text(widget):
    if isinstance(widget, QtWidgets.QToolButton) and widget.toolButtonStyle() == QtCore.Qt.ToolButtonIconOnly:
        return False
    # Some Nuke icon controls expose their tooltip as text(). A tiny button
    # that cannot fit even its English caption is not a text-width shortfall.
    if (widget.metaObject().className() != "KnobScriptButton"
            and widget.contentsRect().width() <= 36
            and widget.fontMetrics().horizontalAdvance(widget.text()) >
                widget.contentsRect().width() + 8):
        return False
    return True


def record_rich_height(label):
    source = label.text()
    if (not width_audit or not source or len(source) > 5000 or
            not (source.startswith("<") or label.textFormat() == QtCore.Qt.RichText)):
        return
    target = translations.get(source)
    if not target and source.startswith("<b>"):
        body = source[3:]
        if "<" not in body and ">" not in body:
            target = "<b>" + translations[body] if body in translations else None
    if not target or target == source:
        return
    document = QtGui.QTextDocument()
    document.setDocumentMargin(0)
    document.setDefaultFont(label.font())
    document.setHtml(target)
    document.setTextWidth(max(1, label.contentsRect().width() - 2 * label.margin()))
    required = int(document.size().height() + 0.999)
    available = max(0, label.contentsRect().height() - 2 * label.margin())
    if required <= available:
        return
    key = (label.metaObject().className(), source)
    if key not in height_rows or required - available > height_rows[key]["shortfall"]:
        height_rows[key] = {
            "node": owned_node.Class() if owned_node else "base",
            "class": key[0], "source": source, "translation": target,
            "available": available, "required": required,
            "shortfall": required - available,
        }


def capture():
    app = QtWidgets.QApplication.instance()
    for widget in app.allWidgets():
        if width_audit and widget.isVisible():
            if isinstance(widget, QtWidgets.QLabel):
                record_width(widget, widget.text(), widget.contentsRect().width(), "label")
                record_rich_height(widget)
            elif isinstance(widget, QtWidgets.QAbstractButton) and button_paints_text(widget):
                record_width(widget, widget.text(), widget.contentsRect().width(), "button")
            elif isinstance(widget, QtWidgets.QGroupBox):
                record_width(widget, widget.title(), widget.contentsRect().width(), "group")
            elif isinstance(widget, QtWidgets.QComboBox):
                record_width(widget, widget.currentText(), widget.contentsRect().width() - 20, "combo")
            if isinstance(widget, QtWidgets.QTabBar):
                for index in range(widget.count()):
                    record_width(widget, widget.tabText(index),
                                 widget.tabRect(index).width() - 16, "tab")
            if isinstance(widget, QtWidgets.QMenuBar):
                for action in widget.actions():
                    geometry = widget.actionGeometry(action)
                    if action.isVisible() and geometry.width() > 8:
                        record_width(widget, action.text(), geometry.width() - 8, "menu")
        cls = widget.metaObject().className()
        for prop in ("toolTip", "statusTip", "whatsThis", "windowTitle", "placeholderText"):
            add(widget.property(prop), cls + ":" + prop)
        if isinstance(widget, (QtWidgets.QLabel, QtWidgets.QAbstractButton)):
            add(widget.text(), cls + ":text")
        if isinstance(widget, QtWidgets.QGroupBox):
            add(widget.title(), cls + ":title")
        if isinstance(widget, QtWidgets.QComboBox):
            for i in range(widget.count()):
                add(widget.itemText(i), cls + ":enum")
        if isinstance(widget, QtWidgets.QTabWidget):
            for i in range(widget.count()):
                add(widget.tabText(i), cls + ":tab")
        if isinstance(widget, QtWidgets.QTabBar):
            for i in range(widget.count()):
                add(widget.tabText(i), cls + ":tab")
        for action in widget.actions():
            add(action.text(), cls + ":action:text")
            add(action.toolTip(), cls + ":action:toolTip")


def require_disposable_session():
    # Timers leave time for a user to load a different composition. Recheck
    # its identity before showing settings, collecting or creating fixtures.
    if nuke.root().name() != "Root":
        raise RuntimeError("GUI inventory stopped because a composition was opened")
    if any(node != owned_node and node.Class() != "Viewer" for node in nuke.allNodes()):
        raise RuntimeError(
            "GUI inventory stopped because the session contains unrelated nodes"
        )


def capture_panel_tabs():
    """Visit lazy property pages; Viewer needs showControlPanel explicitly."""
    app = QtWidgets.QApplication.instance()
    if owned_node is None:
        capture()
        return
    panels = [widget for widget in app.allWidgets()
              if widget.metaObject().className() == "NodePanel"
              and widget.windowTitle() == owned_node.name()]
    if not panels:
        capture()
        return
    for panel in panels:
        tab_widgets = panel.findChildren(QtWidgets.QTabWidget)
        if not tab_widgets:
            capture()
        for tabs in tab_widgets:
            original = tabs.currentIndex()
            try:
                for index in range(tabs.count()):
                    tabs.setCurrentIndex(index)
                    app.processEvents()
                    capture()
            finally:
                tabs.setCurrentIndex(original)


def step():
    global owned_node, finished
    require_disposable_session()
    capture_panel_tabs()
    if owned_node is not None:
        if owned_node in nuke.allNodes():
            nuke.delete(owned_node)
        owned_node = None
    try:
        cls = next(classes)
    except StopIteration:
        finished = True
        report["words_added"] = len(words)
        save()
        print("GUI_INVENTORY_COMPLETE", len(words), flush=True)
        if os.environ.get("NUKE_CHINESE_INVENTORY_AUTOCLOSE") == "1":
            require_disposable_session()
            nuke.root().setModified(False)
            QtCore.QTimer.singleShot(1000, nuke.scriptExit)
        return
    try:
        node = nuke.createNode(cls, inpanel=True)
        owned_node = node
        if node.Class() == "Viewer":
            node.showControlPanel()
        report["nodes"].append(node.Class())
    except Exception as error:
        report["errors"].append([cls, str(error)])
    if len(report["nodes"]) % 20 == 0:
        save()
    QtCore.QTimer.singleShot(250, step)


def dismiss_expected_test_warning():
    # Native-only classes can show a modal while createNode is on the stack.
    # Close only these two known, non-destructive warnings in the disposable
    # session; an unfamiliar prompt must remain visible for investigation.
    if finished:
        return
    modal = QtWidgets.QApplication.activeModalWidget()
    if isinstance(modal, QtWidgets.QMessageBox):
        message = modal.text()
        if (message.startswith("This functionality is only available in NukeX.")
                or message.endswith("Animated knob has been deprecated")):
            report["modal_warnings"].append(message)
            modal.accept()
    QtCore.QTimer.singleShot(250, dismiss_expected_test_warning)


def start(retries=60):
    try:
        require_disposable_session()
    except ValueError:
        # Nuke may replace its Root object during startup after menu.py loads.
        # Wait for an attached empty Root, but never accept a named project.
        if retries <= 0:
            raise RuntimeError("GUI inventory did not get an attached empty Root")
        QtCore.QTimer.singleShot(1000, lambda: start(retries - 1))
        return
    try:
        nuke.show(nuke.toNode("preferences"))
        nuke.showSettings()
    except Exception as error:
        report["errors"].append(["settings", str(error)])
    dismiss_expected_test_warning()
    QtCore.QTimer.singleShot(1000, step)


QtCore.QTimer.singleShot(12000, start)

