
import sqlite3
import time
import random
from pathlib import Path

from forgedb_client import ForgeDBClient


# Benchmark configuration.
RECORD_COUNT = 1000
LOOKUP_COUNT = 200

# Generate a unique table name and 64-bit primary-key range.
RUN_ID = time.time_ns()
TABLE_NAME = f"bench_{RUN_ID}"
BASE_KEY = RUN_ID

SQLITE_FILE = Path(__file__).resolve().parent.parent / "benchmark.sqlite3"


def benchmark_forgedb():
    """Measure ForgeDB insertion and indexed lookup performance."""

    client = ForgeDBClient()
    client.connect()

    try:
        # Create a fresh table for this benchmark run.
        client.execute(
            f"CREATE TABLE {TABLE_NAME} "
            "(id INT64 PRIMARY KEY, query TEXT, answer TEXT);"
        )

        # Measure individual insertions.
        start = time.perf_counter()

        for i in range(RECORD_COUNT):
            key = BASE_KEY + i

            response = client.execute(
                f"INSERT INTO {TABLE_NAME} VALUES "
                f"({key}, 'query-{i}', 'answer-{i}');"
            )

            if "Record inserted successfully" not in response:
                raise RuntimeError(f"ForgeDB insertion failed: {response}")

        insert_time = time.perf_counter() - start

        # Select the same lookup keys used by SQLite.
        random.seed(42)
        lookup_indices = random.sample(
            range(RECORD_COUNT),
            LOOKUP_COUNT
        )

        start = time.perf_counter()

        for i in lookup_indices:
            key = BASE_KEY + i

            response = client.execute(
                f"SELECT * FROM {TABLE_NAME} WHERE id = {key};"
            )

            if (
                "Record found:" not in response
                or f"answer-{i}" not in response
            ):
                raise RuntimeError(
                    f"ForgeDB lookup verification failed for key {key}"
                )

        lookup_time = time.perf_counter() - start

        return insert_time, lookup_time, lookup_indices

    finally:
        client.close()


def benchmark_sqlite(lookup_indices):
    """Measure SQLite insertion and indexed lookup performance."""

    connection = sqlite3.connect(
        SQLITE_FILE,
        isolation_level=None
    )

    try:
        # Request synchronous disk writes for SQLite.
        connection.execute("PRAGMA synchronous = FULL")
        connection.execute("PRAGMA journal_mode = DELETE")

        connection.execute(
            f"CREATE TABLE {TABLE_NAME} "
            "(id INTEGER PRIMARY KEY, query TEXT, answer TEXT)"
        )

        # Measure individual autocommitted insertions.
        start = time.perf_counter()

        for i in range(RECORD_COUNT):
            key = BASE_KEY + i

            connection.execute(
                f"INSERT INTO {TABLE_NAME} VALUES (?, ?, ?)",
                (key, f"query-{i}", f"answer-{i}")
            )

        insert_time = time.perf_counter() - start

        # Measure primary-key lookups.
        start = time.perf_counter()

        for i in lookup_indices:
            key = BASE_KEY + i

            result = connection.execute(
                f"SELECT * FROM {TABLE_NAME} WHERE id = ?",
                (key,)
            ).fetchone()

            if result is None or result[2] != f"answer-{i}":
                raise RuntimeError(
                    f"SQLite lookup verification failed for key {key}"
                )

        lookup_time = time.perf_counter() - start

        return insert_time, lookup_time

    finally:
        connection.close()


def print_results(name, insert_time, lookup_time):
    """Display benchmark timings and average lookup latency."""

    print(f"\n{name}")
    print("-" * 35)
    print(f"Insertion time: {insert_time:.4f} seconds")
    print(f"Lookup time:    {lookup_time:.4f} seconds")
    print(
        f"Average lookup: "
        f"{lookup_time / LOOKUP_COUNT * 1000:.4f} ms"
    )


def main():
    print("ForgeDB vs SQLite Benchmark")
    print("=" * 35)
    print(f"Records: {RECORD_COUNT}")
    print(f"Lookups: {LOOKUP_COUNT}")
    print("Both databases use synchronous writes.")
    print("Running ForgeDB benchmark...")

    forgedb_insert, forgedb_lookup, indices = benchmark_forgedb()

    print("Running SQLite benchmark...")

    sqlite_insert, sqlite_lookup = benchmark_sqlite(indices)

    print("\nAll lookup results verified.")

    print_results(
        "ForgeDB",
        forgedb_insert,
        forgedb_lookup
    )

    print_results(
        "SQLite",
        sqlite_insert,
        sqlite_lookup
    )

    print("\nPerformance ratios")

    if sqlite_insert > 0:
        print(
            f"SQLite / ForgeDB insertion: "
            f"{forgedb_insert / sqlite_insert:.2f}x"
        )

    if sqlite_lookup > 0:
        print(
            f"SQLite / ForgeDB lookup: "
            f"{forgedb_lookup / sqlite_lookup:.2f}x"
        )


if __name__ == "__main__":
    main()
