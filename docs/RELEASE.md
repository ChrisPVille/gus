# Making a release

The version is in the file `VERSION`; `gus --version` has to say the same.
Everything below is run from the top of the tree. How long the tests take is in
`docs/BUILD.md`.

1. **Settle what is open.** `docs/LICENSES.md` (marked questions, above all where
   Open Watcom's source can be had), the line in `docs/TESTING.md` that says how
   feedback is returned (`grep -n '\[OWNER' docs/*.md` finds what is left).
2. **Version.** Set `VERSION` and the number in the program. Rename
   `docs/RELEASE-<version>.md`, whose name `make dist` takes from `VERSION`, and
   the version in the headings of `docs/TESTING.md` and `docs/FEEDBACK.md`.
3. **Test.** All of it must pass:

   ```sh
   make -j8 check
   make smoke smoke-dos smoke-cmmc
   make test-print
   make gate-g1
   make gate-g2        # when it is there
   ```

4. **Samples and pictures**, if the programs look different or write
   different files: `make samples shots`, then look at `docs/SCREENS.md`. `git diff --stat
   samples` shows whether a file format changed.
5. **Notes.** Fill in the tables of `docs/RELEASE-<version>.md` from the output of the
   gates; a table between its two comments can be left out. Bring the known problems in
   `docs/TESTING.md` in line with `docs/TODO.md`. Remove the line "DRAFT".
6. **Commit** everything: the archives are made from a commit.
7. **Pack and try the packages:**

   ```sh
   make release        # refuses a tree with changes; make dist, make dist-check
   ```

   The archives and `SHA256SUMS` are in `build/dist/`. `dist-check` unpacks each
   one, opens the samples with it and compares the version.
8. **Tag** the commit `v<version>`, for this one `git tag -a v0.2.0-alpha1`.
9. **Give out** the four archives, `SHA256SUMS`, and the release notes. The
   archive of the sources has to be offered wherever the others are: the licence
   asks for that.
10. **Keep** `build/dist/` and the output of the gates with the tag's name.
