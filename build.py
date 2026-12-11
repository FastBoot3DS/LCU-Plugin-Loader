import os
import shutil
import subprocess
import sys
from pathlib import Path


ROOT = Path(__file__).resolve().parent
OUTPUT_DIR = ROOT / "bin"
SOURCES = (
    ROOT / "src" / "PluginLoader.cpp",
    ROOT / "src" / "PluginManifest.cpp",
    ROOT / "src" / "PluginLogger.cpp",
    ROOT / "src" / "PluginCallbacks.cpp",
    ROOT / "src" / "main.cpp",
)
MINHOOK_SOURCES = (
    ROOT / "deps" / "minhook" / "src" / "buffer.c",
    ROOT / "deps" / "minhook" / "src" / "hook.c",
    ROOT / "deps" / "minhook" / "src" / "trampoline.c",
    ROOT / "deps" / "minhook" / "src" / "hde" / "hde64.c",
)


def run_command(command):
    print("+ " + subprocess.list2cmdline(command))
    result = subprocess.run(
        command,
        cwd=ROOT,
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
    )
    if result.stdout:
        print(result.stdout, end="")
    if result.stderr:
        print(result.stderr, end="", file=sys.stderr)
    if result.returncode != 0:
        raise SystemExit(f"Command failed with exit code {result.returncode}.")


def main():
    missing = [source for source in SOURCES if not source.is_file()]
    if missing:
        paths = "\n".join(f"  - {source.relative_to(ROOT)}" for source in missing)
        raise SystemExit(f"Required source files are missing:\n{paths}")

    missing_minhook = [source for source in MINHOOK_SOURCES if not source.is_file()]
    if missing_minhook:
        paths = "\n".join(
            f"  - {source.relative_to(ROOT)}" for source in missing_minhook
        )
        raise SystemExit(
            "MinHook sources are missing. Initialize the submodule with "
            "'git submodule update --init --recursive'.\n"
            f"Missing files:\n{paths}"
        )

    requested_compiler = os.environ.get("CXX", "g++")
    compiler = shutil.which(requested_compiler)
    if compiler is None:
        raise SystemExit(
            f"Could not find {requested_compiler!r}. Install an x86_64 "
            "MinGW-w64 toolchain or set the CXX environment variable."
        )

    result = subprocess.run(
        [compiler, "-dumpmachine"],
        check=True,
        capture_output=True,
        text=True,
    )
    target = result.stdout.strip().lower()
    if "x86_64" not in target or not (
        "mingw" in target or "windows" in target
    ):
        raise SystemExit(
            f"{compiler} targets {target!r}; an x86_64 Windows "
            "MinGW-w64 compiler is required."
        )

    requested_c_compiler = os.environ.get("CC")
    if requested_c_compiler is None:
        compiler_directory = Path(compiler).resolve().parent
        sibling_c_compiler = compiler_directory / (
            "gcc.exe" if os.name == "nt" else "gcc"
        )
        if sibling_c_compiler.is_file():
            c_compiler = str(sibling_c_compiler)
            requested_c_compiler = str(sibling_c_compiler)
        else:
            c_compiler = shutil.which("gcc")
            requested_c_compiler = "gcc"
    else:
        c_compiler = shutil.which(requested_c_compiler)
    if c_compiler is None:
        raise SystemExit(
            f"Could not find {requested_c_compiler!r}. Install the C compiler "
            "from the same x86_64 MinGW-w64 toolchain or set CC."
        )

    c_result = subprocess.run(
        [c_compiler, "-dumpmachine"],
        check=True,
        capture_output=True,
        text=True,
    )
    c_target = c_result.stdout.strip().lower()
    if "x86_64" not in c_target or not (
        "mingw" in c_target or "windows" in c_target
    ):
        raise SystemExit(
            f"{c_compiler} targets {c_target!r}; an x86_64 Windows "
            "MinGW-w64 C compiler is required."
        )

    OUTPUT_DIR.mkdir(parents=True, exist_ok=True)
    object_dir = OUTPUT_DIR / "minhook-obj"
    object_dir.mkdir(parents=True, exist_ok=True)

    minhook_objects = []
    for source in MINHOOK_SOURCES:
        object_file = object_dir / (source.stem + ".o")
        compile_command = [
            c_compiler,
            "-O2",
            "-masm=intel",
            "-std=c11",
            "-I",
            str(ROOT / "deps" / "minhook" / "include"),
            "-I",
            str(ROOT / "deps" / "minhook" / "src"),
            "-c",
            str(source),
            "-o",
            str(object_file),
        ]
        run_command(compile_command)
        minhook_objects.append(object_file)

    output = OUTPUT_DIR / "dinput8.dll"
    command = [
        compiler,
        "-shared",
        "-O2",
        "-std=c++17",
        "-static",
        "-static-libgcc",
        "-static-libstdc++",
        "-I",
        str(ROOT / "include"),
        "-I",
        str(ROOT / "deps" / "minhook" / "include"),
        *(str(source) for source in SOURCES),
        *(str(object_file) for object_file in minhook_objects),
        "-o",
        str(output),
    ]
    run_command(command)
    print(f"Built {output.relative_to(ROOT)}")


if __name__ == "__main__":
    main()
