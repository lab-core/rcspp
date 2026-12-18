#  Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
#  and contributors.
#  SPDX-License-Identifier: MIT
"""example.py runs to the end: its asserts check each example's cost and path."""

import os
import runpy


def test_the_example_script_runs(capsys):
    script = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "example.py")
    runpy.run_path(script, run_name="__main__")

    assert "The extension works with rcspp." in capsys.readouterr().out
