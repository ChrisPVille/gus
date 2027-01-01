# Request to the NetBSD session: tell a program that its output was stopped

Answered on 2027-01-01. Nothing is open.

## The question

On a terminal that needs flow control, Ctrl+S stops output and Ctrl+Q starts it again. A user who presses Ctrl+S by habit, meaning Save, sees the screen stop and takes the program for dead (UX-008 in [UX-OBSERVATIONS.md](../UX-OBSERVATIONS.md)). The terminal driver took the Ctrl+S, so GUS could not see it. The request was for a signal, a `poll` event or an `ioctl` that tells a program so.

## The outcome

- The owner declined a kernel interface. None is needed.
- GUS switches `IXON` off, reads the two bytes itself and stops and starts the output with `tcflow()`. So it knows the state, on every POSIX system. When output goes on after a second or more, the last line says "Ctrl+S stopped the screen. Save: Esc -" once. When GUS ends, also by a signal, the line is started again and its modes are put back.
- The CMMC-68 image had no zone database. Five zone files are in the MRAM root now: UTC, Europe/Berlin, America/New_York, Asia/Tokyo and Australia/Sydney.
