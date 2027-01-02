# GUS 0.3.0-dev

This is the tree in development after 0.2.0-alpha2; it is not a release. Testers use 0.2.0-alpha2 and its notes, [RELEASE-0.2.0-alpha2.md](releases/RELEASE-0.2.0-alpha2.md), which still describe what the program does, what the DOS edition lacks and what is known to be wrong.

Phase 3 (the workgroup server and co-editing) is being built here. Its plan is [phase3.md](phase3.md).

## Changed since 0.2.0-alpha2

- The scripted tests hold the program's clock and no longer wait for time to pass. Nothing in the program changed with it.
- In gate G2 a power-cut leg that tried no cut fails.
- The formula helper of Calc opens after half a second without a key, or at once with Alt+Down or Alt+J (Esc J), and no longer at the first letter. On DOS a formula with a function that is typed without a pause reads nothing from the disk.
- On the Desk each entry of the bottom row has one marked letter, as in a menu: D is Cards, L is Cal and E is Settings, the others have their first letter. The letter goes there from anywhere, and Enter starts it. C no longer goes round Calc, Cards and Cal.
- GUS-Lite, the edition for DOS, knows the names of all functions of Calc. A formula with one that it does not have shows `#LITE!` and no longer `#NAME?`; the last line and the formula helper say so, and the formula is kept. Workbooks of GUS-Lite 0.2.0 open as before. Work in a workbook that GUS-Lite 0.2.0 had not saved when it stopped is not restored: the program says so and keeps it in a file beside the workbook. Save and close all workbooks before upgrading.
