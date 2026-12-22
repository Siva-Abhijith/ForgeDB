#include <arpa/inet.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <iostream>
#include <stdexcept>
#include <string>
#include <thread>

#include "server/tcp_server.h"

namespace {

constexpr uint16_t TEST_PORT = 54327;

void check(bool condition, const std::string& message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

bool sendAll(int socket, const std::string& data) {
    size_t sent = 0;
    while (sent < data.size()) {
        ssize_t count = send(socket, data.data() + sent,
                             data.size() - sent, MSG_NOSIGNAL);
        if (count < 0 && errno == EINTR) {
            continue;
        }
        if (count <= 0) {
            return false;
        }
        sent += static_cast<size_t>(count);
    }
    return true;
}

bool receiveExact(int socket, size_t size, std::string& result) {
    result.assign(size, '\0');
    size_t receivedTotal = 0;
    while (receivedTotal < size) {
        ssize_t count = recv(socket, &result[receivedTotal],
                             size - receivedTotal, 0);
        if (count < 0 && errno == EINTR) {
            continue;
        }
        if (count <= 0) {
            return false;
        }
        receivedTotal += static_cast<size_t>(count);
    }
    return true;
}

std::string sendRequest(int socket, const std::string& line) {
    check(sendAll(socket, line + "\n"), "Could not send request");

    std::string lengthText;
    while (true) {
        std::string byte;
        check(receiveExact(socket, 1, byte),
              "Server closed before response length");
        if (byte[0] == '\n') {
            break;
        }
        lengthText.push_back(byte[0]);
        check(lengthText.size() <= 12, "Response length header is too large");
    }

    check(!lengthText.empty(), "Server returned an empty length header");
    size_t responseSize = 0;
    try {
        size_t parsed = 0;
        unsigned long long value = std::stoull(lengthText, &parsed);
        check(parsed == lengthText.size(), "Invalid response length header");
        check(value <= 1024 * 1024, "Response exceeds test limit");
        responseSize = static_cast<size_t>(value);
    } catch (const std::exception&) {
        throw std::runtime_error("Invalid response length header");
    }

    std::string response;
    check(receiveExact(socket, responseSize, response),
          "Server closed before complete response");
    return response;
}

int connectToServer() {
    for (int attempt = 0; attempt < 100; ++attempt) {
        int socketFd = socket(AF_INET, SOCK_STREAM, 0);
        if (socketFd < 0) {
            throw std::runtime_error("Could not create test client socket");
        }

        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_port = htons(TEST_PORT);
        address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);

        if (connect(socketFd, reinterpret_cast<sockaddr*>(&address),
                    sizeof(address)) == 0) {
            timeval timeout{};
            timeout.tv_sec = 3;
            setsockopt(socketFd, SOL_SOCKET, SO_RCVTIMEO,
                       &timeout, sizeof(timeout));
            return socketFd;
        }

        close(socketFd);
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    throw std::runtime_error("Could not connect to test server");
}

void removeTestFiles() {
    std::remove("tcp_server_test.db");
    std::remove("tcp_server_test.db.wal");
    std::remove("tcp_server_test_catalog.fdb");
    std::remove("tcp_server_test_catalog.fdb.tmp");
    std::remove("users_ids.txt");
}

}  // namespace

int main() {
    removeTestFiles();
    pid_t serverPid = -1;
    int clientSocket = -1;

    try {
        serverPid = fork();
        check(serverPid >= 0, "Could not fork test server process");

        if (serverPid == 0) {
            try {
                Database database("tcp_server_test.db",
                                  "tcp_server_test_catalog.fdb");
                TcpServer server(database, TEST_PORT);
                server.run();
            } catch (const std::exception& error) {
                std::cerr << "Test server failed: " << error.what() << '\n';
                _exit(2);
            }
            _exit(0);
        }

        clientSocket = connectToServer();

        std::string response = sendRequest(
            clientSocket, "SQL CREATE TABLE users;"
        );
        check(response.find("SQL Error:") == std::string::npos,
              "Server could not execute CREATE TABLE: " + response);

        response = sendRequest(
            clientSocket, "SQL INSERT INTO users VALUES ('Siva');"
        );
        check(response.find("SQL Error:") == std::string::npos,
              "Server could not execute INSERT: " + response);

        response = sendRequest(
            clientSocket, "SQL SELECT * FROM users WHERE id = 1;"
        );
        check(response.find("Siva") != std::string::npos,
              "Server SELECT response did not contain inserted row: " + response);

        response = sendRequest(clientSocket, "BATCH 0");
        check(response.find("Invalid batch header") != std::string::npos,
              "Server did not reject invalid batch header: " + response);

        close(clientSocket);
        clientSocket = -1;

        kill(serverPid, SIGTERM);
        waitpid(serverPid, nullptr, 0);
        serverPid = -1;

        std::cout << "[PASS] TCP SQL request/response integration\n";
        std::cout << "[PASS] TCP protocol rejects invalid batch headers\n";
        std::cout << "All TCP server tests passed.\n";

        removeTestFiles();
        return 0;
    } catch (const std::exception& error) {
        if (clientSocket >= 0) {
            close(clientSocket);
        }
        if (serverPid > 0) {
            kill(serverPid, SIGTERM);
            waitpid(serverPid, nullptr, 0);
        }
        removeTestFiles();
        std::cerr << "[FAIL] " << error.what() << '\n';
        return 1;
    }
}
