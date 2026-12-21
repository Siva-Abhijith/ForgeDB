
import unittest
import time
import socket

from forgedb_client import ForgeDBClient


class ForgeDBIntegrationTests(unittest.TestCase):

    @classmethod
    def setUpClass(cls):
        # Connect to the running C++ ForgeDB server.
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

    # Read one length-prefixed response from a socket.
    def read_raw_response(self, client):
        header = b""

        while not header.endswith(b"\n"):
            chunk = client.recv(1)

            if not chunk:
                raise RuntimeError(
                    "Server closed connection before response header"
                )

            header += chunk

        response_size = int(header.strip())
        response = b""

        while len(response) < response_size:
            chunk = client.recv(response_size - len(response))

            if not chunk:
                raise RuntimeError(
                    "Server closed connection during response"
                )

            response += chunk

        return response.decode("utf-8")

    # Temporarily release the persistent client for raw socket tests.
    def raw_connection(self):
        self.client.close()

        try:
            client = socket.create_connection(
                ("127.0.0.1", 54321),
                timeout=5
            )
            client.settimeout(5)
            return client

        except Exception:
            self.client.connect()
            raise

    # Send a raw request and restore the normal client afterward.
    def send_raw_request(self, request):
        client = self.raw_connection()

        try:
            with client:
                client.sendall(request)
                return self.read_raw_response(client)

        finally:
            self.client.connect()

    def test_insert_and_select(self):
        key = time.time_ns() % 1000000000000 + 7000000000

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
        key = time.time_ns() % 1000000000000 + 7000000000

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
        result = self.client.execute("INVALID SQL;")
        self.assertIn("SQL Error:", result)

    def test_batch_execution(self):
        # Test multiple SQL statements sent in one batch.
        base_id = time.time_ns() % 1000000000000 + 9000000000

        statements = [
            f"INSERT INTO py_test VALUES ({base_id}, 'batch one', 'first answer');",
            f"INSERT INTO py_test VALUES ({base_id + 1}, 'batch two', 'second answer');",
            f"SELECT * FROM py_test WHERE id = {base_id};",
            f"SELECT * FROM py_test WHERE id = {base_id + 1};"
        ]

        result = self.client.execute_many(statements)

        self.assertIn("Record inserted successfully", result)
        self.assertIn("first answer", result)
        self.assertIn("second answer", result)
        self.assertIn(str(base_id), result)
        self.assertIn(str(base_id + 1), result)

    def test_empty_statement_in_batch(self):
        # Verify that an empty batch entry is rejected.
        request = (
            b"BATCH 2\n"
            b"\n"
            b"SELECT * FROM py_test WHERE id = 999999999;\n"
        )

        response = self.send_raw_request(request)

        self.assertIn("error", response.lower())
        self.assertIn("empty sql statement", response.lower())

    def test_invalid_batch_headers(self):
        # Invalid batch counts must be rejected.
        for count in ["-1", "0", "1001", "abc"]:
            with self.subTest(count=count):
                response = self.send_raw_request(
                    f"BATCH {count}\n".encode()
                )

                self.assertIn("ERROR: Invalid batch header", response)

    def test_empty_sql_request(self):
        # Empty SQL must return an error instead of hanging.
        response = self.send_raw_request(b"SQL \n")

        self.assertIn("Empty SQL", response)

    def test_oversized_request(self):
        # Oversized requests must be consumed before the next request.
        self.client.close()

        try:
            with socket.create_connection(
                ("127.0.0.1", 54321),
                timeout=5
            ) as client:
                client.settimeout(5)

                client.sendall(
                    b"X" * 70000 + b"\n"
                    b"SQL SELECT * FROM py_test WHERE id = 999999999;\n"
                )

                first = self.read_raw_response(client)
                second = self.read_raw_response(client)

                self.assertIn("exceeds maximum size", first)
                self.assertNotIn("Unknown request type", second)

        finally:
            # Restore the normal client.
            self.client.connect()


if __name__ == "__main__":
    unittest.main(verbosity=2)
