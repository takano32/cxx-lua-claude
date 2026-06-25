# cxx-lua — a Lua interpreter in C++23

A from-scratch implementation of the Lua programming language, written in modern
C++23. It is a tree-walking interpreter targeting **Lua 5.4 semantics** (and
matching Lua 5.5's float formatting), verified against a reference Lua with
hundreds of differential tests.

```lua
-- examples/fib.lua
local function fib(n)
  if n < 2 then return n end
  return fib(n - 1) + fib(n - 2)
end
for i = 1, 10 do io.write(fib(i), " ") end
print()
```

```
$ make
$ ./lua examples/fib.lua
1 1 2 3 5 8 13 21 34 55
```

## Features

The core language is implemented in full:

- **Values & types** — nil, boolean, **integer/float distinction** (64-bit ints
  and IEEE doubles with exact cross-type comparison), strings (byte arrays),
  tables, functions, and **coroutines** (`thread`).
- **Operators** — arithmetic (`+ - * / // % ^`), bitwise (`& | ~ << >>`),
  relational, logical (short-circuit `and`/`or`), concatenation, length — all
  with Lua's exact coercion and overflow/wraparound rules and metamethod
  fallbacks.
- **Tables & metatables** — array/hash hybrid storage, the full set of
  metamethods (`__index`, `__newindex`, `__call`, `__eq`, `__lt`, `__le`,
  `__concat`, `__len`, `__unm`, arithmetic/bitwise events, `__tostring`,
  `__metatable`, `__pairs`).
- **Functions** — closures with correct lexical scoping and shared upvalues,
  varargs (`...`), multiple return values, method syntax, and **proper
  tail-call optimization** (constant stack for `return f(...)`).
- **Control flow** — `if`/`elseif`/`else`, `while`, `repeat`/`until` (condition
  sees body locals), numeric & generic `for`, `break`, and `goto`/labels.
- **Coroutines** — `create`, `resume`, `yield`, `wrap`, `status`,
  `isyieldable`, `running`, `close` — implemented as stackful coroutines via
  `ucontext`, including yielding across `pcall`.
- **Error handling** — `error` (with levels), `assert`, `pcall`, `xpcall`, with
  Lua-faithful error messages including variable names (`(local 'x')`,
  `(field 'y')`, `(method 'z')`) and source-location truncation.

### Standard library

- **base** — `print`, `type`, `tostring`, `tonumber`, `pairs`, `ipairs`,
  `next`, `select`, `error`, `assert`, `pcall`, `xpcall`, `setmetatable`,
  `getmetatable`, `rawget`, `rawset`, `rawequal`, `rawlen`, `load`,
  `collectgarbage`, `_G`, `_VERSION`.
- **string** — `len`, `sub`, `upper`, `lower`, `rep`, `reverse`, `byte`,
  `char`, `format` (incl. `%q`/`%a`), and the full **Lua pattern matcher**
  (`find`, `match`, `gmatch`, `gsub` with classes, captures, anchors, `%b`,
  `%f`, position captures). Strings carry a metatable so `("x"):upper()` works.
- **table** — `insert`, `remove`, `concat`, `sort`, `pack`, `unpack`, `move`.
- **math** — `abs`, `ceil`, `floor`, `sqrt`, trig, `exp`, `log`, `fmod`,
  `modf`, `max`, `min`, `tointeger`, `type`, `random`, `randomseed`, `ult`,
  `pi`, `huge`, `maxinteger`, `mininteger`.
- **os** — `time`, `clock`, `date`, `difftime`, `getenv`, `exit`, `remove`,
  `rename`, `tmpname`.
- **io** — `open` (with file handles supporting `read`/`write`/`lines`/`seek`/
  `flush`/`close`), `lines`, `type`, `read`, `write`, `stdin`/`stdout`/`stderr`.
- **coroutine** — see above.
- **package** — `require`, `package.loaded`/`preload`/`path`, `loadfile`,
  `dofile`.

## Building

Requires a C++23 compiler (developed with GCC 16) and `make`.

```
make            # builds ./lua
make test       # runs the test suite (diffs against a reference `lua` if present)
make clean
```

## Usage

```
./lua script.lua [args...]   # run a file (args available via ... and the `arg` table)
./lua                        # interactive REPL
```

## Architecture

A clean pipeline, one concern per file:

```
source → Lexer → tokens → Parser → AST → Interpreter (tree-walker)
```

| File | Role |
|------|------|
| `value.{hpp,cpp}` | `Value` (a `std::variant` tagged union), `Table`, hashing/equality |
| `lexer.{hpp,cpp}` | tokenizer (numbers, strings, long brackets, comments) |
| `ast.hpp` | expression/statement node hierarchy |
| `parser.{hpp,cpp}` | recursive-descent parser with precedence climbing |
| `interpreter.{hpp,cpp}` | evaluator: scopes, closures, metamethods, operators, calls, TCO |
| `lib_*.cpp` | the standard library |

Design notes:

- **Memory** — heap objects are reference-counted (`std::shared_ptr`). Reference
  cycles between tables/closures are *not* collected (no tracing GC yet); this is
  the main known limitation.
- **Scopes** — lexical environments are chains of `shared_ptr<Value>` cells, so
  closures capturing a variable share (and can mutate) the same storage, with
  Lua-correct per-declaration scoping.
- **Deep recursion** — the interpreter runs on a thread with a large stack and
  performs tail-call optimization, supporting recursion depth comparable to
  reference Lua while erroring gracefully on overflow.
- **Coroutines** — stackful, via `ucontext`; the interpreter's per-activation
  execution state is swapped on every context switch.

## Testing

The implementation is validated by **differential testing** against a reference
Lua:

- `tests/corpus.json` — 277 golden conformance tests across 11 areas
  (arithmetic, bitwise, comparison, strings, patterns, tables, metatables,
  closures, multiple-values, …), each with output captured from the reference.
- `tests/lua/*.lua` — hand-written programs covering control flow, errors,
  math, coercion, metatables, coroutines, and a realistic integration program
  (OOP + iterators + string processing + coroutines + serialization).

`make test` runs everything and diffs against the reference `lua` on `PATH`
(ignoring pointer addresses, which legitimately differ). `tests/run_corpus.py`
runs the JSON corpus and can re-validate the golden output with `--revalidate`.

## Known limitations

- No tracing garbage collector — reference cycles leak, and file handles are
  closed on explicit `close()` (or process exit) rather than via `__gc`.
- No `utf8`, `string.pack`/`unpack`, or `debug` library yet.
- `os.date`/`os.time` use the host C library and locale.
- The exact text of "module not found" and a few argument errors lists
  implementation-specific search paths.
