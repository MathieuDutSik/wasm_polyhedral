# wasm_polyhedral

WebAssembly bindings exposing selected entry points of
[polyhedral_common](https://github.com/MathieuDutSik/polyhedral_common) to
JavaScript. Built with Emscripten + embind.

The artifacts are vendored into the interactive Tools page on
<https://mathieudutsik.github.io/Tools.html>.

## Layout

```
src/                  C++ files registering EMSCRIPTEN_BINDINGS(...)
build.sh              Compile every src/*.cpp into dist/<name>.js + .wasm
dist/                 Built artifacts. Committed so consumers don't need a
                      C++ toolchain to deploy the site.
```

## Bindings

The current module exposes one combined binary (`polyhedral.{js,wasm}`)
holding every WASM entry point. Each entry registers via
`emscripten::function(...)` in `src/polyhedral_bindings.cpp`:

| JS function name                       | Polyhedral_common routine                |
|----------------------------------------|------------------------------------------|
| `testCopositivity`                     | `TestCopositivity`                       |
| `testStrictCopositivity`               | `TestStrictCopositivity`                 |
| `testCopositiveFactorization`          | `TestingAttemptStrictPositivity`         |
| `testShortestVectorsRealizability`     | `SHORT_TestRealizabilityShortestFamily`  |
| `shortestVectorsAutomorphismGroup`     | `SHORT_GetStabilizer`                    |
| `gramCanonicalForm`                    | `ComputeCanonicalForm`                   |
| `polytopeNormDensities`                | `ComputePolyNormPacking`, `ComputePolyNormCovering` |
| `isMinimalCovering`                    | `PolyNorm_IsMinimalCovering`             |
| `minimalCoveringPolytope`              | `PolyNorm_MinimalCoveringPolytopeGrid`, `PolyNorm_MinimalCoveringPolytope` |
| `coveringPath`                         | `PolyNorm_ComputeCoveringPath`           |

## The nonlinear eigenvalue module

A second, independent module, `nonlinear.{js,wasm}` (factory
`createNonlinearModule`), exposes the code of
[Nonlinear_matrix_computation](https://github.com/MathieuDutSik/Nonlinear_matrix_computation):

| JS function name                          | Routine                                  |
|-------------------------------------------|------------------------------------------|
| `l1Spectrum(rows, cols, entries)`         | `ComputeL1NonlinearSpectrum` (src_l1spectrum) |
| `l1SNumbers(rows, cols, entries, method)` | `ComputeL1SNumbers`, method `"slp"` or `"es"`, certified |
| `linf1Spectrum(rows, cols, entries)`      | `ComputeInfOneNonlinearSpectrum`, A : l^inf -> l^1, n <= 7 |
| `paretoSpectrum(n, entries, mode)`        | src_pareto, mode `"exact"`, `"certify"`, `"float"` or `"sample"` |

The entries are a plain JS array of strings (integers or `p/q`), row-major.
Each function returns a JSON string, `{"error": ...}` on a failure:

```js
const m = await createNonlinearModule();
const r = JSON.parse(m.paretoSpectrum(2, ["8", "-1", "3", "4"], "exact"));
// r.eigenvalues[i]: {approx, certified, rational, value | poly + interval,
//                    supports, x (for a rational value)}
```

It is built by `build_nonlinear.sh`, which needs neither nauty nor GMP:
`src/wasm_shim/NumberTheory.h` comes first in the include path and replaces
the GMP arithmetic by the header-only boost `cpp_rational`. The script
expects `Nonlinear_matrix_computation` (with its `polyhedral_common`
submodule) as a sibling of this repo; override with
`NONLINEAR_MATRIX_COMPUTATION=/path`. On Intel macOS, where Homebrew no
longer provides emscripten, use emsdk:

```bash
git clone https://github.com/emscripten-core/emsdk.git ~/emsdk
~/emsdk/emsdk install latest && ~/emsdk/emsdk activate latest
source ~/emsdk/emsdk_env.sh
./build_nonlinear.sh
```

The site loads `/wasm/nonlinear.js` in a Web Worker (the inline script at
the end of `Tools.html`); copy `dist/nonlinear.{js,wasm}` into its `wasm/`.

## Building locally

Requires Emscripten + Boost + Eigen.

```bash
brew install emscripten boost eigen
./build.sh
```

By default the script expects `polyhedral_common` to live at
`../../GITmathieu/polyhedral_common`. Override with:

```bash
POLYHEDRAL_COMMON=/path/to/polyhedral_common ./build.sh
```

The script runs a node-based smoke test at the end. If it prints
`smoke test OK`, the artifacts in `dist/` are ready to be vendored.

## Consuming from the website

In the static-site repo (`mathieudutsik.github.io`):

```bash
./pull-wasm.sh         # copies dist/polyhedral.{js,wasm} into wasm/
```

then commit the result. The page loads `/wasm/polyhedral.js` and calls:

```js
const m = await createPolyhedralModule();
const r = m.testCopositivity(3, ["1","0","0","0","1","0","0","0","1"]);
// r.isCopositive : bool
// r.nature       : string
// r.witness      : VectorString  (use r.witness.size() / r.witness.get(i))
```

## Adding a new binding

1. Add the entry-point function inside `src/polyhedral_bindings.cpp` and
   register it in the `EMSCRIPTEN_BINDINGS(polyhedral_module)` block.
2. Extend the node smoke test at the bottom of `build.sh` to exercise it.
3. Bump the table above and (if the binding needs a new include path)
   the `INCLUDES` array in `build.sh`.
