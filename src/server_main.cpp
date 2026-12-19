#include <iostream>
#include <exception>

#include "server/tcp_server.h"

int main() {
    try {
        // The server owns one database instance for its lifetime.
        Database database(
            "database_test.db",
            "catalog_test.fdb"
        );

        TcpServer server(database, 54321);
        server.run();
    } catch (const std::exception& error) {
        std::cerr << "ForgeDB Server Error: "
                  << error.what() << '\n';

        return 1;
    }

    return 0;
}