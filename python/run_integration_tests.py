#!/usr/bin/env python3
"""Start an isolated ForgeDB server and run the Python client integration tests."""

import os
import shutil
import socket
import subprocess
import sys
import time
from pathlib import Path


HOST = "127.0.0.1"
PORT = 54321


def wait_for_server(process, timeout=15):
    deadline = time.monotonic() + timeout

    while time.monotonic() < deadline:
        if process.poll() is not None:
            raise RuntimeError(
                f"ForgeDB server exited early with status {process.returncode}"
            )

        try:
            with socket.create_connection((HOST, PORT), timeout=0.25):
                return
        except OSError:
            time.sleep(0.1)

    raise TimeoutError("ForgeDB server did not start listening in time")


def main():
    if len(sys.argv) != 4:
        print(
            "Usage: run_integration_tests.py "
            "<server-executable> <python-source-dir> <runtime-dir>",
            file=sys.stderr,
        )
        return 2

    server_executable = Path(sys.argv[1]).resolve()
    python_source_dir = Path(sys.argv[2]).resolve()
    runtime_dir = Path(sys.argv[3]).resolve()
    runtime_dir.mkdir(parents=True, exist_ok=True)

    if not server_executable.is_file():
        print(f"Server executable not found: {server_executable}", file=sys.stderr)
        return 2

    if not (python_source_dir / "test_forgedb_client.py").is_file():
        print("Python integration test file is missing.", file=sys.stderr)
        return 2

    # These files belong only to this dedicated CTest runtime directory.
    for filename in (
        "database_test.db",
        "database_test.db.wal",
        "catalog_test.fdb",
        "catalog_test.fdb.tmp",
    ):
        path = runtime_dir / filename
        if path.is_file():
            path.unlink()

    environment = os.environ.copy()
    existing_python_path = environment.get("PYTHONPATH", "")
    environment["PYTHONPATH"] = (
        str(python_source_dir)
        + (os.pathsep + existing_python_path if existing_python_path else "")
    )

    server = subprocess.Popen(
        [str(server_executable)],
        cwd=runtime_dir,
        stdout=subprocess.DEVNULL,
        stderr=subprocess.PIPE,
        text=True,
    )

    try:
        wait_for_server(server)

        result = subprocess.run(
            [
                sys.executable,
                "-m",
                "unittest",
                "-v",
                "test_forgedb_client",
            ],
            cwd=python_source_dir,
            env=environment,
            timeout=60,
            check=False,
        )
        return result.returncode

    except Exception as error:
        print(f"Python integration test runner failed: {error}", file=sys.stderr)
        if server.poll() is not None and server.stderr is not None:
            stderr = server.stderr.read()
            if stderr:
                print(stderr, file=sys.stderr)
        return 1

    finally:
        if server.poll() is None:
            server.terminate()
            try:
                server.wait(timeout=5)
            except subprocess.TimeoutExpired:
                server.kill()
                server.wait(timeout=5)

        if server.stderr is not None:
            server.stderr.close()


if __name__ == "__main__":
    raise SystemExit(main())
