#!/usr/bin/env python3
"""Minimal terminal menu to browse and edit *.kcfg options grouped by file."""

import os
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent


def find_kcfg_files():
    files = []
    for dirpath, dirnames, filenames in os.walk(ROOT):
        dirnames[:] = [d for d in dirnames if d not in (".git", "out", "target", "busybox")]
        for name in sorted(filenames):
            if name.endswith(".kcfg"):
                files.append(Path(dirpath) / name)
    return sorted(files)


def parse_kcfg(path):
    entries = []
    current = None
    lines = path.read_text(encoding="utf-8", errors="replace").splitlines()
    for raw in lines:
        s = raw.strip()
        if not s or s.startswith("#") or s.startswith("//"):
            continue
        if s.startswith("var ") and s.endswith(":"):
            if current:
                entries.append(current)
            current = {
                "name": s[4:-1].strip(),
                "active": "0",
                "value": "none",
                "depends_on": "none",
                "description": "",
                "default": None,
            }
        elif current and ":" in s:
            k, v = s.split(":", 1)
            k = k.strip()
            v = v.strip()
            if k in current:
                current[k] = v
    if current:
        entries.append(current)
    return entries


def save_kcfg(path, entries):
    title = path.stem
    out = [f"# {title} config", ""]
    for e in entries:
        out.append(f"var {e['name']}:")
        out.append(f"   depends_on: {e['depends_on']}")
        if e["default"] is not None:
            out.append(f"   default: {e['default']}")
        out.append(f"   active: {e['active']}")
        out.append(f"   value: {e['value']}")
        if e["description"]:
            out.append(f"   description: {e['description']}")
        out.append("")
    path.write_text("\n".join(out), encoding="utf-8")


def edit_group(label, path, entries):
    dirty = False
    while True:
        print(f"\n=== Group: {label} ({path.relative_to(ROOT)}) ===")
        for idx, e in enumerate(entries, 1):
            state = "ON " if e["active"] == "1" else "OFF"
            val = "" if e["value"] in ("none", "") else f" = {e['value']}"
            dep = "" if e["depends_on"] in ("none", "") else f" [deps: {e['depends_on']}]"
            print(f"  {idx:2d}. [{state}] {e['name']}{val}{dep}")
            if e["description"]:
                print(f"      {e['description']}")
        print("\nCommands: <num> toggle | v <num> <val> set value | s save | b back")
        try:
            cmd = input("configmenu> ").strip()
        except (EOFError, KeyboardInterrupt):
            print()
            return dirty
        if cmd in ("b", "back", "q", "quit"):
            return dirty
        if cmd in ("s", "save"):
            save_kcfg(path, entries)
            dirty = False
            print(f"Saved {path.relative_to(ROOT)}")
            continue
        if cmd.startswith("v "):
            parts = cmd.split(None, 2)
            if len(parts) == 3 and parts[1].isdigit():
                i = int(parts[1]) - 1
                if 0 <= i < len(entries):
                    entries[i]["value"] = parts[2]
                    dirty = True
                    continue
            print("Usage: v <num> <value>")
            continue
        if cmd.isdigit():
            i = int(cmd) - 1
            if 0 <= i < len(entries):
                entries[i]["active"] = "0" if entries[i]["active"] == "1" else "1"
                dirty = True
                continue
        print("Unknown command.")


def main():
    files = find_kcfg_files()
    groups = [(f.stem, f, parse_kcfg(f)) for f in files]

    if "--list" in sys.argv:
        for label, path, entries in groups:
            active_n = sum(1 for e in entries if e["active"] == "1")
            print(f"{label} ({path.relative_to(ROOT)}): {active_n}/{len(entries)} active")
        return

    while True:
        print("\n=== Lyncex Kernel Config Menu ===")
        for idx, (label, path, entries) in enumerate(groups, 1):
            active_n = sum(1 for e in entries if e["active"] == "1")
            print(f"  {idx}. {label:<14} ({active_n}/{len(entries)} active)  {path.relative_to(ROOT)}")
        print("\nCommands: <num> open group | s save all | q quit")
        try:
            cmd = input("groups> ").strip()
        except (EOFError, KeyboardInterrupt):
            print()
            break
        if cmd in ("q", "quit", "exit"):
            break
        if cmd in ("s", "save"):
            for _, path, entries in groups:
                save_kcfg(path, entries)
            print("Saved all kcfg files.")
            continue
        if cmd.isdigit():
            i = int(cmd) - 1
            if 0 <= i < len(groups):
                label, path, entries = groups[i]
                edit_group(label, path, entries)
                continue
        print("Unknown command.")


if __name__ == "__main__":
    main()
