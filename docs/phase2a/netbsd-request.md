# Request to the NetBSD session: tell a program that its output was stopped

Not yet sent: the NetBSD session was not running when this was written (2027-01-01). To be passed on by the owner or sent when that session is listed again.

## Why

On a terminal that needs flow control, Ctrl+S stops output and Ctrl+Q starts it again. A user who presses Ctrl+S by habit, meaning Save, sees the screen stop and takes the program for dead (UX-008 in [UX-OBSERVATIONS.md](../UX-OBSERVATIONS.md)). GUS will switch flow control off where the terminal does not need it. On a real VT100 at speed it must stay on, and there GUS cannot see the Ctrl+S at all: the terminal driver takes it.

## What is asked

A way for a program to learn that output on its terminal is stopped by the other side, and that it started again. Any of these would serve, in the order GUS would like them:

1. A signal or a `poll` event when the state changes, with an `ioctl` to read the state.
2. Only the `ioctl`, which GUS would ask when its output has not drained for about a second.
3. Word on whether something that exists already answers it (for example the `TS_TTSTOP` state through an existing call).

## What GUS does with it

It cannot draw on the stopped terminal. When output starts again it draws "Output was stopped with Ctrl+S. Ctrl+Q starts it again; Save is ..." on the last line once, and it can ring the bell of another session's operator if one is set. For the general case on other systems GUS falls back to the timer in point 2.

## Also noted for that session

- The kernel printed "timecounter went backwards" once during a four-user run in December. Not seen again.
- The CMMC-68 image has no zone database, so GUS falls back to the fixed offset.
