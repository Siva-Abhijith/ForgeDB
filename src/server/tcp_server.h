
#pragma once

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cerrno>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include "execution/executor.h"

class TcpServer {
private:
    Database& database;
    int serverSocket = -1;
    uint16_t port;

    static constexpr size_t MAX_REQUEST_SIZE = 65536;
    static constexpr size_t MAX_BATCH_COUNT = 1000;

    // Send every byte, handling partial writes and interruptions.
    bool sendAll(int clientSocket, const char* data, size_t size) {
        size_t sent = 0;

        while (sent < size) {
            ssize_t result = send(
                clientSocket,
                data + sent,
                size - sent,
                MSG_NOSIGNAL
            );

            if (result < 0 && errno == EINTR) {
                continue;
            }

            if (result <= 0) {
                return false;
            }

            sent += static_cast<size_t>(result);
        }

        return true;
    }

    // Read one complete line from the client.
    bool receiveLine(int clientSocket, std::string& request) {
        request.clear();

        char character;
        bool oversized = false;

        while (true) {
            ssize_t received = recv(clientSocket, &character, 1, 0);

            if (received < 0 && errno == EINTR) {
                continue;
            }

            if (received <= 0) {
                return false;
            }

            if (character == '\n') {
                break;
            }

            if (character == '\r') {
                continue;
            }

            if (request.size() < MAX_REQUEST_SIZE) {
                request.push_back(character);
            } else {
                oversized = true;
            }
        }

        // Reject oversized input after consuming the complete line.
        if (oversized) {
            request.clear();
            throw std::runtime_error("Request exceeds maximum size");
        }

        return true;
    }

    // Send a response with its byte length followed by its contents.
    bool sendResponse(int clientSocket, const std::string& response) {
        std::string header = std::to_string(response.size()) + "\n";

        bool success =
            sendAll(clientSocket, header.data(), header.size()) &&
            sendAll(clientSocket, response.data(), response.size());

        if (!success) {
            std::cerr << "[ERROR] Response transmission failed: "
                      << std::strerror(errno) << '\n';
        }

        return success;
    }

    // Parse and validate a batch count.
    bool parseBatchCount(const std::string& request, size_t& count) {
        const std::string prefix = "BATCH ";

        if (request.rfind(prefix, 0) != 0) {
            return false;
        }

        std::string number = request.substr(prefix.size());

        if (number.empty()) {
            return false;
        }

        size_t parsedCount = 0;

        for (char character : number) {
            if (character < '0' || character > '9') {
                return false;
            }

            size_t digit = static_cast<size_t>(character - '0');

            if (parsedCount > (MAX_BATCH_COUNT - digit) / 10) {
                return false;
            }

            parsedCount = parsedCount * 10 + digit;
        }

        if (parsedCount == 0 || parsedCount > MAX_BATCH_COUNT) {
            return false;
        }

        count = parsedCount;
        return true;
    }

    // Execute one SQL statement and capture its output.
    std::string executeSql(const std::string& sql) {
        std::ostringstream output;

        try {
            if (sql.empty()) {
                throw std::runtime_error("Empty SQL statement");
            }

            Lexer lexer(sql);
            std::vector<Token> tokens = lexer.tokenize();

            Parser parser(tokens);
            Statement statement = parser.parse();

            Executor executor(database, output);
            executor.execute(statement);

            database.flushAll();
        }
        catch (const std::exception& error) {
            output << "SQL Error: " << error.what() << '\n';
        }

        return output.str();
    }

    // Execute valid statements in the order received.
    std::string executeBatch(
        const std::vector<std::string>& statements
    ) {
        std::ostringstream output;

        for (size_t i = 0; i < statements.size(); i++) {
            output << "Statement " << (i + 1) << ":\n";
            output << executeSql(statements[i]);
        }

        return output.str();
    }

    // Read all declared batch lines before deciding whether to execute.
    bool receiveBatch(
        int clientSocket,
        size_t count,
        std::vector<std::string>& statements
    ) {
        statements.clear();
        statements.reserve(count);

        bool validBatch = true;

        for (size_t i = 0; i < count; i++) {
            std::string sql;

            try {
                if (!receiveLine(clientSocket, sql)) {
                    return false;
                }

                if (sql.empty()) {
                    validBatch = false;
                } else {
                    statements.push_back(sql);
                }
            }
            catch (const std::exception& error) {
                std::cerr << "[WARNING] Invalid batch entry: "
                          << error.what() << '\n';

                validBatch = false;
            }
        }

        if (!validBatch) {
            statements.clear();
            return true;
        }

        return true;
    }

    // Handle requests from one connected client.
    void handleClient(int clientSocket) {
        std::string request;

        while (true) {
            try {
                if (!receiveLine(clientSocket, request)) {
                    break;
                }

                // Reject an empty protocol request.
                if (request.empty()) {
                    if (!sendResponse(
                            clientSocket,
                            "ERROR: Empty request\n"
                        )) {
                        break;
                    }

                    continue;
                }

                // Handle a single SQL statement.
                if (request.rfind("SQL ", 0) == 0) {
                    std::string sql = request.substr(4);

                    std::string response = executeSql(sql);

                    if (!sendResponse(clientSocket, response)) {
                        break;
                    }

                    continue;
                }

                // Handle a batch request.
                if (request.rfind("BATCH", 0) == 0) {
                    size_t count = 0;

                    if (!parseBatchCount(request, count)) {
                        if (!sendResponse(
                                clientSocket,
                                "ERROR: Invalid batch header\n"
                            )) {
                            break;
                        }

                        continue;
                    }

                    std::vector<std::string> statements;

                    bool received = receiveBatch(
                        clientSocket,
                        count,
                        statements
                    );

                    if (!received) {
                        break;
                    }

                    // Reject the entire batch if any entry was empty
                    // or exceeded the maximum request size.
                    if (statements.size() != count) {
                        if (!sendResponse(
                                clientSocket,
                                "ERROR: Invalid or empty SQL statement in batch\n"
                            )) {
                            break;
                        }

                        continue;
                    }

                    std::string response = executeBatch(statements);

                    if (!sendResponse(clientSocket, response)) {
                        break;
                    }

                    continue;
                }

                // Reject unsupported request types.
                if (!sendResponse(
                        clientSocket,
                        "ERROR: Unknown request type\n"
                    )) {
                    break;
                }
            }
            catch (const std::exception& error) {
                std::cerr << "[ERROR] Request handling failed: "
                          << error.what() << '\n';

                if (!sendResponse(
                        clientSocket,
                        std::string("ERROR: ") + error.what() + "\n"
                    )) {
                    break;
                }
            }
        }
    }

public:
    explicit TcpServer(
        Database& databaseInstance,
        uint16_t serverPort = 54321
    )
        : database(databaseInstance), port(serverPort) {}

    ~TcpServer() {
        if (serverSocket >= 0) {
            close(serverSocket);
        }
    }

    // Start listening and handle clients sequentially.
    void run() {
        serverSocket = socket(AF_INET, SOCK_STREAM, 0);

        if (serverSocket < 0) {
            throw std::runtime_error("Could not create server socket");
        }

        int reuseAddress = 1;

        setsockopt(
            serverSocket,
            SOL_SOCKET,
            SO_REUSEADDR,
            &reuseAddress,
            sizeof(reuseAddress)
        );

        sockaddr_in serverAddress{};
        serverAddress.sin_family = AF_INET;
        serverAddress.sin_port = htons(port);
        serverAddress.sin_addr.s_addr = inet_addr("127.0.0.1");

        if (bind(
                serverSocket,
                reinterpret_cast<sockaddr*>(&serverAddress),
                sizeof(serverAddress)
            ) < 0) {
            throw std::runtime_error(
                std::string("Could not bind server socket: ") +
                std::strerror(errno)
            );
        }

        if (listen(serverSocket, 5) < 0) {
            throw std::runtime_error("Could not start listening");
        }

        std::cout << "ForgeDB server listening on 127.0.0.1:"
                  << port << '\n';

        while (true) {
            int clientSocket = accept(serverSocket, nullptr, nullptr);

            if (clientSocket < 0) {
                if (errno == EINTR) {
                    continue;
                }

                throw std::runtime_error("Could not accept client");
            }

            std::cout << "Client connected\n";

            handleClient(clientSocket);

            close(clientSocket);
            std::cout << "Client disconnected\n";
        }
    }
};
