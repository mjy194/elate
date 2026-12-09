"""Build the optional Viewer JSX compiler pack, offline from cached inputs."""

import argparse
import base64
import hashlib
import io
import json
import os
from pathlib import Path
import shutil
import subprocess
import tarfile
import tempfile


def checked_archive(packages, name, info):
    archive = packages / f"{name}-{info['version']}.tgz"
    data = archive.read_bytes()
    algorithm, expected = info["integrity"].split("-", 1)
    if algorithm != "sha512" or base64.b64encode(hashlib.sha512(data).digest()).decode() != expected:
        raise ValueError(f"{archive.name} does not match packages/react/package-lock.json")
    return data


def extract(data, dest):
    dest.mkdir(parents=True)
    with tarfile.open(fileobj=io.BytesIO(data), mode="r:gz") as archive:
        for member in archive.getmembers():
            if member.name == "package":
                continue
            if not member.name.startswith("package/") or not (member.isdir() or member.isfile()):
                raise ValueError("Unexpected file in locked renderer input archive")
            member.name = member.name.removeprefix("package/")
            archive.extract(member, dest, filter="data")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--packages", required=True, type=Path, help="Directory of verified-version npm .tgz inputs")
    parser.add_argument("--output", required=True, type=Path, help="New jsx-compiler pack directory")
    parser.add_argument("--go", default="go", help="Absolute Go binary, or go on PATH")
    args = parser.parse_args()
    if args.output.exists():
        parser.error("--output must not already exist")
    args.output.parent.mkdir(parents=True, exist_ok=True)
    tool = Path(__file__).resolve().parent
    source = tool.parents[2]
    react = source / "packages" / "react"
    lock = json.loads((react / "package-lock.json").read_text(encoding="utf-8"))["packages"]
    environment = {
        **os.environ,
        "CGO_ENABLED": "1",
        "GOPROXY": "off",
        "GOSUMDB": "off",
        "GOTOOLCHAIN": "local",
        "GOWORK": "off",
    }

    def go(*command, capture=False):
        return subprocess.run([args.go, *command], cwd=tool, env=environment, check=True,
                              capture_output=capture, text=True).stdout

    operating_system, arch, go_root = go("env", "GOOS", "GOARCH", "GOROOT", capture=True).splitlines()
    if (operating_system, arch) not in {("linux", "amd64"), ("windows", "amd64")}:
        parser.error("This pack supports Linux and Windows x64")
    library = "elate_jsx_compiler.dll" if operating_system == "windows" else "libelate_jsx_compiler.so"
    with tempfile.TemporaryDirectory(dir=args.output.parent.resolve(), prefix=".elate-compiler-") as tmp:
        stage = Path(tmp) / "pack"
        renderer = stage / "renderer"
        renderer.mkdir(parents=True)
        for path in sorted(react.glob("*.js")):
            shutil.copyfile(path, renderer / path.name)
        shutil.copytree(react / "components", renderer / "components")
        for name in ("react", "react-reconciler", "scheduler"):
            rel = f"node_modules/{name}"
            extract(checked_archive(args.packages, name, lock[rel]), renderer / rel)
        go("build", "-p=1", "-mod=readonly", "-trimpath", "-buildvcs=false", "-ldflags=-s -w",
           "-buildmode=c-shared", "-o", str(stage / library), ".")
        # cgo's generated host header is not part of the runtime pack.
        (stage / Path(library).with_suffix(".h")).unlink()
        notices = stage / "licenses"
        notices.mkdir()
        shutil.copyfile(Path(go_root) / "LICENSE", notices / "Go.txt")
        for module, name, filename in (("github.com/evanw/esbuild", "esbuild", "LICENSE.md"),
                                           ("golang.org/x/sys", "golang-x-sys", "LICENSE")):
            module_dir = go("list", "-mod=readonly", "-m", "-f", "{{.Dir}}", module, capture=True).strip()
            shutil.copyfile(Path(module_dir) / filename, notices / f"{name}.txt")
        stage.rename(args.output.resolve())


if __name__ == "__main__":
    main()
