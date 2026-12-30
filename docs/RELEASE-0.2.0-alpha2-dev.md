# GUS 0.2.0-alpha2-dev

This is the tree in development after 0.2.0-alpha1; it is not a release. Testers use 0.2.0-alpha1 and its notes, [RELEASE-0.2.0-alpha1.md](RELEASE-0.2.0-alpha1.md), which still describe what the program does, what the DOS edition lacks and what is known to be wrong.

## Changed since 0.2.0-alpha1

- The source tree was put in order: the specification and the pictures are in `docs/`, the resources in `src/res/`, the parts of the build in `tools/mk/`. Nothing in the program changed with it.
- `make dist` writes the release files to `dist/<version>/` and empties that folder first.
- Builds and tests write nothing outside `build/` and `dist/`.
- A unit test of Notes in linear mode no longer depends on the second in which it runs.
