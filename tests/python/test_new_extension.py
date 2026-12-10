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


@pytest.fixture
def example(tmp_path, monkeypatch):
    """An example extension in place of the one shipped in the wheel."""
    folder = tmp_path / "shipped"
    (folder / "src").mkdir(parents=True)
    (folder / "src" / "function.cpp").write_text("// a function\n")
    (folder / "tests").mkdir()
    (folder / "tests" / "test_function.py").write_text("")
    (folder / "example.py").write_text("")
    (folder / "build").mkdir()
    monkeypatch.setattr(new_extension, "example_dir", lambda: str(folder))
    return folder


def test_example_copies_the_example_with_its_packaging_files(
    cmake_dir, example, tmp_path, monkeypatch
):
    monkeypatch.chdir(tmp_path)
    assert new_extension.main(["--example"]) == 0

    copy = tmp_path / new_extension.EXAMPLE_NAME
    assert (copy / "src" / "function.cpp").exists()
    assert (copy / "tests" / "test_function.py").exists()
    assert (copy / "example.py").exists()
    assert not (copy / "build").exists()
    assert '"rcspp==1.2.3"' in (copy / "pyproject.toml").read_text()
    assert "rcspp_add_extension(rcspp_example_extension" in (copy / "CMakeLists.txt").read_text()


def test_example_refuses_an_existing_folder_a_name_or_update(
    cmake_dir, example, tmp_path, monkeypatch
):
    monkeypatch.chdir(tmp_path)
    for argv in (["my_ext", "--example"], ["--example", "--update", str(tmp_path)]):
        with pytest.raises(SystemExit):
            new_extension.main(argv)

    (tmp_path / new_extension.EXAMPLE_NAME).mkdir()
    with pytest.raises(SystemExit):
        new_extension.main(["--example"])


def test_a_name_or_example_is_required(cmake_dir):
    with pytest.raises(SystemExit):
        new_extension.main([])


def test_example_without_the_shipped_example_is_an_error(cmake_dir, tmp_path, monkeypatch):
    monkeypatch.setattr(new_extension, "example_dir", lambda: str(tmp_path / "missing"))
    with pytest.raises(RuntimeError):
        new_extension.write_example(str(tmp_path / "copy"))
