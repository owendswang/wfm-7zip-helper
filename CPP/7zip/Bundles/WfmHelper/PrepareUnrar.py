#!/usr/bin/env python3
"""Verify a shared download cache and prepare a patched, per-build UnRAR tree."""
import argparse
import fcntl
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import tempfile


URL = "https://www.rarlab.com/rar/unrarsrc-7.2.3.tar.gz"
SHA256 = "3995af0aa32b1505a566da053725551a1f0698dc42b2fdf7ba7d65db0d004e33"


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def verify(path):
    actual = digest(path)
    if actual != SHA256:
        raise RuntimeError("SHA-256 mismatch for {}: expected {}, got {}. "
                           "Remove this cached archive and rerun make."
                           .format(path, SHA256, actual))


def prepare(archive, source, patch, license_file):
    archive.parent.mkdir(parents=True, exist_ok=True)
    # Linux and PS5 submakes share this cache. Publish only a verified download.
    with archive.with_name(archive.name + ".lock").open("a") as lock:
        fcntl.flock(lock, fcntl.LOCK_EX)
        if not archive.exists():
            with tempfile.TemporaryDirectory(prefix="unrar-download-",
                                             dir=archive.parent) as temporary:
                download = Path(temporary) / archive.name
                print("Downloading " + URL, flush=True)
                subprocess.run(["curl", "--fail", "--location", "--retry", "2",
                                "--connect-timeout", "15", "--max-time", "120",
                                "--output", str(download), URL], check=True)
                verify(download)
                download.replace(archive)
        else:
            verify(archive)

        expected = json.dumps({"archive_sha256": SHA256, "patch_sha256": digest(patch),
                               "license_sha256": digest(license_file), "schema": 1},
                              sort_keys=True) + "\n"
        source.parent.mkdir(parents=True, exist_ok=True)
        # Also protect two invocations building the same configuration.
        with source.with_name(source.name + ".lock").open("a") as source_lock:
            fcntl.flock(source_lock, fcntl.LOCK_EX)
            stamp = source / ".wfm-prepared"
            if (stamp.exists() and stamp.read_text() == expected
                    and (source / "dll.hpp").exists()):
                return
            with tempfile.TemporaryDirectory(prefix="unrar-prepare-",
                                             dir=source.parent) as temporary:
                subprocess.run(["tar", "--no-same-owner", "-xzf", str(archive),
                                "-C", temporary], check=True)
                unpacked = Path(temporary) / "unrar"
                if (unpacked / "license.txt").read_bytes() != license_file.read_bytes():
                    raise RuntimeError("UnRAR license differs from UNRAR-LICENSE.txt")
                subprocess.run(["patch", "--batch", "--fuzz=0", "-p1",
                                "-i", str(patch)], cwd=unpacked, check=True)
                (unpacked / ".wfm-prepared").write_text(expected)
                if source.exists():
                    shutil.rmtree(source)
                unpacked.replace(source)
                print("Prepared UnRAR from " + archive.name, flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--archive", required=True, type=Path)
    parser.add_argument("--source", required=True, type=Path)
    parser.add_argument("--patch", required=True, type=Path)
    parser.add_argument("--license", required=True, type=Path)
    args = parser.parse_args()
    try:
        prepare(args.archive.resolve(), args.source.resolve(), args.patch.resolve(),
                args.license.resolve())
    except (OSError, RuntimeError, subprocess.CalledProcessError) as error:
        parser.exit(1, "UnRAR preparation failed: {}\n".format(error))
