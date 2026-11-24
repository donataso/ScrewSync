# G-code

## Differences from LinuxCNC

Stricter:

- All syntax errors are found at save, also in code that never runs.
- `%`, and M2/M30 as a literal number, are looked for at load. A program
  with neither is refused, also if `M#1` or a routine would end it.
- The number of subs per program is limited. Duplicate `sub` names are
  refused.
- A `sub` inside a block is refused.
- Computed labels, `o[<expr>]` and `o#<n>`, are for `call` only.
- A label belongs to one block of its sub, or of the main program.
- `break` and `continue` need the label of an open `while` or `do`.
- `return` outside a sub is refused.
- `endsub` with the label of another sub is refused.
- Only one sign before a value: `--1` is refused.
- `0 ** -1`, and a negative base with a power that is not an integer, are
  errors.
- `MOD` by 0 is an error, also in a condition.
- `#<a>=5 #<b>=#<a>` is an error if `a` is new.
- `EXISTS` takes named parameters only.
- A parameter that cannot be read in `PRINT` is an error.

Other:

- If a program calls a `sub` before it passes it, the step count of the
  program is unknown, and the check for axes and probe at job start stops
  at that call. Each move is still checked when it runs.
- A `break` or `return` out of a loop does not change how other loops run.
- A LatheCode program needs no M2 or M30.
