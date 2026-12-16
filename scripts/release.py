#!/usr/bin/env python3
"""Version and changelog steps of the publish workflow (RELEASING.md describes the process).

Usage, from the root of a clone with all its tags and branches:
    python scripts/release.py test-version RUN_NUMBER   # print the version of a test build
    python scripts/release.py set-version VERSION       # write it in pyproject.toml
    python scripts/release.py check-tag TAG             # refuse a tag that cannot be released
    python scripts/release.py notes TAG                 # print its section of the changelog

Exits 0 on success, 1 on failure. Standard library only.
"""

import argparse
import os
import re
import subprocess
import sys
import tomllib
import urllib.error
import urllib.request

VERSION_LINE = re.compile(r'^version = "[^"]*"$', re.MULTILINE)
RELEASE_VERSION = re.compile(r"\d+\.\d+\.\d+(rc\d+)?")


def git(*args: str) -> str:
    return subprocess.run(
        ["git", *args], stdout=subprocess.PIPE, text=True, check=True
    ).stdout.strip()


def read_version() -> str:
    with open("pyproject.toml", "rb") as file:
        return tomllib.load(file)["project"]["version"]


def test_version(run_number: int) -> str:
    """The version in pyproject.toml if it is not released yet, or the next minor, then .devN."""
    match = re.match(r"(\d+)\.(\d+)\.(\d+)", read_version())
    if not match:
        sys.exit(f"The version in pyproject.toml, {read_version()}, does not start with X.Y.Z.")
    major, minor, patch = (int(number) for number in match.groups())

    if git("tag", "--list", f"v{major}.{minor}.{patch}"):
        minor, patch = minor + 1, 0

    return f"{major}.{minor}.{patch}.dev{run_number}"


def set_version(version: str) -> None:
    with open("pyproject.toml", encoding="utf-8", newline="") as file:
        # Windows checkouts may have CRLF line endings, which "$" does not match.
        content = file.read().replace("\r\n", "\n")

    content, count = VERSION_LINE.subn(f'version = "{version}"', content)
    if count != 1:
        sys.exit(f"Expected one version line in pyproject.toml, found {count}.")

    with open("pyproject.toml", "w", encoding="utf-8", newline="\n") as file:
        file.write(content)


def changelog_section(version: str) -> str | None:
    """The text under the version's heading; a release candidate takes "Unreleased"."""
    if "rc" in version:
        heading = r"## Unreleased"
    else:
        heading = rf"## {re.escape(version)} - \d{{4}}-\d{{2}}-\d{{2}}"

    with open("CHANGELOG.md", encoding="utf-8") as file:
        match = re.search(rf"^{heading}\n(.*?)(?=^## |\Z)", file.read(), re.MULTILINE | re.DOTALL)

    if match is None or not match.group(1).strip():
        return None
    return match.group(1).strip()


def is_on_pypi(version: str) -> bool:
    try:
        with urllib.request.urlopen(f"https://pypi.org/pypi/rcspp/{version}/json", timeout=30):
            return True
    except urllib.error.HTTPError as error:
        if error.code == 404:
            return False
        raise


def coverage_gate_passed(commit: str) -> bool:
    """Whether the Coverage Gate passed on the commit; asks GitHub, through the gh command."""
    repository = os.environ["GITHUB_REPOSITORY"]
    passed = subprocess.run(
        [
            "gh",
            "api",
            "--paginate",
            f"repos/{repository}/commits/{commit}/check-runs?per_page=100",
            "--jq",
            '.check_runs[] | select(.conclusion == "success") | .name',
        ],
        stdout=subprocess.PIPE,
        text=True,
        check=True,
    ).stdout
    return "Coverage gate" in passed


def check_tag(tag: str) -> int:
    version = read_version()
    commit = git("rev-parse", "HEAD")
    errors = []

    if tag != f"v{version}":
        errors.append(f"The tag is {tag}, but the version in pyproject.toml is {version}.")

    if not RELEASE_VERSION.fullmatch(version):
        errors.append(f"{version} is not a release version: expected X.Y.Z or X.Y.ZrcN.")

    branches = git(
        "branch", "--remotes", "--contains", commit, "--list", "origin/main", "origin/release/*"
    )
    if not branches:
        errors.append(f"Commit {commit} is not on main or on a release/* branch.")

    if changelog_section(version) is None:
        section = "Unreleased" if "rc" in version else f"{version} - YYYY-MM-DD"
        errors.append(f'CHANGELOG.md has no text under a "## {section}" heading.')

    if is_on_pypi(version):
        errors.append(f"Version {version} is already on PyPI.")

    if not coverage_gate_passed(commit):
        errors.append(f"The Coverage Gate has not passed on commit {commit}.")

    for error in errors:
        print(f"::error::{error}")
    if errors:
        return 1

    print(f"{tag} can be released from commit {commit}.")
    return 0


def main() -> int:
    parser = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter
    )
    commands = parser.add_subparsers(dest="command", required=True)
    commands.add_parser("test-version").add_argument("run_number", type=int)
    commands.add_parser("set-version").add_argument("version")
    commands.add_parser("check-tag").add_argument("tag")
    commands.add_parser("notes").add_argument("tag")
    args = parser.parse_args()

    if args.command == "test-version":
        print(test_version(args.run_number))

    elif args.command == "set-version":
        set_version(args.version)

    elif args.command == "check-tag":
        return check_tag(args.tag)

    else:
        section = changelog_section(args.tag.removeprefix("v"))
        if section is None:
            sys.exit(f"CHANGELOG.md has no section for {args.tag}.")
        # The changelog has characters that a Windows console encoding may not have.
        sys.stdout.reconfigure(encoding="utf-8")
        print(section)

    return 0


if __name__ == "__main__":
    sys.exit(main())
