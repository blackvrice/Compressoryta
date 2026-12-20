#!/usr/bin/env python3
"""CLI 동작 시험 + 외부 구현과의 표준 형식 상호운용 시험.

외부 구현 (서로 다른 코드베이스):
  - Python zlib 모듈 (CPython 이 링크한 zlib / zlib-ng)  : raw deflate · zlib · gzip
  - Python gzip 모듈                                      : gzip (여러 member 포함)
  - Python compression.zstd (3.14+, 시스템 libzstd)       : zstd
  - GNU gzip 실행 파일 (PATH 에 있으면)                   : gzip
  - zstd / lz4 실행 파일 (PATH 에 있으면)                 : zstd · LZ4 Frame
없는 구현은 SKIPPED 로 기록한다. 하나라도 실패하면 종료 코드 1.

사용: cli_interop.py --cli <compressoryta-cli> --work <임시 폴더>
"""
import argparse
import gzip
import os
import random
import shutil
import subprocess
import sys
import zlib

results = []  # (name, status, detail)


def record(name, status, detail=""):
    results.append((name, status, detail))
    print(f"[{status:7}] {name}" + (f" - {detail}" if detail else ""), flush=True)


def run(cmd, expect_ok=True):
    p = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    if expect_ok and p.returncode != 0:
        raise RuntimeError(f"{cmd!r} failed ({p.returncode}): {p.stderr.decode(errors='replace')}")
    return p


def make_data():
    rnd = random.Random(42)
    words = [b"compression", b"stream", b"frame", b"packet", b"asset", b"zstd", b"gzip", b"lz4", b"buffer"]
    text = b" ".join(rnd.choice(words) for _ in range(400000))[:2_500_000]
    return {
        "empty": b"",
        "one": b"x",
        "text": text,
        "random": rnd.randbytes(300_000),
        "zeros": bytes(3_000_000),
    }


def check(name, fn):
    try:
        fn()
        record(name, "PASS")
    except SkipTest as e:
        record(name, "SKIPPED", str(e))
    except Exception as e:  # noqa: BLE001
        record(name, "FAIL", str(e))


class SkipTest(Exception):
    pass


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--cli", required=True)
    ap.add_argument("--work", required=True)
    for tool in ("gzip", "zstd", "lz4"):
        ap.add_argument(f"--{tool}", default=None, help=f"path to the {tool} executable (default: PATH)")
    args = ap.parse_args()
    tools = {t: (getattr(args, t) or shutil.which(t)) for t in ("gzip", "zstd", "lz4")}
    cli = args.cli
    work = args.work
    shutil.rmtree(work, ignore_errors=True)
    os.makedirs(work)

    codecs_out = run([cli, "list-codecs"]).stdout.decode()
    have = {line.split()[0] for line in codecs_out.splitlines()[1:] if line.strip()}
    data = make_data()

    def path(name):
        return os.path.join(work, name)

    def write(name, b):
        with open(path(name), "wb") as f:
            f.write(b)
        return path(name)

    def read(name):
        with open(path(name), "rb") as f:
            return f.read()

    for key, value in data.items():
        write(f"{key}.bin", value)

    # ---- CLI 자체 동작 ----
    def cli_roundtrip_all():
        for codec in sorted(have - {"lz4-block"}):
            for key, value in data.items():
                run([cli, "compress", path(f"{key}.bin"), path(f"{key}.{codec}.c"), "--codec", codec, "-q"])
                run([cli, "decompress", path(f"{key}.{codec}.c"), path(f"{key}.{codec}.d"), "--codec", codec, "-q"])
                if read(f"{key}.{codec}.d") != value:
                    raise AssertionError(f"{codec}/{key} mismatch")

    def cli_overwrite_protection():
        codec = "zstd" if "zstd" in have else "store"
        out = write("existing.out", b"keep me")
        p = run([cli, "compress", path("text.bin"), out, "--codec", codec, "-q"], expect_ok=False)
        if p.returncode == 0 or read("existing.out") != b"keep me":
            raise AssertionError("existing output was overwritten without --force")
        run([cli, "compress", path("text.bin"), out, "--codec", codec, "-q", "--force"])
        if read("existing.out") == b"keep me":
            raise AssertionError("--force did not overwrite")

    def cli_usage_errors():
        for cmd in (["compress"], ["bogus-command"], ["compress", "a", "b", "--codec", "nope"],
                    ["compress", "a", "b", "--level", "x"]):
            p = run([cli] + cmd, expect_ok=False)
            if p.returncode != 2:
                raise AssertionError(f"{cmd} returned {p.returncode}, expected 2")
        p = run([cli, "compress", path("missing.bin"), path("m.out")], expect_ok=False)
        if p.returncode != 1:
            raise AssertionError("missing input should exit 1")

    def cli_autodetect_info_checksum():
        if "gzip" not in have:
            raise SkipTest("gzip codec not built")
        run([cli, "compress", path("text.bin"), path("auto.gz"), "-q"])  # 확장자 → gzip
        if read("auto.gz")[:2] != b"\x1f\x8b":
            raise AssertionError("extension .gz did not select gzip")
        run([cli, "decompress", path("auto.gz"), path("auto.d"), "-q"])  # 매직으로 감지
        if read("auto.d") != data["text"]:
            raise AssertionError("autodetect roundtrip mismatch")
        info = run([cli, "info", path("auto.gz")]).stdout.decode()
        if "gzip" not in info or "verify:          OK" not in info or str(len(data["text"])) not in info:
            raise AssertionError("info output unexpected:\n" + info)
        crc = run([cli, "checksum", path("text.bin"), "--type", "crc32"]).stdout.decode().split()[0]
        if int(crc, 16) != zlib.crc32(data["text"]):
            raise AssertionError("crc32 mismatch with python zlib")
        adler = run([cli, "checksum", path("text.bin"), "--type", "adler32"]).stdout.decode().split()[0]
        if int(adler, 16) != zlib.adler32(data["text"]):
            raise AssertionError("adler32 mismatch with python zlib")

    def cli_corrupted_input_leaves_no_output():
        codec = "zstd" if "zstd" in have else ("gzip" if "gzip" in have else None)
        if codec is None:
            raise SkipTest("no checksummed codec built")
        run([cli, "compress", path("text.bin"), path("good.c"), "--codec", codec, "--checksum" if codec == "zstd"
             else "-q", "-q"])
        blob = bytearray(read("good.c"))
        blob = blob[: len(blob) // 2]
        write("bad.c", bytes(blob))
        p = run([cli, "decompress", path("bad.c"), path("bad.d"), "--codec", codec, "-q"], expect_ok=False)
        if p.returncode != 1 or os.path.exists(path("bad.d")):
            raise AssertionError("truncated input produced output or success")
        leftovers = [n for n in os.listdir(work) if ".cmpr-tmp-" in n]
        if leftovers:
            raise AssertionError(f"temporary files left: {leftovers}")

    def cli_max_output():
        codec = "zstd" if "zstd" in have else "store"
        run([cli, "compress", path("zeros.bin"), path("zeros.c"), "--codec", codec, "-q", "--force"])
        p = run([cli, "decompress", path("zeros.c"), path("zeros.lim"), "--codec", codec, "--max-output", "1M"],
                expect_ok=False)
        if p.returncode != 1 or "LimitExceeded" not in p.stderr.decode():
            raise AssertionError("--max-output did not stop decompression")

    def cli_benchmark():
        out = run([cli, "benchmark", path("text.bin"), "--iterations", "1", "--json"]).stdout.decode()
        if '"ratio"' not in out:
            raise AssertionError("benchmark json missing")

    check("cli: round trip every codec", cli_roundtrip_all)
    check("cli: overwrite requires --force", cli_overwrite_protection)
    check("cli: usage errors exit 2", cli_usage_errors)
    check("cli: autodetect, info, checksum", cli_autodetect_info_checksum)
    check("cli: truncated input leaves no output", cli_corrupted_input_leaves_no_output)
    check("cli: --max-output limit", cli_max_output)
    check("cli: benchmark", cli_benchmark)

    # ---- Python zlib / gzip ----
    def py_deflate_family():
        pairs = [("deflate", -15), ("zlib", 15), ("gzip", 31)]
        if not any(c in have for c, _ in pairs):
            raise SkipTest("deflate codecs not built")
        for codec, wbits in pairs:
            if codec not in have:
                continue
            for key, value in data.items():
                run([cli, "compress", path(f"{key}.bin"), path(f"{key}.py.{codec}"), "--codec", codec, "-q"])
                d = zlib.decompressobj(wbits)
                if d.decompress(read(f"{key}.py.{codec}")) + d.flush() != value or not d.eof:
                    raise AssertionError(f"python zlib could not read {codec}/{key}")
                co = zlib.compressobj(9, zlib.DEFLATED, wbits)
                write(f"{key}.pyout.{codec}", co.compress(value) + co.flush())
                run([cli, "decompress", path(f"{key}.pyout.{codec}"), path(f"{key}.pyout.{codec}.d"), "--codec",
                     codec, "-q"])
                if read(f"{key}.pyout.{codec}.d") != value:
                    raise AssertionError(f"compressoryta could not read python {codec}/{key}")

    def py_gzip_multimember():
        if "gzip" not in have:
            raise SkipTest("gzip codec not built")
        a, b = data["text"][:100000], data["random"][:50000]
        write("multi.gz", gzip.compress(a, mtime=0) + gzip.compress(b, compresslevel=1, mtime=0))
        run([cli, "decompress", path("multi.gz"), path("multi.d"), "-q"])
        if read("multi.d") != a + b:
            raise AssertionError("multi-member gzip mismatch")
        with gzip.open(path("auto.gz") if os.path.exists(path("auto.gz")) else path("multi.gz")) as f:
            f.read()

    check(f"external: python zlib ({zlib.ZLIB_RUNTIME_VERSION}) raw/zlib/gzip both directions", py_deflate_family)
    check("external: python gzip multi-member", py_gzip_multimember)

    # ---- Python compression.zstd ----
    def py_zstd():
        if "zstd" not in have:
            raise SkipTest("zstd codec not built")
        try:
            from compression import zstd as pyzstd  # Python 3.14+
        except ImportError:
            raise SkipTest("python compression.zstd not available (needs Python 3.14+)")
        for key, value in data.items():
            run([cli, "compress", path(f"{key}.bin"), path(f"{key}.py.zst"), "--codec", "zstd", "--checksum", "-q"])
            if pyzstd.decompress(read(f"{key}.py.zst")) != value:
                raise AssertionError(f"python zstd could not read {key}")
            write(f"{key}.pyout.zst", pyzstd.compress(value, options={pyzstd.CompressionParameter.compression_level: 5, pyzstd.CompressionParameter.checksum_flag: 1}))
            run([cli, "decompress", path(f"{key}.pyout.zst"), path(f"{key}.pyout.zst.d"), "-q"])
            if read(f"{key}.pyout.zst.d") != value:
                raise AssertionError(f"compressoryta could not read python zstd {key}")
        # 이어 붙인 프레임
        write("cat.zst", pyzstd.compress(b"hello ") + pyzstd.compress(b"world"))
        run([cli, "decompress", path("cat.zst"), path("cat.d"), "-q"])
        if read("cat.d") != b"hello world":
            raise AssertionError("concatenated zstd frames mismatch")

    try:
        from compression import zstd as _z  # noqa: F401
        zver = _z.zstd_version_info if hasattr(_z, "zstd_version_info") else "?"
    except ImportError:
        zver = "n/a"
    check(f"external: python compression.zstd (libzstd {zver}) both directions", py_zstd)

    # ---- 외부 실행 파일 ----
    def tool_test(tool, codec, compress_args, decompress_args, ext):
        exe = tools[tool]
        if not exe:
            raise SkipTest(f"'{tool}' not found")
        if codec not in have:
            raise SkipTest(f"{codec} codec not built")
        for key, value in data.items():
            src = path(f"{key}.{tool}.c{ext}")
            run([cli, "compress", path(f"{key}.bin"), src, "--codec", codec, "-q"])
            p = subprocess.run([exe] + decompress_args + [src], stdout=subprocess.PIPE, stderr=subprocess.PIPE)
            if p.returncode != 0 or p.stdout != value:
                raise AssertionError(f"{tool} could not decompress compressoryta {codec}/{key}: {p.stderr!r}")
            p = subprocess.run([exe] + compress_args + [path(f"{key}.bin")], stdout=subprocess.PIPE,
                               stderr=subprocess.PIPE)
            if p.returncode != 0:
                raise AssertionError(f"{tool} compress failed: {p.stderr!r}")
            write(f"{key}.{tool}.t{ext}", p.stdout)
            run([cli, "decompress", path(f"{key}.{tool}.t{ext}"), path(f"{key}.{tool}.t.d"), "--codec", codec, "-q"])
            if read(f"{key}.{tool}.t.d") != value:
                raise AssertionError(f"compressoryta could not read {tool} output for {key}")

    def tool_version(tool):
        exe = tools[tool]
        if not exe:
            return "not found"
        p = subprocess.run([exe, "--version"], stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        return (p.stdout.decode(errors="replace").splitlines() or ["?"])[0].strip()

    check(f"external: gzip tool ({tool_version('gzip')})",
          lambda: tool_test("gzip", "gzip", ["-c", "-9"], ["-d", "-c"], ".gz"))
    check(f"external: zstd tool ({tool_version('zstd')})",
          lambda: tool_test("zstd", "zstd", ["-c", "-q", "-7"], ["-d", "-c", "-q"], ".zst"))
    check(f"external: lz4 tool ({tool_version('lz4')})",
          lambda: tool_test("lz4", "lz4", ["-c", "-q", "-9"], ["-d", "-c", "-q"], ".lz4"))

    passed = sum(1 for r in results if r[1] == "PASS")
    failed = sum(1 for r in results if r[1] == "FAIL")
    skipped = sum(1 for r in results if r[1] == "SKIPPED")
    print(f"\nsummary: {passed} passed, {failed} failed, {skipped} skipped")
    shutil.rmtree(work, ignore_errors=True)
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
