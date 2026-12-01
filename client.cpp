#define WIN32_LEAN_AND_MEAN
#include <WinSock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <fmt/core.h>

#include <atomic>
#include <iostream>
#include <string>
#include <thread>

#pragma comment(lib, "ws2_32.lib")

constexpr unsigned short PORT = 8080;

namespace {
    bool sendLine(SOCKET socket, const std::string& message) {
        const std::string data = message + "\n";
        size_t total = 0;
        while (total < data.size()) {
            int sent = send(socket, data.data() + total,
                static_cast<int>(data.size() - total), 0);
            if (sent <= 0) return false;
            total += static_cast<size_t>(sent);
        }
        return true;
    }

    bool receiveLine(SOCKET socket, std::string& line) {
        line.clear();
        char symbol = 0;
        while (true) {
            int received = recv(socket, &symbol, 1, 0);
            if (received <= 0) return false;
            if (symbol == '\n') return true;
            if (symbol != '\r') line += symbol;
        }
    }

    void receiveLoop(SOCKET socket, std::atomic<bool>& connected) {
        std::string line;
        while (connected && receiveLine(socket, line))
            fmt::print("{}\n", line);

        connected = false;
        fmt::print("Соединение с сервером закрыто.\n");
    }
}

int main() {
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);

    WSADATA wsaData{};
    int result = WSAStartup(MAKEWORD(2, 2), &wsaData);
    if (result != 0) {
        fmt::print("Ошибка Winsock: {}\n", result);
        return 1;
    }

    SOCKET connectSocket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (connectSocket == INVALID_SOCKET) {
        fmt::print("Ошибка создания сокета: {}\n", WSAGetLastError());
        WSACleanup();
        return 1;
    }

    sockaddr_in serverAddress{};
    serverAddress.sin_family = AF_INET;
    serverAddress.sin_port = htons(PORT);
    inet_pton(AF_INET, "192.168.55.170", &serverAddress.sin_addr);

    if (connect(connectSocket, reinterpret_cast<sockaddr*>(&serverAddress),
        sizeof(serverAddress)) == SOCKET_ERROR) {
        fmt::print("Не удалось подключиться: {}\n", WSAGetLastError());
        closesocket(connectSocket);
        WSACleanup();
        return 1;
    }

    std::string username, password;
    do {
        fmt::print("Введите логин: ");
        std::getline(std::cin, username);
    } while (username.empty() || username.find('|') != std::string::npos);

    do {
        fmt::print("Введите пароль: ");
        std::getline(std::cin, password);
    } while (password.empty() || password.find('\n') != std::string::npos);

    if (!sendLine(connectSocket, "AUTH|" + username + "|" + password)) {
        fmt::print("Не удалось отправить данные авторизации.\n");
        closesocket(connectSocket);
        WSACleanup();
        return 1;
    }

    std::string authResponse;
    if (!receiveLine(connectSocket, authResponse)) {
        fmt::print("Сервер закрыл соединение.\n");
        closesocket(connectSocket);
        WSACleanup();
        return 1;
    }

    fmt::print("{}\n", authResponse);
    if (authResponse.rfind("OK", 0) != 0) {
        closesocket(connectSocket);
        WSACleanup();
        return 0;
    }

    std::atomic<bool> connected{ true };
    std::thread receiver(receiveLoop, connectSocket, std::ref(connected));

    fmt::print("Введите сообщения (exit — выход):\n");
    std::string message;
    while (connected && std::getline(std::cin, message)) {
        if (message == "exit") break;
        if (!sendLine(connectSocket, message)) break;
    }

    connected = false;
    shutdown(connectSocket, SD_BOTH);
    if (receiver.joinable()) receiver.join();
    closesocket(connectSocket);
    WSACleanup();
    return 0;
}
