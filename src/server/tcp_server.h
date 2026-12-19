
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

    // Send every byte, handling partial socket writes.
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

    // Read one newline-terminated request line.
    bool receiveLine(int clientSocket, std::string& request) {
        request.clear();

        char character;

        while (request.size() < MAX_REQUEST_SIZE) {
            ssize_t received = recv(
                clientSocket,
                &character,
                1,
                0
            );

            if (received < 0 && errno == EINTR) {
                continue;
            }

            if (received <= 0) {
                return false;
            }

            if (character == '\n') {
                return true;
            }

            if (character != '\r') {
                request.push_back(character);
            }
        }

        throw std::runtime_error("Request exceeds maximum size");
    }

    // Send a response using length-prefixed framing.
    bool sendResponse(int clientSocket, const std::string& response) {
        std::string header = std::to_string(response.size()) + "\n";

        return sendAll(clientSocket, header.data(), header.size()) &&
               sendAll(clientSocket, response.data(), response.size());
    }

    // Execute one SQL statement.
    std::string executeSql(const std::string& sql) {
        std::ostringstream output;

        try {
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

    // Execute multiple statements in one batch.
    std::string executeBatch(const std::vector<std::string>& statements) {
        std::ostringstream output;

        for (size_t i = 0; i < statements.size(); i++) {
            output << "Statement " << (i + 1) << ":\n";
            output << executeSql(statements[i]);
        }

        return output.str();
    }

    // Serve requests from one connected client.
    void handleClient(int clientSocket) {
        std::string request;

        while (true) {
            try {
                if (!receiveLine(clientSocket, request)) {
                    break;
                }

                if (request.empty()) {
                    if (!sendResponse(
                            clientSocket,
                            "ERROR: Empty request\n")) {
                        break;
                    }

                    continue;
                }

                // Ordinary SQL request.
                if (request.rfind("SQL ", 0) == 0) {
                    std::string sql = request.substr(4);

                    if (!sendResponse(clientSocket, executeSql(sql))) {
                        break;
                    }

                    continue;
                }

                // Batch request header: BATCH <count>
                if (request.rfind("BATCH ", 0) == 0) {
                    size_t count = 0;

                    try {
                        size_t parsedLength = 0;
                        unsigned long long parsedCount =
                            std::stoull(request.substr(6), &parsedLength);

                        if (parsedLength != request.size() - 6 ||
                            parsedCount == 0 ||
                            parsedCount > MAX_BATCH_COUNT) {
                            throw std::runtime_error("Invalid batch count");
                        }

                        count = static_cast<size_t>(parsedCount);
                    }
                    catch (...) {
                        if (!sendResponse(
                                clientSocket,
                                "ERROR: Invalid batch header\n")) {
                            break;
                        }

                        continue;
                    }

                    std::vector<std::string> statements;
                    statements.reserve(count);

                    bool validBatch = true;

                    // Receive each SQL statement.
                    for (size_t i = 0; i < count; i++) {
                        std::string sql;

                        if (!receiveLine(clientSocket, sql)) {
                            return;
                        }

                        if (sql.empty()) {
                            validBatch = false;
                            break;
                        }

                        statements.push_back(sql);
                    }

                    if (!validBatch) {
                        if (!sendResponse(
                                clientSocket,
                                "ERROR: Empty SQL statement in batch\n")) {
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

                if (!sendResponse(
                        clientSocket,
                        "ERROR: Unknown request type\n")) {
                    break;
                }
            }
            catch (const std::exception& error) {
                if (!sendResponse(
                        clientSocket,
                        std::string("ERROR: ") + error.what() + "\n")) {
                    break;
                }
            }
        }
    }

public:
    explicit TcpServer(Database& databaseInstance, uint16_t serverPort = 54321)
        : database(databaseInstance), port(serverPort) {}

    ~TcpServer() {
        if (serverSocket >= 0) {
            close(serverSocket);
        }
    }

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
