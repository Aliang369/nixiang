#!/usr/bin/env python3
"""Compatibility entry for the current Mwdl static hot-update gate."""

from __future__ import annotations

import runpy
from pathlib import Path


if __name__ == "__main__":
    target = Path(__file__).with_name("check_hotfix_e27d3.py")
    runpy.run_path(str(target), run_name="__main__")
