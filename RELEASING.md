# Releasing rcspp

How rcspp is versioned, what users can rely on between versions, and how a release is made.
For maintainers; users only need the first three sections.

## Version numbers

Versions have three numbers, `MAJOR.MINOR.PATCH`. Until 1.0, `MAJOR` is `0` and:

| Change | Next version | Example |
|---|---|---|
| A breaking change, a new feature, or a new default | `MINOR` | `0.1.2` to `0.2.0` |
| Bug fixes only | `PATCH` | `0.1.2` to `0.1.3` |

A user who accepts fixes but no breaking change can therefore require `rcspp>=0.1.2,<0.2`.

From 1.0 on, versions follow [Semantic Versioning](https://semver.org): a breaking change needs a new `MAJOR`.

Two suffixes mark versions that are not final:

- **`0.2.0rc1`**: a release candidate, published on PyPI. `pip install rcspp` ignores it unless it is asked for.
- **`0.2.0.dev57`**: a test build, published on TestPyPI only. The publish workflow adds the suffix; it is not
  committed.

The version is written in one place, `pyproject.toml`. Everything else reads it from there. On `main` it is the
version of the last release: only a release pull request changes it, and other pull requests leave it alone.

## What is covered

**Python: covered.** The public API is every documented name in the `rcspp` modules whose name does not start with
an underscore (`rcspp.graph`, `rcspp.resource`, ...). `rcspp._core` and the other underscored modules and names are
private and can change in any version.

**C++: not covered yet.** The C++ library is built from source, and its API can change in any version, including a
`PATCH`. The changelog still lists the changes.

**Compiled extensions** of rcspp, built against its C++ headers, must be rebuilt for each rcspp version.

### What counts as breaking

Breaking:

- removing or renaming a public name, or changing its arguments in a way that refuses a call that worked;
- changing what a public function returns, or what a result's status means;
- dropping a Python version or a platform.

Not breaking:

- returning a different path of the same cost, or the paths in another order;
- a different running time, number of labels, or number of iterations;
- for a heuristic, returning a different path;
- correcting a wrong result, even if a model relied on it. The changelog says so.

### Deprecation

When it is practical, a public name is deprecated before it is removed: it keeps working for at least one `MINOR`
version, with a `DeprecationWarning` that names the replacement. When it is not, the changelog says how to migrate.

## Supported versions

- **rcspp:** only the latest release gets fixes.
- **Python:** every version that still receives security fixes, from the minimum in `pyproject.toml`. A new Python
  version is added once the dependencies support it. One that has reached its end of life is dropped in a `MINOR`.
- **Platforms with wheels:** Linux x86_64 (glibc 2.28 or later), Windows x86_64, and macOS on Apple silicon. Others
  build from the source distribution, which needs CMake and a C++23 compiler.

## Changelog

[CHANGELOG.md](CHANGELOG.md) has one section per release, newest first, and an `Unreleased` section at the top.

- A pull request that changes something for users adds its entry under `Unreleased`.
- A breaking change starts with **Breaking** and says what to write instead.
- A release renames `Unreleased` to `## 0.2.0 - YYYY-MM-DD` and opens a new, empty one. Entries stay under
  `Unreleased` during release candidates.

## When to release

There is no fixed schedule. Release when `main` holds something users would want, and release a fix for a wrong
result as soon as it is merged. Open pull requests do not hold up a release.

Before starting:

- the Coverage Gate passes on `main`, and so does a CI Full run on the same commit;
- no open issue reports a wrong result, unless it is listed in the changelog as a known issue.

## Test builds

Anyone with write access can publish a test build of any branch on TestPyPI, as often as needed: run the publish
workflow from the Actions tab and pick the branch. There is no version to edit and no approval. Building for a single
Python version is faster.

The workflow numbers the build `X.Y.Z.devN`. `N` is the run number, so every run gets a new version. `X.Y.Z` is the
next `MINOR` after the last release, or the version in `pyproject.toml` if that one is not released yet. To install
the newest test build:

```sh
pip install --pre --index-url https://test.pypi.org/simple/ --extra-index-url https://pypi.org/simple rcspp
```

## Making a release

Publishing needs two maintainers: one pushes the tag, another approves the upload.

1. **Publish a test build** of `main`, and check that its page looks right and that it installs.

2. **Open the release pull request**, from a short-lived branch. It sets the new version in `pyproject.toml`, dates
   the changelog section, and changes nothing else. Merge it.

3. **Tag the merged commit** on `main`, not the branch's own commit, and push the tag:

   ```sh
   git fetch origin
   git tag -s v0.2.0 -m "rcspp 0.2.0" <commit>
   git push origin v0.2.0
   ```

4. **Approve the upload.** The workflow checks the tag, builds the wheels and the source distribution, and tests
   them. It then waits for a maintainer to approve the `pypi` environment, uploads, and creates the GitHub Release
   from the changelog section.

5. **Check** that `pip install rcspp==0.2.0` works in a new environment.

**A release candidate** follows the same steps with `0.2.0rc1` as the version, and without dating the changelog.
Use one for the first release, and for any release that changes the packaging or much of the API.

**A patch when `main` has moved on** starts from a branch at the last tag, named `release/0.2`. Merge the fix into
`main` first, then cherry-pick it onto that branch through a pull request, and follow the steps from there.
Then add the patch's section to the changelog on `main`.

## What the workflow refuses

For PyPI, these are checked before anything is built:

- the tag is not `v` followed by the version in `pyproject.toml`;
- the version is a `.dev` version;
- the tagged commit is not on `main` or on a `release/*` branch;
- the changelog has no section for the version, or nothing under `Unreleased` for a release candidate;
- the version is already on PyPI;
- the Coverage Gate has not passed on the tagged commit. If it is still running, re-run the job once it is done.

## When something goes wrong

**The workflow failed before the upload.** If the cause is outside the repository (a runner, the network), re-run
the failed jobs. If the code or the version is wrong, fix it and release the next number. Tags are never moved or
deleted, so a number can be skipped.

**The upload succeeded but the GitHub Release did not.** Re-run that job alone, or create the release by hand from
the tag.

**A published release is broken.** PyPI never accepts the same version twice, so it cannot be replaced.
[Yank](https://docs.pypi.org/project-management/yanking/) it, which hides it from new installs but not from users who
pin it, and release a fix as the next `PATCH`.
