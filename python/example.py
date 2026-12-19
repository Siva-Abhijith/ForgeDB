
from forgedb_client import ForgeDBClient

# Automatically connect and close the connection.
with ForgeDBClient() as client:
    result = client.execute(
        "SELECT * FROM cache WHERE id = 8123456789;"
    )

    print(result)
