"""Exercise .nk association in the installer's isolated HKCU test tree."""

from __future__ import annotations

import ctypes
from ctypes import wintypes
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import time
import winreg


ROOT = Path(__file__).resolve().parents[2]
BASE = r"Software\NukeChinese\InstallerTests\Classes"
EXT = BASE + r"\.nk"
PROG = BASE + r"\NukeChinese.Project"
HOST = Path(r"C:\Program Files\Nuke17.1v2")
FIXTURE_PARENT = ROOT / "build/inno"
FIXTURE = FIXTURE_PARENT / "association-host"
FILE_ATTRIBUTE_DIRECTORY = 0x10
FILE_ATTRIBUTE_REPARSE_POINT = 0x400
INVALID_FILE_ATTRIBUTES = 0xFFFFFFFF
_get_file_attributes = ctypes.WinDLL("kernel32", use_last_error=True).GetFileAttributesW
_get_file_attributes.argtypes = [wintypes.LPCWSTR]
_get_file_attributes.restype = wintypes.DWORD


def require(condition: bool, message: str) -> None:
    if not condition:
        raise RuntimeError(message)


def file_attributes(path: Path) -> int | None:
    attributes = _get_file_attributes(str(path))
    if attributes != INVALID_FILE_ATTRIBUTES:
        return attributes
    error = ctypes.get_last_error()
    if error in (2, 3):  # ERROR_FILE_NOT_FOUND / ERROR_PATH_NOT_FOUND
        return None
    raise OSError(error, os.strerror(error), str(path))


def require_plain_directory(path: Path) -> None:
    attributes = file_attributes(path)
    require(attributes is not None and bool(attributes & FILE_ATTRIBUTE_DIRECTORY)
            and not bool(attributes & FILE_ATTRIBUTE_REPARSE_POINT),
            f"Expected an ordinary directory, not a junction or link: {path}")


def require_plain_file(path: Path) -> None:
    attributes = file_attributes(path)
    require(attributes is not None and not bool(attributes & FILE_ATTRIBUTE_DIRECTORY)
            and not bool(attributes & FILE_ATTRIBUTE_REPARSE_POINT),
            f"Expected an ordinary file, not a link: {path}")


def require_fixture_location() -> None:
    # Inspect each component before accessing children. Path.resolve() alone
    # would follow a junction into another location inside the workspace.
    require(FIXTURE.parent == FIXTURE_PARENT and FIXTURE.name == "association-host",
            "Fixture path changed unexpectedly")
    for directory in (ROOT, ROOT / "build", FIXTURE_PARENT):
        require_plain_directory(directory)


def require_fixture_files(expected_hashes: dict[str, str],
                          allow_empty_launcher: bool = False) -> None:
    require_fixture_location()
    require_plain_directory(FIXTURE)
    children = {path.name: path for path in FIXTURE.iterdir()}
    expected = set(expected_hashes)
    if allow_empty_launcher and "ChineseLauncher" in children:
        launcher = children.pop("ChineseLauncher")
        require_plain_directory(launcher)
        require(not any(launcher.iterdir()), "Interrupted fixture has nonempty launcher")
    require(set(children) == expected, "Fixture contains unexpected or missing entries")
    for name, digest in expected_hashes.items():
        path = children[name]
        require_plain_directory(FIXTURE)
        require_plain_file(path)
        require(hashlib.sha256(path.read_bytes()).hexdigest() == digest,
                f"Fixture file differs from the installed source: {name}")


def remove_fixture_files(expected_hashes: dict[str, str]) -> None:
    require_fixture_files(expected_hashes)
    # Remove only the seven copied host files, then an empty fixture directory.
    # No recursive delete can follow an unexpected junction or user directory.
    for name, digest in expected_hashes.items():
        require_plain_directory(FIXTURE)
        path = FIXTURE / name
        require_plain_file(path)
        require(hashlib.sha256(path.read_bytes()).hexdigest() == digest,
                f"Refusing to remove a changed fixture file: {name}")
        path.unlink()
    require_plain_directory(FIXTURE)
    FIXTURE.rmdir()


def key_exists(key: str) -> bool:
    try:
        with winreg.OpenKey(winreg.HKEY_CURRENT_USER, key):
            return True
    except FileNotFoundError:
        return False


def value(key: str, name: str = "") -> str | None:
    try:
        with winreg.OpenKey(winreg.HKEY_CURRENT_USER, key) as handle:
            return winreg.QueryValueEx(handle, name)[0]
    except FileNotFoundError:
        return None


def set_value(key: str, text: str, name: str = "") -> None:
    require(key.startswith(BASE + "\\"), "Registry write escaped the isolated test tree")
    with winreg.CreateKey(winreg.HKEY_CURRENT_USER, key) as handle:
        winreg.SetValueEx(handle, name, 0, winreg.REG_SZ, text)


def clear_extension() -> None:
    with winreg.OpenKey(
        winreg.HKEY_CURRENT_USER, EXT, 0, winreg.KEY_SET_VALUE
    ) as handle:
        winreg.DeleteValue(handle, "FixtureMarker")
        if value(EXT) is not None:
            winreg.DeleteValue(handle, "")
    winreg.DeleteKey(winreg.HKEY_CURRENT_USER, EXT)


def check_arguments(command: str, launcher: Path) -> None:
    shell = ctypes.WinDLL("shell32")
    shell.CommandLineToArgvW.argtypes = [wintypes.LPCWSTR, ctypes.POINTER(ctypes.c_int)]
    shell.CommandLineToArgvW.restype = ctypes.POINTER(wintypes.LPWSTR)
    kernel = ctypes.WinDLL("kernel32")
    kernel.LocalFree.argtypes = [ctypes.c_void_p]
    project = r"D:\项目 空格\角色.nk"
    count = ctypes.c_int()
    require(isinstance(command, str), "Installer did not create the open command")
    argv = shell.CommandLineToArgvW(command.replace("%1", project), ctypes.byref(count))
    require(bool(argv), "Windows could not parse the open command")
    try:
        require([argv[i] for i in range(count.value)] == [str(launcher), project],
                "Association command did not preserve the Unicode project path")
    finally:
        kernel.LocalFree(argv)


SHORTCUT_MODES = {
    "Nuke 中文版": "NukeChineseLauncher.exe",
    "NukeX 中文版": "NukeXChineseLauncher.exe",
    "Nuke Studio 中文版": "NukeStudioChineseLauncher.exe",
}


def shortcut_properties(path: Path) -> dict[str, str]:
    require_plain_file(path)
    # The isolated installer writes links only inside its fixture. Reading
    # them through WScript.Shell verifies the actual Windows shortcut fields.
    quoted_path = str(path).replace("'", "''")
    script = (
        "$shortcut = (New-Object -ComObject WScript.Shell).CreateShortcut('"
        + quoted_path
        + "'); [pscustomobject]@{Target = $shortcut.TargetPath; "
        "Arguments = $shortcut.Arguments; WorkingDirectory = "
        "$shortcut.WorkingDirectory; IconLocation = $shortcut.IconLocation} "
        "| ConvertTo-Json -Compress"
    )
    result = subprocess.run(
        ["powershell.exe", "-NoProfile", "-NonInteractive", "-Command", script],
        capture_output=True,
        text=True,
        check=True,
    )
    return json.loads(result.stdout)


def check_shortcuts(target: Path, *, expected: bool) -> None:
    directory = target / "ChineseLauncher/.inno"
    for location in ("Desktop", "Start Menu"):
        for name, executable in SHORTCUT_MODES.items():
            path = directory / f"Test {location} - {name}.lnk"
            if not expected:
                require(file_attributes(path) is None, f"Shortcut unexpectedly exists: {path}")
                continue
            launcher = target / "ChineseLauncher" / executable
            require_plain_file(launcher)
            properties = shortcut_properties(path)
            require(properties["Target"] == str(launcher),
                    f"Shortcut target differs for {name}: {properties}")
            require(properties["Arguments"] == "",
                    f"Mode launcher shortcut unexpectedly has arguments for {name}: {properties}")
            require(properties["WorkingDirectory"] == str(target),
                    f"Shortcut working directory differs for {name}: {properties}")
            require(properties["IconLocation"].lower().startswith(
                str(target / "ChineseLauncher/nuke.ico").lower()),
                f"Shortcut icon differs for {name}: {properties}")


def main() -> None:
    qt_host = HOST
    require_fixture_location()
    manifest_path = FIXTURE_PARENT / "test-manifest.json"
    require_plain_file(manifest_path)
    manifest = json.loads(
        manifest_path.read_text(encoding="utf-8")
    )
    require(manifest["test_mode"] is True, "Refusing to run a non-isolated installer")
    package_dir = FIXTURE_PARENT / "test-package"
    require_plain_directory(package_dir)
    installer = package_dir / "NukeChineseInstaller.exe"
    require(Path(manifest["installer"]) == installer,
            "Manifest installer is not the isolated test package")
    require_plain_file(installer)
    require(hashlib.sha256(installer.read_bytes()).hexdigest() == manifest["sha256"],
            "Test installer hash does not match the manifest")
    require(not key_exists(EXT) and not key_exists(PROG),
            "Isolated registry fixture already exists; inspect it before rerunning")

    target = FIXTURE
    host_files = (
        "Nuke17.1.exe",
        "Qt6Core.dll",
        "Qt6Gui.dll",
        "Qt6Widgets.dll",
        "Qt6Qml.dll",
        "Qt6Quick.dll",
        "Qt6QuickWidgets.dll",
    )
    source_hashes = {}
    for name in host_files:
        source = (HOST if name == "Nuke17.1.exe" else qt_host) / name
        require_plain_file(source)
        source_hashes[name] = hashlib.sha256(source.read_bytes()).hexdigest()

    if file_attributes(target) is not None:
        # Reuse only a fixture left by a prior interrupted test, never an
        # arbitrary directory selected by the user.
        require_fixture_files(source_hashes, allow_empty_launcher=True)
    else:
        target.mkdir()
        require_plain_directory(target)
        for name in host_files:
            require_plain_directory(target)
            shutil.copy2(
                (HOST if name == "Nuke17.1.exe" else qt_host) / name, target / name
            )
        require_fixture_files(source_hashes)
    launcher = target / "ChineseLauncher/NukeChineseLauncher.exe"
    command_key = PROG + r"\shell\open\command"

    def install(tasks: str = "fileassoc", *, check: bool = True) -> subprocess.CompletedProcess:
        return subprocess.run(
            [
                str(installer),
                "/VERYSILENT",
                "/SUPPRESSMSGBOXES",
                "/NORESTART",
                "/DIR=" + str(target),
                "/TASKS=" + tasks,
            ],
            check=check,
        )

    custom_dictionary = target / "ChineseLauncher/translations/custom_zh.json"
    qt5_custom_dictionary = target / "ChineseLauncher/qt5/translations/custom_zh.json"

    # Installing into a previously unowned ChineseLauncher must not replace
    # unrelated files that happen to use one of our managed payload names.
    unowned = target / "ChineseLauncher/NukeChineseHook.dll"
    require_plain_directory(target)
    unowned.parent.mkdir(exist_ok=True)
    require_plain_directory(unowned.parent)
    require(not any(unowned.parent.iterdir()), "Unowned fixture directory is not empty")
    unowned.write_bytes(b"unowned fixture")
    require(install(check=False).returncode != 0,
            "Installer overwrote an unowned payload path")
    require_plain_directory(unowned.parent)
    require_plain_file(unowned)
    require(unowned.read_bytes() == b"unowned fixture", "Unowned fixture was modified")
    require(file_attributes(target / "ChineseLauncher/.inno/install-state.ini") is None,
            "Rejected install unexpectedly wrote state")
    unowned.unlink()

    def uninstall(preserve_custom: bool = False) -> None:
        subprocess.run(
            [
                str(target / "ChineseLauncher/.inno/unins000.exe"),
                "/VERYSILENT",
                "/SUPPRESSMSGBOXES",
                "/NORESTART",
            ],
            check=True,
        )
        for _ in range(100):
            if file_attributes(launcher) is None:
                if preserve_custom:
                    require_plain_directory(launcher.parent)
                    children = {path.name for path in launcher.parent.iterdir()}
                    if children == {"translations", "qt5"}:
                        break
                elif file_attributes(launcher.parent) is None:
                    break
            time.sleep(0.1)
        require(file_attributes(launcher) is None, "Uninstaller retained launcher")
        require(file_attributes(launcher.parent / "NukeChineseHook.dll") is None,
                "Uninstaller retained the hook")
        require(file_attributes(launcher.parent / "qt5/NukeChineseHook.dll") is None,
                "Uninstaller retained the Qt 5 hook")
        if preserve_custom:
            require_plain_directory(launcher.parent)
            translations = launcher.parent / "translations"
            qt5 = launcher.parent / "qt5"
            qt5_translations = qt5 / "translations"
            require_plain_directory(translations)
            require_plain_directory(qt5_translations)
            require({path.name for path in launcher.parent.iterdir()} == {"translations", "qt5"},
                    "Uninstaller left unexpected files next to custom dictionary")
            require({path.name for path in translations.iterdir()} == {"custom_zh.json"},
                    "Uninstaller left unexpected translation files")
            require({path.name for path in qt5.iterdir()} == {"translations"} and
                    {path.name for path in qt5_translations.iterdir()} == {"custom_zh.json"},
                    "Uninstaller changed the Qt 5 custom dictionary folder")
            require_plain_file(custom_dictionary)
            require_plain_file(qt5_custom_dictionary)
            require(custom_dictionary.read_text(encoding="utf-8") == '{"custom": true}',
                    "Uninstaller changed the user dictionary")
            require(qt5_custom_dictionary.read_text(encoding="utf-8") == '{"custom": true}',
                    "Uninstaller changed the Qt 5 user dictionary")
            # This dictionary belongs to the fixture, not the product. Remove
            # it only after verifying that uninstall preserved it unchanged.
            custom_dictionary.unlink()
            qt5_custom_dictionary.unlink()
            # Inno may finish its empty-directory cleanup after the bootstrap
            # uninstaller returns. Either side may remove these now-empty
            # directories first; neither may remove any unknown contents.
            for directory in (translations, qt5_translations, qt5, launcher.parent):
                if file_attributes(directory) is not None:
                    require_plain_directory(directory)
                    require(not any(directory.iterdir()),
                            f"Unexpected files appeared during uninstall: {directory}")
                    try:
                        directory.rmdir()
                    except FileNotFoundError:
                        pass
        else:
            require(file_attributes(launcher.parent) is None,
                    "Uninstaller retained the launcher directory")

    for case in ("absent", "previous", "later_change", "opt_out",
                 "partial_description", "partial_icon", "custom_command"):
        if case != "absent":
            set_value(EXT, "Existing.NukeProject")
        set_value(EXT, "preserve unrelated value", "FixtureMarker")
        tasks = "fileassoc,desktopicon,startmenuicon" if case == "absent" else "fileassoc"
        install(tasks)
        for payload in manifest["payload"]:
            installed = target / "ChineseLauncher" / Path(payload["name"].replace("\\", "/"))
            require_plain_file(installed)
            require(hashlib.sha256(installed.read_bytes()).hexdigest() == payload["sha256"],
                    f"Installed payload differs from manifest: {payload['name']}")
        check_shortcuts(target, expected=case == "absent")
        require(value(EXT) == "NukeChinese.Project", f"Association not installed: {case}")
        check_arguments(value(command_key), launcher)
        require(
            value(PROG + r"\DefaultIcon")
            == '"' + str(target / "ChineseLauncher/nuke.ico") + '",0',
            f"Association icon mismatch: {case}"
        )
        install(tasks)  # Upgrade must retain the original backup and shortcuts.
        check_shortcuts(target, expected=case == "absent")
        require(value(EXT) == "NukeChinese.Project", f"Upgrade lost association: {case}")
        if case == "previous":
            set_value(PROG, "user custom setting", "FixtureMarker")
        if case == "later_change":
            set_value(EXT, "User.Selected.OtherApp")
        if case in ("partial_description", "partial_icon"):
            # Reproduce the registry state after registration writes the
            # description/icon, but before the open-command write succeeds.
            # RestoreFileAssociation must not depend on that missing command.
            set_value(EXT, "Existing.NukeProject")
            with winreg.OpenKey(winreg.HKEY_CURRENT_USER, command_key, 0,
                                winreg.KEY_SET_VALUE) as key:
                winreg.DeleteValue(key, "")
            winreg.DeleteKey(winreg.HKEY_CURRENT_USER, command_key)
            winreg.DeleteKey(winreg.HKEY_CURRENT_USER, PROG + r"\shell\open")
            winreg.DeleteKey(winreg.HKEY_CURRENT_USER, PROG + r"\shell")
            if case == "partial_description":
                with winreg.OpenKey(winreg.HKEY_CURRENT_USER, PROG + r"\DefaultIcon", 0,
                                    winreg.KEY_SET_VALUE) as key:
                    winreg.DeleteValue(key, "")
                winreg.DeleteKey(winreg.HKEY_CURRENT_USER, PROG + r"\DefaultIcon")
        if case == "custom_command":
            set_value(command_key, '"user-custom-tool.exe" "%1"')
        if case == "opt_out":
            install("")
            require(value(EXT) == "Existing.NukeProject", "Opt-out did not restore association")
            custom_dictionary.write_text('{"custom": true}', encoding="utf-8")
            qt5_custom_dictionary.write_text('{"custom": true}', encoding="utf-8")
        uninstall(preserve_custom=case == "opt_out")
        check_shortcuts(target, expected=False)
        expected = None if case == "absent" else "Existing.NukeProject"
        if case == "later_change":
            expected = "User.Selected.OtherApp"
        require(value(EXT) == expected, f"Association restoration failed: {case}")
        require(value(EXT, "FixtureMarker") == "preserve unrelated value",
                f"Unrelated extension value changed: {case}")
        if case == "custom_command":
            require(value(command_key) == '"user-custom-tool.exe" "%1"',
                    "Uninstaller removed the user's replacement command")
            with winreg.OpenKey(winreg.HKEY_CURRENT_USER, command_key, 0,
                                winreg.KEY_SET_VALUE) as key:
                winreg.DeleteValue(key, "")
            winreg.DeleteKey(winreg.HKEY_CURRENT_USER, command_key)
            winreg.DeleteKey(winreg.HKEY_CURRENT_USER, PROG + r"\shell\open")
            winreg.DeleteKey(winreg.HKEY_CURRENT_USER, PROG + r"\shell")
            winreg.DeleteKey(winreg.HKEY_CURRENT_USER, PROG)
        else:
            require(value(command_key) is None, f"Open command survived uninstall: {case}")
        require(value(PROG + r"\DefaultIcon") is None,
                f"Installer-owned icon survived rollback/uninstall: {case}")
        require(value(PROG) is None,
                f"Installer-owned description survived rollback/uninstall: {case}")
        if case == "previous":
            require(value(PROG, "FixtureMarker") == "user custom setting",
                    "Uninstaller deleted the user's ProgID value")
            with winreg.OpenKey(winreg.HKEY_CURRENT_USER, PROG, 0, winreg.KEY_SET_VALUE) as key:
                winreg.DeleteValue(key, "FixtureMarker")
            winreg.DeleteKey(winreg.HKEY_CURRENT_USER, PROG)
        require_plain_file(target / "Nuke17.1.exe")
        require(hashlib.sha256((target / "Nuke17.1.exe").read_bytes()).hexdigest()
                == source_hashes["Nuke17.1.exe"],
                f"Original host executable changed: {case}")
        clear_extension()
        print("PASS:", case)

    require(not key_exists(EXT) and not key_exists(PROG),
            "Isolated registry fixture was not fully restored")

    # A shortcut with our display name may belong to the user. The installer
    # must neither replace it nor claim it for removal during uninstall.
    protected = target / "ChineseLauncher/.inno/Test Desktop - NukeX 中文版.lnk"
    require(file_attributes(protected.parent.parent) is None,
            "A launcher directory survived the previous isolated uninstall")
    protected.parent.mkdir(parents=True)
    protected_bytes = b"user-owned shortcut fixture"
    protected.write_bytes(protected_bytes)
    install("desktopicon,startmenuicon")
    require_plain_file(protected)
    require(protected.read_bytes() == protected_bytes,
            "Installer overwrote a pre-existing shortcut")
    subprocess.run(
        [
            str(target / "ChineseLauncher/.inno/unins000.exe"),
            "/VERYSILENT", "/SUPPRESSMSGBOXES", "/NORESTART",
        ],
        check=True,
    )
    for _ in range(100):
        if (file_attributes(launcher) is None
                and file_attributes(protected) is not None
                and {path.name for path in protected.parent.iterdir()} == {protected.name}
                and {path.name for path in protected.parent.parent.iterdir()} == {".inno"}):
            break
        time.sleep(0.1)
    require(file_attributes(launcher) is None, "Uninstaller retained the launcher")
    require_plain_file(protected)
    require(protected.read_bytes() == protected_bytes,
            "Uninstaller removed or changed a pre-existing shortcut")
    require({path.name for path in protected.parent.iterdir()} == {protected.name},
            "Uninstaller left unexpected files next to the protected shortcut")
    require({path.name for path in protected.parent.parent.iterdir()} == {".inno"},
            "Uninstaller left unexpected files in ChineseLauncher")
    protected.unlink()
    protected.parent.rmdir()
    protected.parent.parent.rmdir()
    print("PASS: pre-existing same-name shortcut preserved across install/uninstall")

    remove_fixture_files(source_hashes)
    print(
        "PASS: isolated shortcuts, association install/upgrade/restore and Unicode project path",
        qt_host,
    )


if __name__ == "__main__":
    main()
