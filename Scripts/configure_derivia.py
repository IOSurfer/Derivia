import argparse
import os
import subprocess
import sys
from pathlib import Path


def main():
    default_http_proxy = os.environ.get("HTTP_PROXY") or os.environ.get("http_proxy") or ""
    default_https_proxy = os.environ.get("HTTPS_PROXY") or os.environ.get("https_proxy") or ""

    parser = argparse.ArgumentParser(description="Configure Derivia build")
    parser.add_argument(
        "--http-proxy",
        default=default_http_proxy,
        help="Optional HTTP proxy URL (defaults to HTTP_PROXY/http_proxy from environment)",
    )
    parser.add_argument(
        "--https-proxy",
        default=default_https_proxy,
        help="Optional HTTPS proxy URL (defaults to HTTPS_PROXY/https_proxy from environment)",
    )
    parser.add_argument("--build-type", default="RelWithDebInfo")
    parser.add_argument(
        "--disable-cgal",
        action="store_true",
        help="Skip CGAL and Boost headers",
    )
    parser.add_argument("--disable-ceres", action="store_true", help="Skip Ceres Solver")
    parser.add_argument(
        "--disable-python",
        action="store_true",
        help="Skip Python and pybind11",
    )
    parser.add_argument(
        "--cmake-arg",
        action="append",
        default=[],
        help="Repeatable CMake argument, e.g. --cmake-arg=-DUSE_SYSTEM_GLFW=ON",
    )
    args = parser.parse_args()

    if args.http_proxy:
        os.environ["http_proxy"] = args.http_proxy
    if args.https_proxy:
        os.environ["https_proxy"] = args.https_proxy

    script_dir = Path(__file__).resolve().parent
    project_root = script_dir.parent
    build_dir = project_root / "build"
    build_dir.mkdir(exist_ok=True)

    cmake_cmd = [
        "cmake",
        "-S",
        project_root.as_posix(),
        "-B",
        build_dir.as_posix(),
        "-G",
        "Ninja",
        f"-DCMAKE_BUILD_TYPE={args.build_type}",
        f"-DCUSTOM_HTTP_PROXY={args.http_proxy}",
        f"-DCUSTOM_HTTPS_PROXY={args.https_proxy}",
        "-DCMAKE_TOOLCHAIN_FILE="
        + (project_root / "CMake/Toolchains/Ninja_MSVC.cmake").as_posix(),
        "-DCMAKE_CXX_FLAGS=/MP",
        "-DBUILD_TESTING=OFF",
        "-DCMAKE_EXPORT_COMPILE_COMMANDS=ON",
        f"-DDERIVIA_ENABLE_CGAL={'OFF' if args.disable_cgal else 'ON'}",
        f"-DDERIVIA_ENABLE_CERES={'OFF' if args.disable_ceres else 'ON'}",
        f"-DDERIVIA_ENABLE_PYTHON={'OFF' if args.disable_python else 'ON'}",
    ] + args.cmake_arg

    if sys.platform == "win32":
        vcvars_path = build_dir / "CMakeFiles" / "vcvars64_wrapper.bat"
        if vcvars_path.exists():
            cmake_cmd[0] = f'call "{vcvars_path}" && cmake'

    print("Running CMake command:")
    cmd = " ".join(map(str, cmake_cmd))
    print(cmd)
    result = subprocess.run(cmd, shell=True)
    if result.returncode != 0:
        sys.exit(result.returncode)


if __name__ == "__main__":
    main()
