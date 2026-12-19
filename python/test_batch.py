
import time

from forgedb_client import ForgeDBClient


def main():
    # Generate fresh primary keys so repeated test runs don't collide.
    base_id = time.time_ns() % 1000000000000 + 10000000000

    statements = [
        f"INSERT INTO cache VALUES ({base_id}, 'batch one', 'first answer');",
        f"INSERT INTO cache VALUES ({base_id + 1}, 'batch two', 'second answer');",
        f"SELECT * FROM cache WHERE id = {base_id};",
        f"SELECT * FROM cache WHERE id = {base_id + 1};"
    ]

    with ForgeDBClient() as client:
        result = client.execute_many(statements)

    print(result)

    # Verify both inserts succeeded, not just that old records exist.
    assert result.count("Record inserted successfully.") == 2, (
        "Both batch INSERT statements should succeed."
    )

    # Verify both records can be retrieved.
    assert "first answer" in result
    assert "second answer" in result
    assert str(base_id) in result
    assert str(base_id + 1) in result

    print("Batch test passed.")


if __name__ == "__main__":
    main()
