import argparse
import subprocess
import sys
from pathlib import Path


def main():
    parser = argparse.ArgumentParser(description="Build Derivia (ninja + MSVC)")
    parser.add_argument("target", nargs="?", default=None,
                         help="Build a single target instead of everything, e.g. Eigen3, DeriviaProduct")
    parser.add_argument("-j", "--jobs", type=int, default=None, help="Parallel build jobs")
    parser.add_argument("--verbose", action="store_true")
    args = parser.parse_args()

    script_dir = Path(__file__).resolve().parent
    project_root = script_dir.parent
    build_dir = project_root / "build"

    if not (build_dir / "build.ninja").exists():
        print(f"No build.ninja in {build_dir}. Run configure_derivia.py first.", file=sys.stderr)
        sys.exit(1)

    vcvars_wrapper = build_dir / "CMakeFiles" / "vcvars64_wrapper.bat"

    cmake_build_cmd = ["cmake", "--build", "."]
    if args.target:
        cmake_build_cmd += ["--target", args.target]
    if args.jobs:
        cmake_build_cmd += ["--parallel", str(args.jobs)]
    if args.verbose:
        cmake_build_cmd += ["--", "-v"]

    cmd = " ".join(cmake_build_cmd)
    if sys.platform == "win32" and vcvars_wrapper.exists():
        cmd = f'call "{vcvars_wrapper}" && {cmd}'

    print("Running build command:")
    print(cmd)
    result = subprocess.run(cmd, shell=True, cwd=str(build_dir))
    if result.returncode != 0:
        sys.exit(result.returncode)


if __name__ == "__main__":
    main()
