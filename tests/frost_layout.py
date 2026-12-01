"""Test-side name for tools/slot_layout.py (wire, preset and storage layouts for the slot count)."""
import sys
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
from slot_layout import *  # noqa: F401,F403
from slot_layout import N, EMPTY  # noqa: F401
