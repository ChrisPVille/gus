# Models behind the transform design

Throwaway Python models that [transform.md](../transform.md) was checked with (its section 11). They are not part of the program and no test runs them. They show that the rules converge, not that the C code does; the C tests and the fuzzer do that.

- `tx.py`: the text walk with comment ranges, on random pairs.
- `sim.py`: clients and a server with one batch in flight, random delays, undo.
- `grid.py`: cells, row shifts as the editor makes them, names.
