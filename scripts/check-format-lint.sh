#!/usr/bin/env bash
set -euo pipefail

repo_root="$(git rev-parse --show-toplevel)"
cd "${repo_root}"

clang_format="${CLANG_FORMAT:-clang-format}"
build_dir="${BUILD_DIR:-${repo_root}/build-strict}"
generator="${CMAKE_GENERATOR:-Ninja}"

if ! command -v "${clang_format}" >/dev/null 2>&1; then
    echo "error: ${clang_format} not found in PATH (override with CLANG_FORMAT=...)" >&2
    exit 1
fi

mapfile -d '' cpp_files < <(
    git ls-files -z -- include/elt src tests tools | grep -zE '\.(cpp|hpp)$'
)

if ((${#cpp_files[@]} == 0)); then
    echo "error: no tracked first-party C++ files found" >&2
    exit 1
fi

echo "==> Checking C++ formatting (${#cpp_files[@]} files) with ${clang_format}"
"${clang_format}" --dry-run --Werror "${cpp_files[@]}"

cmake_args=(
    -S "${repo_root}"
    -B "${build_dir}"
    -G "${generator}"
    -DBUILD_TESTING=ON
    -DELATE_STRICT_NAMING=ON
    -DELATE_WARNINGS_AS_ERRORS=ON
)
if [[ -n "${CLANG_TIDY:-}" ]]; then
    cmake_args+=("-DELATE_CLANG_TIDY=${CLANG_TIDY}")
fi

echo "==> Configuring strict naming build in ${build_dir}"
cmake "${cmake_args[@]}"

echo "==> Building with strict naming checks"
cmake --build "${build_dir}"
