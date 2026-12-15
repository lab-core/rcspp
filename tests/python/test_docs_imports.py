#  Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
#  and contributors.
#  SPDX-License-Identifier: MIT
"""The modules of the Python API page import as the docs build imports them.

The docs build mocks the compiled extension, networkx and numpy (``autodoc_mock_imports`` in
``docs/conf.py``). A mock is not a type, so an annotation such as ``BidirectionalStats | None``
raises TypeError where Python evaluates it. Sphinx only warns about a module that fails to
import, and publishes its section empty.

Python 3.14 evaluates no annotation at import, so a wrong one fails only on an older Python; what
runs at import, a type alias for example, fails on any.
"""

import ast
import pathlib
import re
import shutil
import subprocess
import sys

import pytest

ROOT = pathlib.Path(__file__).resolve().parent.parent.parent


def _mocked_imports() -> list[str]:
    """The modules the docs build mocks, read from ``docs/conf.py``."""
    tree = ast.parse((ROOT / "docs" / "conf.py").read_text(encoding="utf-8"))

    for node in tree.body:
        if isinstance(node, ast.Assign) and any(
            isinstance(target, ast.Name) and target.id == "autodoc_mock_imports"
            for target in node.targets
        ):
            return list(ast.literal_eval(node.value))

    raise AssertionError("docs/conf.py sets no autodoc_mock_imports")


def _documented_modules() -> list[str]:
    """The modules the Python API page documents, read from ``docs/python/api.rst``."""
    page = (ROOT / "docs" / "python" / "api.rst").read_text(encoding="utf-8")
    return re.findall(r"^\.\. automodule:: (\S+)$", page, flags=re.MULTILINE)


def test_the_api_page_documents_modules() -> None:
    assert "rcspp.column_generation" in _documented_modules()


@pytest.mark.parametrize("module", _documented_modules())
def test_a_documented_module_imports_under_the_docs_mocks(
    module: str, tmp_path: pathlib.Path
) -> None:
    # A copy of the sources, without the compiled extension and away from build/, as the docs
    # build has them: rcspp loads the extension from build/ by itself, past the mock.
    sources = tmp_path / "src"
    shutil.copytree(
        ROOT / "python" / "src",
        sources,
        ignore=shutil.ignore_patterns("*.pyd", "*.so", "__pycache__"),
    )

    # In a process of its own: this one has imported the real modules already. The docs build
    # does not install scipy, which the tests do: hidden, as there, since it fails on a mocked
    # numpy where the modules that use it expect an ImportError.
    script = (
        "import sys\n"
        "sys.modules['scipy'] = None\n"
        f"sys.path.insert(0, {str(sources)!r})\n"
        "from sphinx.ext.autodoc.mock import mock\n"
        f"with mock({_mocked_imports()!r}):\n"
        f"    import {module}\n"
        "    assert getattr(sys.modules['rcspp._core'], '__sphinx_mock__', False), 'not mocked'\n"
    )
    run = subprocess.run(  # nosec B603 - this interpreter, a fixed script
        [sys.executable, "-c", script], capture_output=True, text=True, check=False
    )
    assert run.returncode == 0, run.stderr
