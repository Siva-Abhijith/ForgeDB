# ForgeDB Architecture

This document describes the main components and how requests move through
ForgeDB. It is a high-level guide; the source code remains the authoritative
description of implementation details.

## 1. Main components

### Disk and page storage

`DiskManager` reads and writes fixed-size pages in the database file.
`Database` coordinates the disk manager, WAL, recovery manager, buffer pool,
transaction manager, and catalog.

### Buffer pool

`BufferPoolManager` caches pages in memory. It fetches pages from disk, tracks
dirty frames, and writes dirty pages back. When WAL is enabled, it enforces
write-ahead ordering by flushing the log through a page's LSN before writing
that page to the database file.

### Write-ahead log

`WalManager` appends transaction and page-update records. A page update records
the before-image and after-image, allowing recovery to redo committed updates
and undo incomplete transactions.

### Transactions and recovery

`TransactionManager` starts transactions, records page changes, and writes
commit or abort records. `RecoveryManager` scans the WAL during database
startup, redoes logged page updates, and undoes updates belonging to
transactions that did not commit.

### Tables and records

The storage layer contains page and record structures, slotted-page
management, typed values, schemas, and table abstractions. `Catalog` persists
table metadata, including page ownership and index metadata.

### B+ tree index

The index layer stores persistent B+ tree pages and metadata. The B+ tree
supports lookup and mutation operations. Indexed table operations coordinate
record storage and index maintenance through the transaction layer.

### SQL execution

The SQL layer tokenizes SQL text and parses it into statements.
`Executor` dispatches parsed statements to database/table operations.

### TCP and Python client

`TcpServer` accepts requests and passes SQL statements to the executor.
`python/forgedb_client.py` provides a Python socket client for single SQL and
batch requests.

## 2. Startup and recovery

At database startup, the database file and WAL are opened. Recovery runs
before the buffer pool is made available for normal operations. Recovery
replays logged page changes and undoes incomplete transactions, then normal
database operations can proceed.

## 3. Write path

A typical transactional page update follows this sequence:

1. The transaction manager obtains the target page.
2. It constructs before-image and after-image data.
3. It appends an update record to the WAL.
4. It applies the after-image to the cached page and records the page LSN.
5. Commit appends and flushes the commit record.
6. When a dirty page is written to disk, the WAL is flushed through that
   page's LSN first.

This is the write-ahead logging rule: the log record must be durable before
the corresponding dirty data page is written.

## 4. Recovery

Recovery performs redo and undo based on the WAL. Redo reapplies logged page
updates. Undo restores before-images for incomplete transactions and writes
compensation log records so the undo work itself is recoverable.

## 5. Build and tests

CMake builds the interactive CLI, TCP server, C++ test executables, and
benchmarks. When Python 3 is available, CTest also runs the Python client
integration suite using an isolated server process and runtime directory.

Run all registered tests with:

```bash
ctest --test-dir build --output-on-failure
```

## 6. Scope and limitations

ForgeDB is an educational single-node database. It does not aim to provide
distributed replication, full SQL compatibility, full MVCC, sophisticated
cost-based query optimization, production authentication, or production
concurrency/performance guarantees.

Batch protocol requests execute statements sequentially and should not be
assumed to be one atomic transaction. Consult tests and source code before
assuming stronger guarantees than the implementation provides.
