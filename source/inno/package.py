"""Package allowlisted runtime files with Inno Setup. Build-time Python only."""

import argparse
import hashlib
import json
import os
import re
import shutil
import subprocess
import tempfile
import uuid
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
HERE = Path(__file__).resolve().parent
WINDOWS_DEVICE_NAMES = frozenset(
    {"CON", "PRN", "AUX", "NUL"}
    | {f"COM{i}" for i in range(1, 10)}
    | {f"LPT{i}" for i in range(1, 10)}
)


def iss_string(value):
    value = str(value)
    if any(c in value for c in '\r\n\0"{}'):
        raise ValueError(f"Unsupported Inno path: {value!r}")
    return value


def pascal_string(value):
    value = str(value)
    if any(c in value for c in "\r\n\0"):
        raise ValueError("Invalid Pascal literal")
    return "'" + value.replace("'", "''") + "'"


def payload_entries():
    cfg = json.loads((HERE / "product.json").read_text(encoding="utf-8"))
    entries = []
    for name, relative in cfg["payload"].items():
        components = name.split("/")
        if not re.fullmatch(
            r"[A-Za-z0-9_.-]+(?:/[A-Za-z0-9_.-]+)*", name
        ) or any(
            component in {".", ".."}
            or component.endswith(".")
            or component.split(".", 1)[0].upper() in WINDOWS_DEVICE_NAMES
            for component in components
        ):
            raise ValueError("Unsafe payload destination")
        source = ROOT / relative
        if (
            source.is_symlink()
            or not source.is_file()
            or not source.resolve().is_relative_to(ROOT)
        ):
            raise ValueError(f"Unsafe/missing payload: {source}")
        entries.append(
            (
                name.replace("/", "\\"),
                source,
                hashlib.sha256(source.read_bytes()).hexdigest(),
            )
        )
    names = [name.casefold() for name, _, _ in entries]
    if len(names) != len(set(names)) or not any(n.endswith("_zh.json") for n in names):
        raise ValueError("Duplicate payload or missing dictionary")
    return entries


def includes(entries):
    files, code = [], [f"SetArrayLength(PayloadNames, {len(entries)});"]
    for index, (name, source, _) in enumerate(entries):
        parent, filename = name.rsplit("\\", 1) if "\\" in name else ("", name)
        target = "{app}\\ChineseLauncher" + ("\\" + parent if parent else "")
        files.append(
            f'Source: "{iss_string(source)}"; DestDir: "{target}"; '
            f'DestName: "{iss_string(filename)}"; Flags: ignoreversion'
        )
        code.append(f"PayloadNames[{index}] := {pascal_string(name)};")
    return "\n".join(files) + "\n", "\n".join(code) + "\n"


def snapshot_payload(entries, stage):
    """Compile the validated byte snapshot represented by the manifest."""
    snapshot = []
    for name, source, digest in entries:
        content = source.read_bytes()
        if hashlib.sha256(content).hexdigest() != digest:
            raise RuntimeError(f"Payload changed during packaging: {source}")
        target = stage / "payload" / Path(name.replace("\\", "/"))
        target.parent.mkdir(parents=True, exist_ok=True)
        with target.open("xb") as output:
            output.write(content)
        snapshot.append((name, target, digest))
    return snapshot


def publish_manifest(build, filename, manifest):
    """Keep the previous complete manifest if writing its replacement fails."""
    destination = build / filename
    temporary = build / (filename + ".new-" + uuid.uuid4().hex)
    try:
        with temporary.open("x", encoding="utf-8") as output:
            json.dump(manifest, output, ensure_ascii=False, indent=2)
            output.write("\n")
        os.replace(temporary, destination)
    finally:
        temporary.unlink(missing_ok=True)


def publish_release(stage_installer, destination, manifest_path, manifest):
    """Publish a release pair, restoring both previous files on any failure."""
    previous_installer = destination.is_file()
    previous_manifest = manifest_path.is_file()
    if previous_installer != previous_manifest:
        raise RuntimeError("Existing installer and manifest are incomplete")
    token = uuid.uuid4().hex
    publish = destination.parent / (destination.name + ".new-" + token)
    installer_backup = destination.parent / (destination.name + ".old-" + token)
    manifest_backup = manifest_path.parent / (manifest_path.name + ".old-" + token)
    replaced_installer = False
    rollback_failed = False
    try:
        with stage_installer.open("rb") as source, publish.open("xb") as output:
            shutil.copyfileobj(source, output)
        release_manifest = {
            **manifest,
            "installer": str(destination),
            "sha256": hashlib.sha256(publish.read_bytes()).hexdigest(),
        }
        if previous_installer:
            with destination.open("rb") as source, installer_backup.open("xb") as output:
                shutil.copyfileobj(source, output)
            with manifest_path.open("rb") as source, manifest_backup.open("xb") as output:
                shutil.copyfileobj(source, output)
        os.replace(publish, destination)
        replaced_installer = True
        publish_manifest(manifest_path.parent, manifest_path.name, release_manifest)
    except BaseException:
        if replaced_installer:
            rollback_errors = []
            try:
                if previous_installer:
                    os.replace(installer_backup, destination)
                else:
                    destination.unlink(missing_ok=True)
            except BaseException as error:
                rollback_errors.append(error)
            try:
                if previous_manifest:
                    os.replace(manifest_backup, manifest_path)
                else:
                    manifest_path.unlink(missing_ok=True)
            except BaseException as error:
                rollback_errors.append(error)
            if rollback_errors:
                rollback_failed = True
                retained = [str(path) for path in (installer_backup, manifest_backup)
                            if path.is_file()]
                raise RuntimeError(
                    "Release rollback failed; remaining recovery copies: " +
                    (", ".join(retained) if retained else "none")
                ) from rollback_errors[0]
        raise
    finally:
        publish.unlink(missing_ok=True)
        if not rollback_failed:
            installer_backup.unlink(missing_ok=True)
            manifest_backup.unlink(missing_ok=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--iscc",
        type=Path,
        default=os.environ.get(
            "INNO_ISCC", ROOT.parent / "_ThirdParty/InnoSetup/7.1.0/ISCC.exe"
        ),
    )
    version_header = (ROOT / "source/version.h").read_text(encoding="utf-8")
    match = re.search(r'#define NUKE_CHINESE_VERSION "([0-9.]+)"', version_header)
    if not match:
        parser.error("source/version.h has no valid version")
    version = match.group(1)
    parser.add_argument("--test-mode", action="store_true")
    args = parser.parse_args()
    args.version = version  # The shared header is the only release version source.
    if not re.fullmatch(r"\d+\.\d+\.\d+(?:\.\d+)?", args.version):
        parser.error("Invalid version")
    if not args.iscc.is_file():
        parser.error("Inno Setup 7.1 is missing; set INNO_ISCC.")
    cfg = json.loads((HERE / "product.json").read_text(encoding="utf-8"))
    support = ROOT / "build/inno/support.dll"
    if not support.is_file():
        parser.error("Build support.dll first: source/build_inno.bat")
    entries = payload_entries()
    build = ROOT / "build/inno"
    with tempfile.TemporaryDirectory(prefix="package-", dir=build) as temporary:
        stage = Path(temporary)
        files, code = includes(snapshot_payload(entries, stage))
        # Keep the installer's validation DLL in the same immutable snapshot as
        # the runtime payload. The published manifest must account for it too.
        support_bytes = support.read_bytes()
        support_digest = hashlib.sha256(support_bytes).hexdigest()
        staged_support = stage / "support.dll"
        staged_support.write_bytes(support_bytes)
        files_path, code_path = stage / "payload.iss", stage / "payload-code.iss"
        files_path.write_text(files, encoding="utf-8-sig")
        code_path.write_text(code, encoding="utf-8-sig")
        command = [
            str(args.iscc),
            f"/DPayloadInclude={files_path}",
            f"/DPayloadCode={code_path}",
            f"/DSupportDll={staged_support}",
            f"/DPackageOutput={stage}",
            f"/DPackageVersion={args.version}",
        ]
        if args.test_mode:
            command.append("/DTestMode=1")
        command.append(str(HERE / (cfg["id"] + ".iss")))
        subprocess.run(command, check=True, cwd=HERE)
        target = build / "test-package" if args.test_mode else ROOT / "dist"
        target.mkdir(parents=True, exist_ok=True)
        destination = target / (cfg["id"] + "Installer.exe")
        # A sibling of the public output inherits its ACL. Back up the previous
        # installer and manifest before replacing either one; a failed read or
        # manifest write must leave the previous complete release available.
        manifest = {
            "version": args.version,
            "test_mode": args.test_mode,
            "support_sha256": support_digest,
            "payload": [{"name": name, "sha256": digest} for name, _, digest in entries],
        }
        publish_release(
            stage / destination.name, destination,
            build / ("test-manifest.json" if args.test_mode else "manifest.json"),
            manifest,
        )
    print(f"Built Inno Setup package: {destination}")


if __name__ == "__main__":
    main()
