
import time
from forgedb_client import ForgeDBClient


RECORD_COUNT = 200
START_ID = 8000000000


def benchmark_individual(client):
    """Insert records using separate TCP requests."""
    start = time.perf_counter()

    for i in range(RECORD_COUNT):
        key = START_ID + i
        sql = (
            f"INSERT INTO cache VALUES "
            f"({key}, 'individual query {i}', 'individual answer {i}');"
        )
        client.execute(sql)

    insert_time = time.perf_counter() - start

    start = time.perf_counter()

    for i in range(RECORD_COUNT):
        key = START_ID + i
        client.execute(
            f"SELECT * FROM cache WHERE id = {key};"
        )

    lookup_time = time.perf_counter() - start

    return insert_time, lookup_time


def benchmark_batch(client):
    """Insert and look up records using batch TCP requests."""
    insert_statements = []

    for i in range(RECORD_COUNT):
        key = START_ID + RECORD_COUNT + i
        insert_statements.append(
            f"INSERT INTO cache VALUES "
            f"({key}, 'batch query {i}', 'batch answer {i}');"
        )

    start = time.perf_counter()

    # Split into batches because the server allows at most 1000 statements.
    for offset in range(0, len(insert_statements), 100):
        client.execute_many(insert_statements[offset:offset + 100])

    insert_time = time.perf_counter() - start

    lookup_statements = []

    for i in range(RECORD_COUNT):
        key = START_ID + RECORD_COUNT + i
        lookup_statements.append(
            f"SELECT * FROM cache WHERE id = {key};"
        )

    start = time.perf_counter()

    for offset in range(0, len(lookup_statements), 100):
        client.execute_many(lookup_statements[offset:offset + 100])

    lookup_time = time.perf_counter() - start

    return insert_time, lookup_time


def main():
    with ForgeDBClient() as client:
        print("Running individual TCP benchmark...")
        individual_insert, individual_lookup = benchmark_individual(client)

        print("Running batch TCP benchmark...")
        batch_insert, batch_lookup = benchmark_batch(client)

    print("\nForgeDB TCP Performance Comparison")
    print("---------------------------------")
    print(f"Records: {RECORD_COUNT}")
    print(f"Lookups: {RECORD_COUNT}")

    print("\nIndividual requests:")
    print(f"Insert time: {individual_insert:.4f} seconds")
    print(f"Lookup time: {individual_lookup:.4f} seconds")

    print("\nBatch requests:")
    print(f"Insert time: {batch_insert:.4f} seconds")
    print(f"Lookup time: {batch_lookup:.4f} seconds")

    print("\nSpeed improvement:")
    print(
        f"Insert: {individual_insert / batch_insert:.2f}x"
        if batch_insert > 0 else "Insert: unavailable"
    )
    print(
        f"Lookup: {individual_lookup / batch_lookup:.2f}x"
        if batch_lookup > 0 else "Lookup: unavailable"
    )


if __name__ == "__main__":
    main()
