
import unittest
import time

from forgedb_client import ForgeDBClient


class ForgeDBIntegrationTests(unittest.TestCase):

    @classmethod
    def setUpClass(cls):
        # Connect to the already-running C++ ForgeDB server.
        cls.client = ForgeDBClient()
        cls.client.connect()

        # Create a dedicated test table.
        cls.client.execute(
            "CREATE TABLE py_test "
            "(id INT64 PRIMARY KEY, query TEXT, answer TEXT);"
        )

    @classmethod
    def tearDownClass(cls):
        cls.client.close()

    def test_insert_and_select(self):
        key = 7000000001

        self.client.execute(
            f"INSERT INTO py_test VALUES "
            f"({key}, 'test query', 'test answer');"
        )

        result = self.client.execute(
            f"SELECT * FROM py_test WHERE id = {key};"
        )

        self.assertIn("test query", result)
        self.assertIn("test answer", result)

    def test_delete(self):
        key = 7000000002

        self.client.execute(
            f"INSERT INTO py_test VALUES "
            f"({key}, 'delete query', 'delete answer');"
        )

        self.client.execute(
            f"DELETE FROM py_test WHERE id = {key};"
        )

        result = self.client.execute(
            f"SELECT * FROM py_test WHERE id = {key};"
        )

        self.assertIn("No matching record found", result)

    def test_large_int64_key(self):
        key = 8123456789

        self.client.execute(
            f"INSERT INTO py_test VALUES "
            f"({key}, 'large key', 'int64 works');"
        )

        result = self.client.execute(
            f"SELECT * FROM py_test WHERE id = {key};"
        )

        self.assertIn(str(key), result)
        self.assertIn("int64 works", result)

    def test_missing_record(self):
        result = self.client.execute(
            "SELECT * FROM py_test WHERE id = 9999999999;"
        )

        self.assertIn("No matching record found", result)

    def test_invalid_sql(self):
        result = self.client.execute(
            "INVALID SQL;"
        )

        self.assertIn("SQL Error:", result)

    
    
    def test_batch_execution(self):
        """Test multiple SQL statements sent in one batch."""
        base_id = time.time_ns() % 1000000000000 + 9000000000

        statements = [
            f"INSERT INTO py_test VALUES ({base_id}, 'batch one', 'first answer');",
            f"INSERT INTO py_test VALUES ({base_id + 1}, 'batch two', 'second answer');",
            f"SELECT * FROM py_test WHERE id = {base_id};",
            f"SELECT * FROM py_test WHERE id = {base_id + 1};"
        ]

        result = self.client.execute_many(statements)

        self.assertIn("first answer", result)
        self.assertIn("second answer", result)
        self.assertIn(str(base_id), result)
        self.assertIn(str(base_id + 1), result)


if __name__ == "__main__":
    unittest.main(verbosity=2)
