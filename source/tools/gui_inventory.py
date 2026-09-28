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


def record_width(widget, source, available, kind):
    if not width_audit or not isinstance(source, str) or len(source) > 250:
        return
    target = translations.get(source)
    if not target or target == source:
        return
    if source.startswith("<"):
        source_doc, target_doc = QtGui.QTextDocument(), QtGui.QTextDocument()
        source_doc.setHtml(source)
        target_doc.setHtml(target)
        source = source_doc.toPlainText()
        target = target_doc.toPlainText()
    fm = widget.fontMetrics()
    required = fm.horizontalAdvance(target)
    if required <= available:
        return
    key = (owned_node.Class() if owned_node else "base", kind,
           widget.metaObject().className(), source, target)
    if key not in width_rows:
        width_rows[key] = {"node": key[0], "kind": kind, "class": key[2],
                           "parent": widget.parentWidget().metaObject().className()
                           if widget.parentWidget() else "", "source": source,
                           "translation": target, "available": available,
                           "required": required, "shortfall": required - available}


def capture():
    app = QtWidgets.QApplication.instance()
    for widget in app.allWidgets():
        if width_audit and widget.isVisible():
            if isinstance(widget, QtWidgets.QLabel):
                record_width(widget, widget.text(), widget.contentsRect().width(), "label")
            elif isinstance(widget, QtWidgets.QAbstractButton):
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
                    record_width(widget, action.text(),
                                 widget.actionGeometry(action).width() - 8, "menu")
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


def step():
    global owned_node, finished
    require_disposable_session()
    capture()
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
            QtCore.QTimer.singleShot(1000, QtWidgets.QApplication.instance().quit)
        return
    try:
        node = nuke.createNode(cls, inpanel=True)
        owned_node = node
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

