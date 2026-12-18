#!/bin/bash
# Build the WebAssembly bindings of Nonlinear_matrix_computation (the
# nonlinear spectrum and s-numbers on l^1, and the Pareto spectrum) into
# dist/nonlinear.{js,wasm}. The output is vendored into the site repo
# mathieudutsik.github.io under wasm/.
#
# Requires:
#   * emscripten (em++ on PATH), e.g. `source ~/emsdk/emsdk_env.sh`
#   * boost and eigen headers
#   * a checkout of Nonlinear_matrix_computation, with its polyhedral_common
#     submodule, as a sibling of this repo (override with the
#     NONLINEAR_MATRIX_COMPUTATION env var)
#
# Unlike build.sh this module needs neither nauty nor GMP: src/wasm_shim
# replaces NumberTheory.h by the header-only boost arithmetic.

set -euo pipefail

cd "$(dirname "$0")"

NMC="${NONLINEAR_MATRIX_COMPUTATION:-$(cd ../Nonlinear_matrix_computation && pwd)}"
PC="$NMC/polyhedral_common"
BCPP="$PC/basic_common_cpp"
BREW_PREFIX="$(brew --prefix 2>/dev/null || echo /opt/homebrew)"
BOOST_INC="${BOOST_INC:-$BREW_PREFIX/opt/boost/include}"
EIGEN_INC="${EIGEN_INC:-$BREW_PREFIX/include/eigen3}"

for d in "$NMC/src_pareto" "$NMC/src_l1spectrum" "$BCPP/src_number" "$BOOST_INC" "$EIGEN_INC"; do
    if [ ! -d "$d" ]; then
        echo "Required directory missing: $d" >&2
        exit 1
    fi
done

INCLUDES=(
    -Isrc/wasm_shim
    -I"$BCPP/src_basic"
    -I"$BCPP/src_number"
    -I"$BCPP/src_matrix"
    -I"$BCPP/src_comb"
    -I"$BCPP/src_graph"
    -I"$BCPP/sparse-map/include/tsl"
    -I"$BCPP/robin-map/include/tsl"
    -I"$BCPP/hopscotch-map/include/tsl"
    -I"$PC/src_poly"
    -I"$PC/src_group"
    -I"$PC/permutalib/src"
    -I"$NMC/src_pareto"
    -I"$NMC/src_l1spectrum"
    -I"$BOOST_INC"
    -I"$EIGEN_INC"
)

CXXFLAGS=(
    -std=c++20
    -O3
    -flto
    -Wall
    -Wno-deprecated-declarations
    -Wno-pragma-clang-attribute
    -D_LIBCPP_ENABLE_CXX20_REMOVED_TYPE_TRAITS
    -DWASM_PLATFORM
)

# See build.sh for the meaning of the link flags.
LINKFLAGS=(
    --bind
    -s MODULARIZE=1
    -s EXPORT_NAME=createNonlinearModule
    -s ALLOW_MEMORY_GROWTH=1
    -s DISABLE_EXCEPTION_CATCHING=0
    -s ENVIRONMENT=web,worker,node
)

mkdir -p dist
SRC=src/nonlinear_bindings.cpp
echo "==> Building $SRC -> dist/nonlinear.js, dist/nonlinear.wasm"
em++ "${CXXFLAGS[@]}" "${INCLUDES[@]}" "${LINKFLAGS[@]}" "$SRC" -o dist/nonlinear.js
ls -lh dist/nonlinear.js dist/nonlinear.wasm

echo "==> Running node smoke test"
node --no-warnings -e '
const create = require("./dist/nonlinear.js");
create().then(m => {
    const fail = (msg) => { console.error("FAIL: " + msg); process.exit(1); };
    // Pinto da Costa - Seeger: Pi([[8,-1],[3,4]]) = {8, 7, 5}.
    const p1 = JSON.parse(m.paretoSpectrum(2, ["8","-1","3","4"], "exact"));
    console.log("pareto pcs2 :", JSON.stringify(p1.eigenvalues.map(e => e.value)));
    if (p1.error || p1.eigenvalues.map(e => e.value).join() !== "8,7,5") fail("pcs2");
    // [[1,-1],[-1,2]]: only (3-sqrt 5)/2.
    const p2 = JSON.parse(m.paretoSpectrum(2, ["1","-1","-1","2"], "exact"));
    console.log("pareto park2 :", JSON.stringify(p2.eigenvalues));
    if (p2.error || p2.eigenvalues.length !== 1 || p2.eigenvalues[0].poly !== "t^2 - 3*t + 1") fail("park2");
    // Qi 4x4 matrix: 23 values, in all the enumeration modes.
    const qi = ["100","106","-18","-81","92","158","-24","-101","2","44","37","-7","21","38","0","2"];
    for (const mode of ["exact", "certify", "float"]) {
        const r = JSON.parse(m.paretoSpectrum(4, qi, mode));
        console.log("pareto qi4 " + mode + " :", r.error || r.eigenvalues.length);
        if (r.error || r.eigenvalues.length !== 23) fail("qi4 " + mode);
    }
    const s = JSON.parse(m.paretoSpectrum(4, qi, "sample"));
    console.log("pareto qi4 sample :", s.eigenvalues.length);
    if (s.error || s.eigenvalues.length === 0 || !s.eigenvalues.every(e => e.certified)) fail("qi4 sample");
    // Bad input.
    const bad = JSON.parse(m.paretoSpectrum(2, ["1","x","0","1"], "exact"));
    console.log("bad entry :", bad.error);
    if (!bad.error) fail("expected an error");
    // l^1: diag(3, -2, 1) has Lambda = {3, 2, 1}.
    const d = JSON.parse(m.l1Spectrum(3, 3, ["3","0","0","0","-2","0","0","0","1"]));
    console.log("l1 diag :", JSON.stringify(d.eigenvalues.map(e => e.value)), "norm", d.norm);
    if (d.error || d.eigenvalues.map(e => e.value).join() !== "3,2,1") fail("l1 diag");
    const h = JSON.parse(m.linf1Spectrum(4, 4, ["1","1","1","1","1","-1","1","-1","1","1","-1","-1","1","-1","-1","1"]));
    console.log("inf1 H4:", JSON.stringify(h.eigenvalues.map(e => e.value)), "norm", h.norm);
    if (h.error || h.eigenvalues.map(e => e.value).join() !== "8,4") fail("inf1 H4");
    const g = JSON.parse(m.linf1Spectrum(3, 3, ["1","0","0","0","2","0","0","0","4"]));
    if (g.error || g.eigenvalues.map(e => e.value).join() !== "7,6,5,4,3,2,1") fail("inf1 diag");
    // s-numbers of a 3x3 matrix: b_1 = ||A||, certified brackets ordered.
    const A = ["1","2","0","-1","1","3","2","0","1"];
    const sn = JSON.parse(m.l1SNumbers(3, 3, A, "es"));
    console.log("l1 snumbers :", JSON.stringify(sn.snumbers.map(r => [r.k, r.lowerB && r.lowerB.exact, r.upperA && r.upperA.exact])));
    if (sn.error || sn.snumbers.length !== 3 || sn.snumbers[0].lowerB.exact !== "4") fail("snumbers");
    console.log("smoke test OK");
});
'
