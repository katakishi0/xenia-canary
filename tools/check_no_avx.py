#!/usr/bin/env python3
"""Fail if disassembled PE images contain AVX/VEX/EVEX instructions.

This is a conservative static check. It does not prove that JIT-generated code
is safe; runtime-generated code must be tested separately on a non-AVX host.
"""
from __future__ import annotations

import argparse
import pathlib
import re
import shutil
import subprocess
import sys

IMAGE_SUFFIXES = {".exe", ".dll", ".sys"}
# VEX/EVEX instructions are conventionally printed with a leading `v` by
# LLVM objdump. YMM/ZMM operands catch encodings whose mnemonic is ambiguous.
AVX_MNEMONIC = re.compile(r"\b(?:v[a-z][a-z0-9]*|k[a-z][a-z0-9]*)\b", re.IGNORECASE)
VECTOR_REGISTER = re.compile(r"\b(?:ymm|zmm|k[0-7])\d*\b", re.IGNORECASE)


def find_objdump(explicit: str | None) -> str | None:
    if explicit:
        return explicit
    for name in ("llvm-objdump", "llvm-objdump.exe"):
        path = shutil.which(name)
        if path:
            return path
    return None


def inspect_image(objdump: str, image: pathlib.Path) -> list[str]:
    command = [objdump, "-d", "--no-show-raw-insn", str(image)]
    result = subprocess.run(command, capture_output=True, text=True, errors="replace")
    if result.returncode != 0:
        raise RuntimeError(f"{objdump} failed for {image}: {result.stderr.strip()}")
    findings: list[str] = []
    for line in result.stdout.splitlines():
        if AVX_MNEMONIC.search(line) or VECTOR_REGISTER.search(line):
            findings.append(line.strip())
    return findings


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("paths", nargs="+", type=pathlib.Path)
    parser.add_argument("--objdump", help="Path to llvm-objdump")
    args = parser.parse_args()
    objdump = find_objdump(args.objdump)
    if not objdump:
        print("error: llvm-objdump was not found", file=sys.stderr)
        return 2
    images = [p for root in args.paths for p in (root.rglob("*") if root.is_dir() else [root])
              if p.is_file() and p.suffix.lower() in IMAGE_SUFFIXES]
    if not images:
        print("error: no PE images (.exe/.dll/.sys) found", file=sys.stderr)
        return 2
    failed = False
    for image in sorted(set(images)):
        findings = inspect_image(objdump, image)
        if findings:
            failed = True
            print(f"AVX/VEX/EVEX instructions found in {image}:")
            for line in findings[:40]:
                print(f"  {line}")
            if len(findings) > 40:
                print(f"  ... {len(findings) - 40} additional findings")
        else:
            print(f"PASS {image}")
    if failed:
        print("No-AVX binary validation failed", file=sys.stderr)
        return 1
    print(f"No-AVX binary validation passed for {len(images)} image(s)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
