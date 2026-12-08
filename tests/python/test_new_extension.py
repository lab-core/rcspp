#  Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
#  and contributors.
#  SPDX-License-Identifier: MIT
"""The new_extension command, and the paths an extension's build reads."""

import os

import pytest

import rcspp
from rcspp import new_extension


@pytest.fixture
def cmake_dir(tmp_path, monkeypatch):
    """A CMake package that records pybind11 9.9.9, in place of the installed one."""
    folder = tmp_path / "cmake"
    folder.mkdir()
    (folder / "rcsppConfig.cmake").write_text('set(RCSPP_PYBIND11_VERSION "9.9.9")\n')
    monkeypatch.setattr(new_extension, "get_cmake_dir", lambda: str(folder))
    monkeypatch.setattr(new_extension.metadata, "version", lambda name: "1.2.3")
    return folder


def test_the_paths_are_under_the_package():
    package = os.path.dirname(os.path.abspath(rcspp.__file__))
    assert rcspp.get_include() == os.path.join(package, "include")
    assert rcspp.get_cmake_dir() == os.path.join(package, "share", "cmake", "rcspp")


def test_new_extension_writes_the_package(cmake_dir, tmp_path, monkeypatch):
    monkeypatch.chdir(tmp_path)
    assert new_extension.main(["my_ext"]) == 0

    pyproject = (tmp_path / "my_ext" / "pyproject.toml").read_text()
    assert '"pybind11==9.9.9"' in pyproject
    assert '"rcspp==1.2.3"' in pyproject
    assert 'name = "my-ext"' in pyproject
    assert "rcspp_add_extension(my_ext" in (tmp_path / "my_ext" / "CMakeLists.txt").read_text()
    assert "RCSPP_REGISTER_FUNCTION" in (tmp_path / "my_ext" / "src" / "my_ext.cpp").read_text()


def test_new_extension_refuses_an_existing_folder(cmake_dir, tmp_path, monkeypatch):
    monkeypatch.chdir(tmp_path)
    (tmp_path / "my_ext").mkdir()
    with pytest.raises(SystemExit):
        new_extension.main(["my_ext"])


def test_new_extension_refuses_a_name_that_is_not_an_identifier(cmake_dir):
    with pytest.raises(SystemExit):
        new_extension.main(["my-ext"])


def test_update_rewrites_only_the_packaging_files(cmake_dir, tmp_path):
    assert new_extension.main(["my_ext", "--update", str(tmp_path)]) == 0
    assert (tmp_path / "pyproject.toml").exists()
    assert (tmp_path / "CMakeLists.txt").exists()
    assert not (tmp_path / "src").exists()

    with pytest.raises(SystemExit):
        new_extension.main(["my_ext", "--update", str(tmp_path / "missing")])


def test_a_cmake_package_without_the_pybind11_version_is_an_error(tmp_path, monkeypatch):
    (tmp_path / "rcsppConfig.cmake").write_text("")
    monkeypatch.setattr(new_extension, "get_cmake_dir", lambda: str(tmp_path))
    with pytest.raises(RuntimeError):
        new_extension.pybind11_version()
