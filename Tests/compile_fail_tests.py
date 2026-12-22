#!/usr/bin/env python3
"""Require every negative test translation unit to be rejected by the compiler."""

from __future__ import annotations

import os
import pathlib
import platform
import shlex
import subprocess
import sys

if platform.system() == "Windows":
    raise SystemExit("CompileFail tests are not supported on Windows!")

here = pathlib.Path(__file__).resolve().parent
root = here.parent
compiler = shlex.split(os.environ.get("CXX", "c++"))
standard = os.environ.get("ILM_CXX_STANDARD", "c++23")
include = root / "Ilm" / "src" / "include"
sources = sorted((here / "CompileFail").glob("*.cpp"))

if not sources:
    raise SystemExit("No compile-fail test sources found!")

failed = []
for source in sources:
    command = compiler + [f"-std={standard}", "-fsyntax-only", "-I", str(include), str(source)]
    result = subprocess.run(
        command, text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, check=False
    )
    if result.returncode == 0:
        failed.append(source.name)
        print(f"FAIL: {source.name} unexpectedly compiled")
    else:
        print(f"PASS: {source.name} rejected")

if failed:
    print("Unexpectedly successful cases: " + ", ".join(failed), file=sys.stderr)
    raise SystemExit(1)
