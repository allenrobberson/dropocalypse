#!/usr/bin/env python3
"""Checks that the audio tuning numbers match on every platform.

The Mac reads them from Sources/DropocalypseCore/AudioTuning.swift, Windows and Linux from
shared/core/audio_tuning.h. Every constant must exist in both with the same value, so a song
makes the same beats and the same bass on every computer. Run in CI; exits 1 on a mismatch.
"""
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parents[1]
CPP = (ROOT / "shared" / "core" / "audio_tuning.h").read_text()
SWIFT = (ROOT / "Sources" / "DropocalypseCore" / "AudioTuning.swift").read_text()

NUM = r"(-?[0-9]*\.?[0-9]+(?:e-?[0-9]+)?)f?"


def strip_comments(text):
    return re.sub(r"//[^\n]*", "", text)


def cpp_values():
    out = {}
    for decl in re.findall(r"constexpr\s+\w+\s+([^;]+);", strip_comments(CPP)):
        for name, value in re.findall(r"k(\w+)\s*=\s*" + NUM, decl):
            out[name[0].lower() + name[1:]] = float(value)
    # Slider ranges are two constants in C++ and one ClosedRange in Swift.
    for base in ("sensitivity", "beatThreshold"):
        lo, hi = out.pop(base + "SliderMin", None), out.pop(base + "SliderMax", None)
        if lo is not None and hi is not None:
            out[base + "Range"] = (lo, hi)
    return out


def swift_values():
    out = {}
    body = strip_comments(SWIFT)
    for decl in re.findall(r"public static let ([^\n]+)", body):
        for name, value in re.findall(r"(\w+)(?:\s*:\s*\w+)?\s*=\s*" + NUM + r"(?![.\d])", decl):
            out[name] = float(value)
        for name, lo, hi in re.findall(r"(\w+)\s*:\s*ClosedRange<\w+>\s*=\s*" + NUM + r"\.\.\." + NUM, decl):
            out[name] = (float(lo), float(hi))
    return out


def main():
    c, s = cpp_values(), swift_values()
    problems = []
    for name in sorted(set(c) | set(s)):
        if name not in c:
            problems.append(f"{name}: in AudioTuning.swift but not in audio_tuning.h")
        elif name not in s:
            problems.append(f"{name}: in audio_tuning.h but not in AudioTuning.swift")
        elif c[name] != s[name]:
            problems.append(f"{name}: audio_tuning.h has {c[name]}, AudioTuning.swift has {s[name]}")
    if len(c) < 20:
        problems.append(f"only {len(c)} constants found in audio_tuning.h; has the file's format changed?")
    if problems:
        print("Audio tuning differs between Mac and Windows/Linux:")
        for p in problems:
            print("  " + p)
        sys.exit(1)
    print(f"audio tuning: {len(c)} values match on every platform")


if __name__ == "__main__":
    main()
