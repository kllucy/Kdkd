#define WIN32_LEAN_AND_MEAN
#include <WinSock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <fmt/core.h>

#include "DataBase.h"

#include <algorithm>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#pragma comment(lib, "ws2_32.lib")

constexpr unsigned short PORT = 8080;

namespace {
    std::mutex clientsMutex;
    std::vector<SOCKET> clients;

    bool receiveLine(SOCKET socket, std::string& line) {
        line.clear();
        char symbol = 0;

        while (true) {
            int received = recv(socket, &symbol, 1, 0);
            if (received <= 0) return false;
            if (symbol == '\n') return true;
            if (symbol != '\r') line += symbol;
            if (line.size() > 8192) return false;
        }
    }

    bool sendLine(SOCKET socket, const std::string& message) {
        const std::string data = message + "\n";
        size_t sentTotal = 0;

        while (sentTotal < data.size()) {
            int sent = send(socket, data.data() + sentTotal,
                static_cast<int>(data.size() - sentTotal), 0);
            if (sent <= 0) return false;
            sentTotal += static_cast<size_t>(sent);
        }
        return true;
    }

    void removeClient(SOCKET client) {
        std::lock_guard<std::mutex> lock(clientsMutex);
        clients.erase(std::remove(clients.begin(), clients.end(), client), clients.end());
    }

    void broadcastMessage(SOCKET sender, const std::string& username,
        const std::string& message) {
        const std::string outgoing = username + ": " + message;
        std::lock_guard<std::mutex> lock(clientsMutex);
        for (SOCKET client : clients) {
            if (client != sender) sendLine(client, outgoing);
        }
    }

    void handleClient(SOCKET client) {
        std::string auth;
        if (!receiveLine(client, auth)) {
            closesocket(client);
            return;
        }

        if (auth.rfind("AUTH|", 0) != 0) {
            sendLine(client, "ERROR! Неверный формат авторизации.");
            closesocket(client);
            return;
        }

        const size_t separator = auth.find('|', 5);
        if (separator == std::string::npos) {
            sendLine(client, "ERROR! Неверный формат авторизации.");
            closesocket(client);
            return;
        }

        const std::string username = auth.substr(5, separator - 5);
        const std::string password = auth.substr(separator + 1);
        std::string response;

        if (!checkAuth(username, password, response)) {
            sendLine(client, response);
            closesocket(client);
            return;
        }

        if (!sendLine(client, response)) {
            closesocket(client);
            return;
        }

        {
            std::lock_guard<std::mutex> lock(clientsMutex);
            clients.push_back(client);
        }

        fmt::print("Пользователь {} подключился.\n", username);

        std::string message;
        while (receiveLine(client, message)) {
            if (message == "exit") break;
            if (!message.empty()) {
                fmt::print("{}: {}\n", username, message);
                broadcastMessage(client, username, message);
            }
        }

        removeClient(client);
        shutdown(client, SD_BOTH);
        closesocket(client);
        fmt::print("Пользователь {} отключился.\n", username);
    }
}

int main() {
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);

    WSADATA wsaData{};
    int result = WSAStartup(MAKEWORD(2, 2), &wsaData);
    if (result != 0) {
        fmt::print("Ошибка WSAStartup: {}\n", result);
        return 1;
    }

    if (!openDB() || !createTable()) {
        fmt::print("Не удалось открыть или создать базу данных.\n");
        WSACleanup();
        return 1;
    }

    SOCKET listenSocket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (listenSocket == INVALID_SOCKET) {
        fmt::print("Ошибка создания сокета: {}\n", WSAGetLastError());
        closeDB();
        WSACleanup();
        return 1;
    }

    sockaddr_in serverAddress{};
    serverAddress.sin_family = AF_INET;
    serverAddress.sin_port = htons(PORT);
    serverAddress.sin_addr.s_addr = htonl(INADDR_ANY);

    if (bind(listenSocket, reinterpret_cast<sockaddr*>(&serverAddress),
        sizeof(serverAddress)) == SOCKET_ERROR) {
        fmt::print("Ошибка bind: {}\n", WSAGetLastError());
        closesocket(listenSocket);
        closeDB();
        WSACleanup();
        return 1;
    }

    if (listen(listenSocket, SOMAXCONN) == SOCKET_ERROR) {
        fmt::print("Ошибка listen: {}\n", WSAGetLastError());
        closesocket(listenSocket);
        closeDB();
        WSACleanup();
        return 1;
    }

    fmt::print("Сервер запущен. Порт: {}\n", PORT);

    while (true) {
        SOCKET client = accept(listenSocket, nullptr, nullptr);
        if (client == INVALID_SOCKET) {
            fmt::print("Ошибка accept: {}\n", WSAGetLastError());
            continue;
        }
        std::thread(handleClient, client).detach();
    }

    closesocket(listenSocket);
    closeDB();
    WSACleanup();
    return 0;
}
