#!/usr/bin/env python3
"""KIMIA — one number, four places that must say it; one layout, one package.

The engine version is written in `Engine/Core/include/kimia/Version.h` and the
C++ suite already pins `CMakeLists.txt` and `CHANGELOG.md` to it. Two things
that test cannot see are checked here:

  * the other two places a person reads a version from — the repository's front
    page and the Android package's versionName (an APK that claims 0.35.1 while
    the engine is 0.42.0 tells a phone the old build is the new one, and then
    refuses to install over it);
  * the packaging contract of the Linux `.deb`: the staging layout, the menu
    entry it installs, and the presets that build it. Those are text in three
    files that only agree with each other by intent, and a package that lies
    about its contents is worse than no package.

Every check is a fact about files in this repository — no toolchain is needed,
so it runs in the KGL suite on every machine, including one with no Android SDK
and no cpack. Exit 0 means all of it agrees.
"""

from __future__ import annotations

import argparse
import json
import os
import re
import sys

OK = []
BAD = []


def check(condition: bool, label: str, detail: str) -> None:
    if condition:
        OK.append(label)
    else:
        BAD.append(f"{label}: {detail}")


def read(root: str, rel: str) -> str:
    path = os.path.join(root, rel)
    if not os.path.isfile(path):
        BAD.append(f"{rel}: not found")
        return ""
    with open(path, encoding="utf-8") as handle:
        return handle.read()


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--root", default=os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
    parser.add_argument("--quiet", action="store_true", help="print only the failures")
    args = parser.parse_args()
    root = os.path.abspath(args.root)

    version_text = read(root, "Engine/Core/include/kimia/Version.h")
    triple = re.search(r'KIMIA_ENGINE_VERSION "(\d+)\.(\d+)\.(\d+)"', version_text)
    if triple is None:
        print("FAIL Engine/Core/include/kimia/Version.h: no KIMIA_ENGINE_VERSION \"x.y.z\" line")
        return 1
    major, minor, patch = (int(part) for part in triple.groups())
    version = f"{major}.{minor}.{patch}"
    check(True, f"engine version is {version}", "")

    # --- the places a version is written down ----------------------------------
    cmake_text = read(root, "CMakeLists.txt")
    project = re.search(r"project\(KIMIA VERSION (\d+\.\d+\.\d+) ", cmake_text)
    check(project is not None and project.group(1) == version,
          "CMakeLists project(VERSION)",
          f"says {project.group(1) if project else 'nothing'}, the header says {version}")

    changelog = read(root, "CHANGELOG.md")
    newest = re.search(r"^## نسخهٔ (\d+\.\d+\.\d+)", changelog, re.M)
    check(newest is not None and newest.group(1) == version,
          "CHANGELOG newest entry",
          f"says {newest.group(1) if newest else 'nothing'}, the header says {version}")

    readme = read(root, "README.md")
    front = re.search(r"نسخهٔ فعلی موتور:\s*\*\*`(\d+\.\d+\.\d+)`", readme)
    check(front is not None and front.group(1) == version,
          "README front page",
          f"says {front.group(1) if front else 'nothing'}, the header says {version}")

    # --- Android: derived, never copied ----------------------------------------
    gradle = read(root, "Android/app/build.gradle")
    literal = re.search(r"versionName\s+['\"]\d+\.\d+\.\d+['\"]", gradle)
    check(literal is None,
          "Android versionName is not a hand-written number",
          "a literal version in Android/app/build.gradle drifts the day the engine bumps")
    check("KIMIA_ENGINE_VERSION" in gradle and "Engine/Core/include/kimia/Version.h" in gradle,
          "Android reads the engine header",
          "Android/app/build.gradle must parse KIMIA_ENGINE_VERSION out of Engine/Core/include/kimia/Version.h")
    check(re.search(r"versionCode\s+kimiaVersionCode", gradle) is not None,
          "Android versionCode is derived too",
          "a fixed versionCode makes an update refuse to install over the old APK")
    # major*100000 + minor*100 + patch is only one-to-one while minor < 1000 and
    # patch < 100; past that, 1.2.34 and 1.3.34 would claim the same versionCode.
    check(minor < 1000 and patch < 100 and major < 21474,
          "versionCode formula is still one-to-one",
          f"{version} would collide with another number under major*100000+minor*100+patch")

    # --- the .deb contract ------------------------------------------------------
    fhs = re.search(r"option\(KIMIA_INSTALL_FHS \"[^\"]*\" (OFF)\)", cmake_text)
    check(fhs is not None,
          "the packaging switch defaults to OFF",
          "KIMIA_INSTALL_FHS must be OFF so a plain build keeps the flat layout")
    check(re.search(r'set\(KIMIA_INSTALL_BINDIR "\."\)', cmake_text) is not None,
          "the flat layout is still what it was",
          "with the switch off, the executable must install beside the data, as before")
    check("install(TARGETS kimia_world_app RUNTIME DESTINATION ${KIMIA_INSTALL_BINDIR})" in cmake_text,
          "the binary installs through the layout variable",
          "hardcoding a destination here is how a package and a build tree stop agreeing")
    cpack_at = cmake_text.find("include(CPack)")
    check(cpack_at != -1 and "if(KIMIA_INSTALL_FHS)" in cmake_text[:cpack_at],
          "CPack is only armed for a staging tree",
          "include(CPack) must sit inside the KIMIA_INSTALL_FHS guard")
    policy_at = cmake_text.find("cmake_policy(SET CMP0177 NEW)")
    install_at = cmake_text.find("install(TARGETS kimia_world_app")
    check(policy_at != -1 and install_at != -1 and policy_at < install_at,
          "install destinations are normalized by policy",
          "CMP0177 must be set before the first install(), or CMake 4 warns on a layout variable")
    check("if(KIMIA_INSTALL_FHS AND NOT KIMIA_HAS_SDL2)" in cmake_text,
          "a package without a window is refused, not shipped",
          "KIMIA_INSTALL_FHS must stop the configure when the SDL2 backend is missing")
    check("libstdc++6, libsdl2-2.0-0" in cmake_text,
          "the package depends on the window library it links",
          "a deb that links SDL2 and does not declare it installs broken")
    check("set(CPACK_DEBIAN_FILE_NAME DEB-DEFAULT)" in cmake_text,
          "the package is named the way apt expects it",
          "kimia_<version>_<arch>.deb is what the documented install command types")
    for field in ("CPACK_PACKAGE_NAME", "CPACK_PACKAGE_VERSION", "CPACK_DEBIAN_PACKAGE_MAINTAINER",
                  "CPACK_DEBIAN_PACKAGE_SECTION", "CPACK_DEBIAN_PACKAGE_DEPENDS",
                  "CPACK_PACKAGING_INSTALL_PREFIX"):
        check(field in cmake_text, f"the package declares {field}", "dpkg refuses or warns without it")
    check('set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")' in cmake_text,
          "the package version is the project version",
          "a second hand-written number is a second number to forget")

    desktop = read(root, "cmake/kimia.desktop.in")
    check("[Desktop Entry]" in desktop and "Type=Application" in desktop,
          "the menu entry is a desktop entry", "cmake/kimia.desktop.in is malformed")
    check("configure_file(${CMAKE_CURRENT_SOURCE_DIR}/cmake/kimia.desktop.in" not in cmake_text
          and 'string(REGEX REPLACE "(^|\\n)#[^\\n]*" "" kimia_desktop_source' in cmake_text,
          "the packaged menu entry carries no comments",
          "the Desktop Entry spec has no comment syntax: strip the .in header when writing the file")
    check("Terminal=false" in desktop,
          "the menu entry does not wait on a console",
          "Terminal=true belongs to a program you stop in a terminal, not to a window")
    check("Categories=Game;" in desktop or "Game;" in desktop,
          "the menu entry says it is a game", "Categories= must contain Game")
    check("Exec=@KIMIA_DESKTOP_EXEC@" in desktop and "Icon=@KIMIA_DESKTOP_ICON@" in desktop,
          "the menu entry takes its paths from CMake",
          "paths written by hand here rot the first time the layout moves")
    exec_line = re.search(r'set\(KIMIA_DESKTOP_EXEC "([^"]+)"\)', cmake_text)
    check(exec_line is not None, "the menu entry has an Exec to write", "KIMIA_DESKTOP_EXEC is not set")
    if exec_line is not None:
        command = exec_line.group(1)
        check(command.startswith("kimia_world "),
              "Exec names the program, not a build path",
              f"Exec starts with {command.split()[0]!r}; a package may be relocated")
        check("--desktop" in command,
              "the menu entry opens a window",
              f"Exec is {command!r}: without --desktop the packaged program has no window to show")
        check("--port" not in command,
              "the menu entry does not start a browser session",
              "a system install is the native path; --port belongs to a hand-typed command")
        check("--no-intro" not in command and "--branding" not in command,
              "Exec carries no branding flags",
              "the intro/branding feature was removed; a stale flag would make the app refuse to start")
        profile_dir = re.search(r"--profiles (\S+)", command)
        check(profile_dir is not None and profile_dir.group(1).endswith("/profiles"),
              "Exec points at the packaged profiles",
              "the game menu is empty without --profiles, and an empty menu looks like a broken install")

    presets = read(root, "CMakePresets.json")
    try:
        preset_doc = json.loads(presets) if presets else {}
    except json.JSONDecodeError as error:
        preset_doc = {}
        check(False, "CMakePresets.json parses", str(error))
    configure = {item.get("name"): item for item in preset_doc.get("configurePresets", [])}
    build = {item.get("name"): item for item in preset_doc.get("buildPresets", [])}
    package = {item.get("name"): item for item in preset_doc.get("packagePresets", [])}
    deb = configure.get("linux-deb", {})
    check(bool(deb), "the deb preset exists", "cmake --preset linux-deb must work")
    check(deb.get("inherits") == "linux-release",
          "the deb preset inherits the release settings", "so -Werror and the generator stay shared")
    for flag, why in (("KIMIA_INSTALL_FHS", "the staging layout"), ("KIMIA_ENABLE_SDL2", "the window backend")):
        check(deb.get("cacheVariables", {}).get(flag) == "ON",
              f"the deb preset switches on {why}",
              f"{flag} must be ON in the preset, because the release preset it inherits has it OFF")
    check(build.get("linux-deb", {}).get("configurePreset") == "linux-deb",
          "there is a build preset for the staging tree", "cmake --build --preset linux-deb must work")
    check("DEB" in package.get("deb", {}).get("generators", []),
          "there is a package preset named deb", "cpack --preset deb must work")
    check(package.get("deb", {}).get("configurePreset") == "linux-deb",
          "the package preset reads the staging tree",
          "a DEB built from another tree packages the wrong layout")

    docs = read(root, "Documentation/GettingStarted.md")
    for token in ("linux-deb", "cpack", ".deb", "libsdl2-dev", "--desktop"):
        check(token in docs, f"the Linux section documents {token}",
              "a build path nobody wrote down is a build path nobody finds")

    if not args.quiet:
        for line in OK:
            print(f"  ok   {line}")
    for line in BAD:
        print(f"  FAIL {line}")
    print(f"{len(OK)}/{len(OK) + len(BAD)} release-version and package checks passed")
    return 1 if BAD else 0


if __name__ == "__main__":
    sys.exit(main())
