"""Compile every bundled C++17 example and compare the output with the lesson."""
import argparse
import json
import os
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", default=os.environ.get("CXX", "c++"),
                        help="Path to GCC, Clang, or MSVC's cl.exe")
    args = parser.parse_args()
    course = Path(__file__).resolve().parents[1] / "resources/courses/cpp17.json"
    lessons = json.loads(course.read_text(encoding="utf-8"))
    if len(lessons) != 12:
        raise SystemExit(f"Expected 12 lessons, got {len(lessons)}")
    msvc = Path(args.compiler).stem.lower() == "cl"
    with TemporaryDirectory() as tmp:
        src = Path(tmp) / "main.cpp"
        exe = Path(tmp) / ("demo.exe" if os.name == "nt" else "demo")
        for lesson in lessons:
            src.write_text(lesson["code"], encoding="utf-8")
            flags = (["/nologo", "/utf-8", "/std:c++17", "/EHsc", str(src), f"/Fe:{exe}"]
                     if msvc else ["-std=c++17", str(src), "-o", str(exe)])
            subprocess.run([args.compiler, *flags], cwd=tmp, check=True, timeout=60)
            actual = subprocess.check_output([str(exe)], cwd=tmp, stdin=subprocess.DEVNULL,
                                             text=True, timeout=5).rstrip("\n")
            if actual != lesson["output"]:
                raise SystemExit(f'{lesson["title"]}: expected {lesson["output"]!r}, got {actual!r}')
            print(f'{lesson["title"]}  OK')


if __name__ == "__main__":
    main()
