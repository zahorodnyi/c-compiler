# c-compiler

Compiler and AST interpreter for a subset of C targeting **macOS ARM64**, written in C++23 with Flex and Bison.

## Features

- **Frontend:** Flex lexer and conflict-free Bison LALR(1) parser (`src/lexer.l`, `src/parser.y`).
- **Semantic Analysis:** Nested lexical scopes, symbol resolution, function signature and return-type checks (`src/sema.*`).
- **Execution & Codegen:** Direct AST tree-walk interpreter (`src/interp.*`) and Darwin ARM64 assembly generator (`src/codegen.*`).
- **AST Explorer:** Standalone browser visualizer in `web/index.html` (D3.js).

### Supported C Subset

- Types: `int`, `void`, string literals in `printf`
- Control flow: `if` / `else`, `while`, `for`, `return`, block scopes `{ ... }`
- Operators: `+ - * / %`, `++ -- += -=`, `== != < <= > >=`, `&& || !`, `=`
- Functions: recursion, multiple parameters, built-in `printf`

## Build & Usage

Requires macOS (`arm64`) with Xcode Command Line Tools (`clang++`, `flex`, `bison`, `make`).

```bash
make

# Compile to a native ARM64 executable
./build/c-compiler examples/factorial.c -o build/factorial
./build/factorial

# Other modes
./build/c-compiler -S examples/factorial.c               # emit ARM64 assembly (.s)
./build/c-compiler --run examples/fibonacci.c            # run via AST interpreter
./build/c-compiler --check examples/control_flow.c       # syntax & semantic check only
./build/c-compiler --ast examples/factorial.c            # print AST as text
./build/c-compiler --ast-json examples/factorial.c       # export AST as JSON
```

To inspect an AST in the browser, open `web/index.html` and load or drop any `--ast-json` output.

## Tests

```bash
make test
```
