
import socket


class ForgeDBClient:
    """Python client for the ForgeDB TCP server."""

    def __init__(self, host="127.0.0.1", port=54321, timeout=10):
        self.host = host
        self.port = port
        self.timeout = timeout
        self.connection = None

    def connect(self):
        """Open a TCP connection to ForgeDB."""
        if self.connection is not None:
            return

        self.connection = socket.create_connection(
            (self.host, self.port),
            timeout=self.timeout
        )
        self.connection.settimeout(self.timeout)

    def close(self):
        """Close the connection safely."""
        if self.connection is not None:
            self.connection.close()
            self.connection = None

    def __enter__(self):
        self.connect()
        return self

    def __exit__(self, exc_type, exc_value, traceback):
        self.close()

    def _read_exactly(self, size):
        """Read exactly the requested number of response bytes."""
        if self.connection is None:
            raise ConnectionError("Client is not connected.")

        data = bytearray()

        while len(data) < size:
            chunk = self.connection.recv(size - len(data))

            if not chunk:
                raise ConnectionError(
                    "Server disconnected before sending the full response."
                )

            data.extend(chunk)

        return bytes(data)

    def _read_response(self):
        """Read ForgeDB's length-prefixed response."""
        if self.connection is None:
            raise ConnectionError("Client is not connected.")

        header = bytearray()

        while True:
            character = self.connection.recv(1)

            if not character:
                raise ConnectionError(
                    "Server disconnected while sending response header."
                )

            if character == b"\n":
                break

            header.extend(character)

            if len(header) > 20:
                raise ValueError("Invalid response length header.")

        try:
            response_size = int(header.decode("ascii"))
        except ValueError as error:
            raise ValueError("Invalid response length.") from error

        if response_size < 0:
            raise ValueError("Negative response length received.")

        response = self._read_exactly(response_size)
        return response.decode("utf-8")

    def execute(self, sql):
        """Execute one SQL statement."""
        if self.connection is None:
            raise ConnectionError("Client is not connected.")

        if not isinstance(sql, str):
            raise TypeError("SQL statement must be a string.")

        sql = sql.strip()

        if not sql:
            raise ValueError("SQL statement cannot be empty.")

        if "\n" in sql or "\r" in sql:
            raise ValueError("SQL statement must be on one line.")

        # The SQL prefix identifies a single-statement request.
        request = f"SQL {sql}\n"
        self.connection.sendall(request.encode("utf-8"))

        return self._read_response()

    def execute_many(self, statements):
        """Execute multiple SQL statements using the batch protocol."""
        if self.connection is None:
            raise ConnectionError("Client is not connected.")

        if not isinstance(statements, (list, tuple)):
            raise TypeError("Statements must be a list or tuple.")

        if not statements:
            return ""

        if len(statements) > 1000:
            raise ValueError("A batch cannot contain more than 1000 statements.")

        cleaned_statements = []

        for sql in statements:
            if not isinstance(sql, str):
                raise TypeError("Every SQL statement must be a string.")

            sql = sql.strip()

            if not sql:
                raise ValueError("Batch contains an empty SQL statement.")

            if "\n" in sql or "\r" in sql:
                raise ValueError("Each SQL statement must be on one line.")

            cleaned_statements.append(sql)

        # Send the batch header followed by one SQL statement per line.
        request = f"BATCH {len(cleaned_statements)}\n"
        request += "".join(sql + "\n" for sql in cleaned_statements)

        self.connection.sendall(request.encode("utf-8"))

        return self._read_response()


# Example usage
if __name__ == "__main__":
    with ForgeDBClient() as client:

        # Execute one statement.
        result = client.execute(
            "SELECT * FROM cache WHERE id = 8123456789;"
        )
        print("Single query result:")
        print(result)

        # Execute multiple statements in one batch request.
        statements = [
            "INSERT INTO cache VALUES (7000000001, 'batch one', 'first answer');",
            "INSERT INTO cache VALUES (7000000002, 'batch two', 'second answer');",
            "SELECT * FROM cache WHERE id = 7000000001;",
            "SELECT * FROM cache WHERE id = 7000000002;"
        ]

        result = client.execute_many(statements)

        print("\nBatch result:")
        print(result)
