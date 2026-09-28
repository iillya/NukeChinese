"""Run with Nuke -t. Inspect an empty, isolated process; never open user comps."""

import json
from pathlib import Path
import nuke

if nuke.GUI or nuke.root().name() != "Root" or nuke.allNodes():
    raise RuntimeError("Knob inventory requires an empty Nuke -t session")

ROOT = Path(__file__).resolve().parents[2]
CLASSES = """Read Write Constant CheckerBoard ColorBars Ramp Text2 Grade ColorCorrect
ColorLookup ColorMatrix ColorTransfer Colorspace Saturation HueShift HueCorrect
Exposure Premult Unpremult Clamp Invert Shuffle2 Copy Remove AddChannels Merge2
Keymix Switch Transform Reformat Crop CornerPin2D LensDistortion STMap GridWarp3
SplineWarp3 Blur Defocus ZDefocus2 EdgeBlur Dilate Erode FilterErode Median Sharpen
VectorBlur MotionBlur2D TimeOffset FrameHold FrameRange Retime TimeWarp FrameBlend
TimeBlur TimeClip TimeEcho AppendClip Roto RotoPaint Tracker4 PlanarTracker Keyer
ChromaKeyer IBKColourV3 IBKGizmoV3 Keylight DeepRead DeepWrite DeepMerge DeepToImage
DeepFromImage DeepCrop DeepTransform DeepRecolor DeepHoldout Camera2 Axis2 Scene
ReadGeo2 WriteGeo ScanlineRender Card2 Cube Sphere Cylinder Light2 DirectLight
PointLight SpotLight EnvironmentLight BasicMaterial ApplyMaterial Project3D
ParticleEmitter ParticleGravity ParticleMerge ParticleToGeo BackdropNode StickyNote
Dot NoOp Viewer Group OCIOColorSpace OCIOCDLTransform OCIOFileTransform""".split()
discovery = ROOT / "build/extraction/node_candidates.json"
if discovery.is_file():
    discovered = json.loads(discovery.read_text(encoding="utf-8"))
    CLASSES = sorted(set(CLASSES) | set(discovered["classes"]))
else:
    discovered = {}
words = {}
failures = {}
inspected = []


def add(text, origin):
    if (
        isinstance(text, str)
        and text.strip()
        and any(c.isalpha() for c in text)
        and len(text) < 5000
    ):
        words.setdefault(text.strip(), []).append(origin)


def inspect(knob, origin):
    # Array knobs expose indexed getLabel(index), unlike ordinary label().
    try:
        label = knob.label()
    except TypeError:
        try:
            label = knob.label(0)
        except (TypeError, IndexError, ValueError):
            label = ""
    add(label, origin + ":label")
    try:
        tooltip = knob.tooltip()
    except TypeError:
        try:
            tooltip = knob.tooltip(0)
        except (TypeError, IndexError, ValueError):
            tooltip = ""
    add(tooltip, origin + ":tooltip")
    if isinstance(knob, nuke.Enumeration_Knob):
        for text in knob.values():
            add(text, origin + ":enum")


out = ROOT / "build/extraction/knobs.json"
out.parent.mkdir(parents=True, exist_ok=True)


def save():
    out.write_text(
        json.dumps(
            {
                "classes": inspected,
                "failures": failures,
                "words": words,
                "candidates": len(CLASSES),
            },
            ensure_ascii=False,
            indent=2,
        ),
        encoding="utf-8",
    )


for text, origins in discovered.get("words", {}).items():
    for origin in origins:
        add(text, origin)
for index, cls in enumerate(CLASSES):
    node = None
    print("INSPECT_NODE", index, cls, flush=True)
    try:
        node = nuke.createNode(cls, inpanel=False)
        for name, knob in node.knobs().items():
            inspect(knob, cls + "." + name)
        inspected.append(cls)
    except Exception as error:
        failures[cls] = str(error)
    finally:
        if node is not None:
            nuke.delete(node)
    if index % 10 == 0:
        save()
for name, knob in nuke.root().knobs().items():
    inspect(knob, "Root." + name)
save()
print("NUKE_KNOB_INVENTORY", len(inspected), len(words), len(failures), flush=True)
