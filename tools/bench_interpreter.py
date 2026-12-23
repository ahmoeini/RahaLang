#!/usr/bin/env python3
"""Deterministic interpreter benchmark harness for Raha stage 12.

Generates small Raha programs for 1M print, 1M arithmetic, goto, and while
workloads, runs them with --no-cache, and reports median/min CPU times.
Runs alternate between the candidate and baseline executables to reduce the
effect of machine load and CPU frequency changes.

On Windows, process CPU time is read with GetProcessTimes; on other platforms
it uses resource.getrusage(RUSAGE_CHILDREN) where available, and otherwise
falls back to wall-clock time.
"""

import argparse
import os
import statistics
import subprocess
import sys
import tempfile
import time

try:
    import resource
except ImportError:  # pragma: no cover - Windows
    resource = None

if os.name == "nt":
    import ctypes
    from ctypes import wintypes

    class _FileTime(ctypes.Structure):
        _fields_ = [("low", wintypes.DWORD), ("high", wintypes.DWORD)]

    _kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)
    _kernel32.GetProcessTimes.argtypes = [
        wintypes.HANDLE,
        ctypes.POINTER(_FileTime),
        ctypes.POINTER(_FileTime),
        ctypes.POINTER(_FileTime),
        ctypes.POINTER(_FileTime),
    ]
    _kernel32.GetProcessTimes.restype = wintypes.BOOL

    def _filetime_value(value):
        return (value.high << 32) | value.low

    def _process_cpu_seconds(process_handle):
        creation = _FileTime()
        exit_time = _FileTime()
        kernel = _FileTime()
        user = _FileTime()
        if not _kernel32.GetProcessTimes(
            process_handle,
            ctypes.byref(creation),
            ctypes.byref(exit_time),
            ctypes.byref(kernel),
            ctypes.byref(user),
        ):
            raise ctypes.WinError(ctypes.get_last_error())
        return (_filetime_value(kernel) + _filetime_value(user)) / 10_000_000.0


def print_source(n):
    return (
        "i = 0\n"
        f"while i < {n} {{\n"
        "    print(i)\n"
        "    i = i + 1\n"
        "}\n"
    )


def arithmetic_source(n):
    return (
        "i = 0\n"
        "total = 0\n"
        f"while i < {n} {{\n"
        "    total = total + i * 2\n"
        "    i = i + 1\n"
        "}\n"
    )


def goto_source(n):
    return (
        "function run() {\n"
        "    i = 0\n"
        "label start:\n"
        f"    if i >= {n} {{\n"
        "        return i\n"
        "    }\n"
        "    i = i + 1\n"
        "    goto start\n"
        "}\n"
        "r = run()\n"
    )


def while_source(n):
    return (
        "function run() {\n"
        "    i = 0\n"
        f"    while i < {n} {{\n"
        "        i = i + 1\n"
        "    }\n"
        "    return i\n"
        "}\n"
        "r = run()\n"
    )


CASES = {
    "print": print_source,
    "arithmetic": arithmetic_source,
    "goto": goto_source,
    "while": while_source,
}


def run_process(exe, path, timeout):
    """Run one program and return (cpu_ms, wall_ms, returncode, stderr)."""
    stderr_path = path + ".stderr"
    with open(stderr_path, "wb") as stderr_file:
        if os.name == "nt":
            start = time.perf_counter()
            proc = subprocess.Popen(
                [exe, path, "--no-cache"],
                stdout=subprocess.DEVNULL,
                stderr=stderr_file,
            )
            try:
                proc.wait(timeout=timeout)
            except subprocess.TimeoutExpired:
                proc.kill()
                proc.wait()
                raise
            wall_seconds = time.perf_counter() - start
            cpu_seconds = _process_cpu_seconds(proc._handle)
            returncode = proc.returncode
        else:
            before = (
                resource.getrusage(resource.RUSAGE_CHILDREN)
                if resource is not None
                else None
            )
            start = time.perf_counter()
            completed = subprocess.run(
                [exe, path, "--no-cache"],
                stdout=subprocess.DEVNULL,
                stderr=stderr_file,
                timeout=timeout,
                check=False,
            )
            wall_seconds = time.perf_counter() - start
            returncode = completed.returncode
            if before is not None:
                after = resource.getrusage(resource.RUSAGE_CHILDREN)
                cpu_seconds = (
                    after.ru_utime
                    + after.ru_stime
                    - before.ru_utime
                    - before.ru_stime
                )
            else:
                cpu_seconds = wall_seconds
    with open(stderr_path, "rb") as stderr_file:
        stderr = stderr_file.read()
    os.remove(stderr_path)
    return cpu_seconds * 1000.0, wall_seconds * 1000.0, returncode, stderr


def run_timed(exe, path, timeout):
    cpu_ms, wall_ms, returncode, stderr = run_process(exe, path, timeout)
    if returncode != 0:
        error = stderr.decode("utf-8", errors="replace").strip()
        raise RuntimeError(
            f"{os.path.basename(exe)} failed for {os.path.basename(path)} "
            f"with exit code {returncode}: {error}"
        )
    return cpu_ms, wall_ms


def run_capture(exe, path, timeout):
    proc = subprocess.run(
        [exe, path, "--no-cache"],
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        timeout=timeout,
        check=False,
    )
    if proc.returncode != 0:
        error = proc.stderr.decode("utf-8", errors="replace").strip()
        raise RuntimeError(
            f"{os.path.basename(exe)} failed for {os.path.basename(path)} "
            f"with exit code {proc.returncode}: {error}"
        )
    text = proc.stdout.decode("utf-8", errors="replace")
    return text.replace("\r\n", "\n")


def verify(exe, workdir):
    n = 120
    checks = [
        (
            "print.rh",
            print_source(n),
            "".join(f"{i}\n" for i in range(n)),
        ),
        (
            "arithmetic.rh",
            arithmetic_source(n) + "print(total, i)\n",
            f"{n * (n - 1)} {n}\n",
        ),
        (
            "goto.rh",
            goto_source(n) + "print(r)\n",
            f"{n}\n",
        ),
        (
            "while.rh",
            while_source(n) + "print(r)\n",
            f"{n}\n",
        ),
    ]
    for filename, source, expected in checks:
        path = os.path.join(workdir, filename)
        with open(path, "w", encoding="ascii", newline="\n") as handle:
            handle.write(source)
        actual = run_capture(exe, path, 30)
        if actual != expected:
            raise RuntimeError(
                f"verification failed for {filename}: expected {expected!r}, "
                f"got {actual!r}"
            )


def make_workloads(workdir, iterations):
    paths = {}
    for name, generator in CASES.items():
        path = os.path.join(workdir, f"{name}_bench.rh")
        with open(path, "w", encoding="ascii", newline="\n") as handle:
            handle.write(generator(iterations))
        paths[name] = path
    return paths


def measure(candidate_exe, baseline_exe, workdir, iterations, repeats, warmup,
            timeout):
    paths = make_workloads(workdir, iterations)
    labels = [("new", candidate_exe)]
    if baseline_exe:
        labels.append(("base", baseline_exe))
    results = {label: {name: [] for name in CASES} for label, _ in labels}
    walls = {label: {name: [] for name in CASES} for label, _ in labels}

    for name in CASES:
        for _ in range(warmup):
            for _, exe in labels:
                run_timed(exe, paths[name], timeout)

    for repeat in range(repeats):
        order = list(labels)
        if repeat % 2 == 1:
            order.reverse()
        for name in CASES:
            for label, exe in order:
                cpu_ms, wall_ms = run_timed(exe, paths[name], timeout)
                results[label][name].append(cpu_ms)
                walls[label][name].append(wall_ms)

    output = {}
    for label in results:
        output[label] = {}
        for name in CASES:
            times = results[label][name]
            output[label][name] = {
                "median": statistics.median(times),
                "min": min(times),
                "runs": times,
                "median_wall": statistics.median(walls[label][name]),
            }
    return output


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--exe", required=True, help="path to the raha executable")
    parser.add_argument("--baseline-exe", help="optional older raha executable")
    parser.add_argument("--iterations", type=int, default=1_000_000)
    parser.add_argument("--repeats", type=int, default=3)
    parser.add_argument("--warmup", type=int, default=1)
    parser.add_argument("--timeout", type=float, default=300.0)
    parser.add_argument("--no-verify", action="store_true")
    parser.add_argument("--show-runs", action="store_true")
    args = parser.parse_args()
    if args.iterations <= 0:
        parser.error("--iterations must be positive")
    if args.repeats <= 0:
        parser.error("--repeats must be positive")
    if args.warmup < 0:
        parser.error("--warmup must be non-negative")

    candidate_exe = os.path.abspath(args.exe)
    baseline_exe = os.path.abspath(args.baseline_exe) if args.baseline_exe else None

    with tempfile.TemporaryDirectory(prefix="raha_bench_") as workdir:
        if not args.no_verify:
            verify(candidate_exe, workdir)
            if baseline_exe:
                verify(baseline_exe, workdir)
        measured = measure(
            candidate_exe,
            baseline_exe,
            workdir,
            args.iterations,
            args.repeats,
            args.warmup,
            args.timeout,
        )

    candidate = measured["new"]
    baseline = measured.get("base")
    if baseline is None:
        print(f"{'case':<12} {'median CPU ms':>14} {'min CPU ms':>12} "
              f"{'median wall ms':>16}")
        for name in CASES:
            print(
                f"{name:<12} {candidate[name]['median']:14.1f} "
                f"{candidate[name]['min']:12.1f} "
                f"{candidate[name]['median_wall']:16.1f}"
            )
    else:
        print(
            f"{'case':<12} {'baseline ms':>12} {'new ms':>10} "
            f"{'speedup':>8} {'base min':>10} {'new min':>10}"
        )
        for name in CASES:
            base_median = baseline[name]["median"]
            new_median = candidate[name]["median"]
            speedup = base_median / new_median if new_median > 0 else 0.0
            print(
                f"{name:<12} {base_median:12.1f} {new_median:10.1f} "
                f"{speedup:7.2f}x {baseline[name]['min']:10.1f} "
                f"{candidate[name]['min']:10.1f}"
            )
    if args.show_runs:
        for label in ("base", "new"):
            if label not in measured:
                continue
            for name in CASES:
                runs = ", ".join(f"{value:.1f}" for value in measured[label][name]["runs"])
                print(f"{label} {name}: {runs}")
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except Exception as exc:  # noqa: BLE001 - CLI error reporting
        print(f"Error: {exc}", file=sys.stderr)
        sys.exit(1)
