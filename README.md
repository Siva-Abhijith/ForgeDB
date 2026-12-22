# ForgeDB

ForgeDB is an educational relational database engine written in C++17. It is
built to explore the internal pieces of a database: page-based storage,
buffer management, write-ahead logging, transactions, recovery, indexing,
SQL execution, and a TCP client/server interface.

> ForgeDB is a learning project, not a production database. Review the
> limitations below before using it for important data.

## Features

- Persistent page-based storage.
- Buffer pool for caching database pages.
- Write-ahead log (WAL) and restart recovery.
- Transaction commit and rollback.
- Slotted-page record storage and typed values.
- Persistent B+ tree indexing.
- Catalog and table metadata.
- SQL lexer, parser, and executor.
- TCP server and Python client.
- C++ unit/integration tests and Python client integration tests.

## Requirements

- CMake 3.20 or newer.
- A C++17 compiler (GCC or Clang).
- Python 3 for Python client integration tests.

## Build

From the repository root:

```bash
cmake -S . -B build
cmake --build build -j2
```

## Run tests

```bash
ctest --test-dir build --output-on-failure
```

When Python 3 is found during CMake configuration, CTest also registers a
Python integration test. The test runner starts an isolated ForgeDB server,
runs the Python client tests, and stops the server automatically.

## Run the interactive CLI

```bash
./build/forgedb_cli
```

Enter SQL statements at the `forgedb>` prompt. Type `EXIT;` to quit.

## Run the TCP server

```bash
./build/forgedb_server
```

The server listens on port `54321` on the loopback interface. The Python client
is in `python/forgedb_client.py`.

Example Python usage:

```python
from forgedb_client import ForgeDBClient

with ForgeDBClient() as client:
    print(client.execute("SELECT * FROM cache;"))
```

Run the example from the repository root with:

```bash
PYTHONPATH=python python3 python/example.py
```

## Project layout

```text
src/
  execution/     SQL statement execution
  index/         B+ tree and index page structures
  server/        TCP server implementation
  sql/           Lexer, tokens, and parser
  storage/       Disk, pages, buffer pool, catalog, WAL, recovery
  transaction/   Transaction and transaction manager
  main.cpp       Interactive SQL CLI entry point
  server_main.cpp TCP server entry point
python/          Python client, examples, and integration tests
tests/           C++ test programs
docs/            Architecture notes
```

## Architecture

See [docs/architecture.md](docs/architecture.md) for a high-level description
of the storage, transaction, recovery, indexing, SQL, and networking layers.

## Current limitations

ForgeDB is intentionally smaller than a production relational database. In
particular:

- It does not provide distributed storage or replication.
- It does not implement full SQL compatibility.
- It does not provide full MVCC or advanced transaction isolation.
- The TCP server is not designed for production-grade concurrent workloads.
- Batch requests execute statements sequentially; they are not automatically
  one all-or-nothing transaction.
- Authentication, authorization, encryption, and production hardening are
  outside the current project scope.
- Query planning and optimization are intentionally limited.

The test suite covers the implemented paths, but passing tests do not prove
correctness for every workload or crash timing.

## Learning goals

ForgeDB is intended to make database internals easier to inspect and
experiment with. The implementation favors explicit components and readable
code over production-scale performance or feature breadth.

## License

ForgeDB is intended for educational and research purposes.

The source code is licensed under the MIT License. See the
[LICENSE](LICENSE) file for details.