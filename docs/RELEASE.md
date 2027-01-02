# Making a release

The version is in the file `VERSION`; `gus --version` has to say the same.
Everything below is run from the top of the tree. How long the tests take is in
`docs/BUILD.md`.

1. **Settle what is open.** `docs/LICENSES.md` (marked questions), the line in
   `docs/TESTING.md` that says how feedback is returned.
2. **Version.** Set `VERSION` and `GUS_VERSION_STR` in `src/include/gus.h`; `make dist` refuses if they
   differ. It takes the release notes from `docs/RELEASE-<version>.md`, so a file of that name has to be
   there; remove that of the `-dev` version. When work on the next version begins, the notes of the
   released one go to `docs/releases/`, and the link in `README.md` with them. The headings of `docs/TESTING.md` and `docs/FEEDBACK.md` name the
   version, too, and so do pictures of the home window: step 4 is always due.
3. **Test.** All of it must pass:

   ```sh
   make -j8 check
   make smoke smoke-cmmc smoke-dos
   make test-print
   make gate-g1
   make gate-g2        # 2 minutes with G2_JOBS=16
   make gate-users     # 32 runs of four users typing
   ```

4. **Samples and pictures**, if the programs look different or write
   different files: `make samples shots`, then look at `docs/SCREENS.md`. `git diff --stat
   samples` shows whether a file format changed.
5. **Notes.** Fill in the tables of `docs/RELEASE-<version>.md` from the output of the
   gates (`make gate-g1`, `tests/gate/g2.sh BUILDDIR --report`). Bring the known problems in
   `docs/TESTING.md` in line with `docs/TODO.md`, and the numbers of floppies with what
   `make dist` prints.
6. **Commit** everything: the archive of the sources is made from the commit (`git archive`), so
   what is not committed is missing in it.
7. **Pack and try the packages:**

   ```sh
   make release        # refuses a tree with changes; make dist, make dist-check
   ```

   The archives and `SHA256SUMS` are in `dist/<version>/`. `dist-check` unpacks each
   one, opens the samples with it and compares the version.
8. **Tag** the commit `v<version>`, for instance `git tag -a v0.2.0-alpha2`.
9. **Give out** the four archives, the images of the floppies, `SHA256SUMS`, and the
   release notes. The
   archive of the sources has to be offered wherever the others are: the licence
   asks for that.
10. **Keep** `dist/<version>/` (another `make dist` with the same `VERSION` empties this
    directory first, and only this one: use `DIST=build/<name>/dist` for trials)
    and the output of the gates with the tag's name.
