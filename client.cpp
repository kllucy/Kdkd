
#define WIN32_LEAN_AND_MEAN // Исключаем редко используемые компоненты Windows,
// чтобы уменьшить количество подключаемых заголовков и избежать конфликтов.

#include <WinSock2.h> // Библиотека Winsock: создание сокетов и работа с подключениями.
#include <ws2tcpip.h> // Дополнительные сетевые функции, в том числе inet_pton().
#include <windows.h> // Функции Windows, например настройка кодировки консоли.
#include <fmt/core.h> // Библиотека fmt для форматированного вывода.

#include <atomic>   // Атомарные переменные для безопасной работы потоков.
#include <iostream> // Ввод и вывод данных через консоль.
#include <string>  // Работа со строками.
#include <thread>  // Создание и управление потоками.

#pragma comment(lib, "ws2_32.lib") // Подключаем библиотеку Winsock при компиляции.

// Объявляем константу PORT — порт, к которому будет подключаться клиент.
// Он должен совпадать с портом сервера.
constexpr unsigned short PORT = 8080;

namespace { // Анонимное пространство имён.
// Функции внутри него доступны только в этом файле.

// Функция отправки сообщения серверу.
// SOCKET — сокет, через который отправляются данные.
// const std::string& — строка сообщения, передаваемая без копирования.
// bool — функция возвращает true при успехе и false при ошибке.
bool sendLine(SOCKET socket, const std::string& message) {

    // Добавляем символ переноса строки.
    // Он нужен, чтобы сервер понимал, где заканчивается сообщение.
    const std::string data = message + "\n";

    // Счётчик уже отправленных байтов.
    size_t total = 0;

    // Продолжаем отправку, пока не отправим всю строку.
    while (total < data.size()) {

        // send() отправляет данные через сокет.
        // data.data() + total — адрес ещё не отправленной части строки.
        // static_cast<int>() преобразует размер в тип int.
        // 0 — дополнительные флаги не используются.
        int sent = send(socket, data.data() + total,
            static_cast<int>(data.size() - total), 0);

        // Если отправка не удалась или соединение закрыто,
        // возвращаем false.
        if (sent <= 0) return false;

        // Увеличиваем счётчик на количество отправленных байтов.
        total += static_cast<size_t>(sent);
    }

    // Все данные успешно отправлены.
    return true;
}

// Функция получения одной строки от сервера.
bool receiveLine(SOCKET socket, std::string& line) {

    // Очищаем строку перед получением новых данных.
    line.clear();

    // Переменная для хранения одного полученного символа.
    char symbol = 0;

    // Читаем данные до символа переноса строки.
    while (true) {

        // recv() получает один байт от сервера.
        int received = recv(socket, &symbol, 1, 0);

        // Если соединение закрыто или произошла ошибка,
        // возвращаем false.
        if (received <= 0) return false;

        // Если встретили конец строки, завершаем чтение.
        if (symbol == '\n') return true;

        // Игнорируем символ возврата каретки.
        // Все остальные символы добавляем в строку.
        if (symbol != '\r') line += symbol;
    }
}

// Функция постоянного получения сообщений от сервера.
// Она выполняется в отдельном потоке.
void receiveLoop(SOCKET socket, std::atomic<bool>& connected) {

    // Переменная для хранения полученного сообщения.
    std::string line;

    // Пока соединение активно и сервер отправляет сообщения,
    // продолжаем получать и выводить их.
    while (connected && receiveLine(socket, line))
        fmt::print("{}\n", line); // Выводим сообщение в консоль.

    // Если цикл завершился, отмечаем, что соединение больше не активно.
    connected = false;

    // Сообщаем пользователю о закрытии соединения.
    fmt::print("Соединение с сервером закрыто.\n");
}

} // Конец анонимного пространства имён.

// Главная функция программы. Выполнение клиента начинается здесь.
int main() {

    // Устанавливаем UTF-8 для вывода в консоль.
    SetConsoleOutputCP(CP_UTF8);

    // Устанавливаем UTF-8 для ввода из консоли.
    SetConsoleCP(CP_UTF8);

    // Создаём структуру для хранения информации о Winsock.
    WSADATA wsaData{};

    // Инициализируем Winsock версии 2.2.
    // Без этого сетевые функции Windows использовать нельзя.
    int result = WSAStartup(MAKEWORD(2, 2), &wsaData);

    // Если инициализация завершилась ошибкой,
    // выводим её код и завершаем программу.
    if (result != 0) {
        fmt::print("Ошибка Winsock: {}\n", result);
        return 1;
    }

    // Создаём TCP-сокет.
    // AF_INET — используем IPv4.
    // SOCK_STREAM — потоковое соединение TCP.
    // IPPROTO_TCP — протокол TCP.
    SOCKET connectSocket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);

    // Проверяем, успешно ли создан сокет.
    if (connectSocket == INVALID_SOCKET) {

        // Выводим код ошибки Winsock.
        fmt::print("Ошибка создания сокета: {}\n", WSAGetLastError());

        // Освобождаем ресурсы Winsock.
        WSACleanup();

        return 1;
    }

    // Создаём структуру с адресом сервера.
    sockaddr_in serverAddress{};

    // Указываем, что используется IPv4.
    serverAddress.sin_family = AF_INET;

    // Устанавливаем порт сервера.
    // htons() переводит номер порта в сетевой порядок байтов.
    serverAddress.sin_port = htons(PORT);

    // Указываем IP-адрес сервера.
    // 127.0.0.1 означает этот же компьютер.
    inet_pton(AF_INET, "127.0.0.1", &serverAddress.sin_addr);

    // Пытаемся подключиться к серверу.
    // reinterpret_cast преобразует указатель sockaddr_in
    // в универсальный указатель sockaddr.
    if (connect(connectSocket,
        reinterpret_cast<sockaddr*>(&serverAddress),
        sizeof(serverAddress)) == SOCKET_ERROR) {

        // Если подключение не удалось, выводим ошибку.
        fmt::print("Не удалось подключиться: {}\n", WSAGetLastError());

        // Закрываем сокет.
        closesocket(connectSocket);

        // Завершаем работу Winsock.
        WSACleanup();

        return 1;
    }

    // Переменные для хранения логина и пароля пользователя.
    std::string username, password;

    // Запрашиваем логин.
    // do while повторяет ввод, если строка пустая
    // или содержит символ |, который используется в протоколе.
    do {
        fmt::print("Введите логин: ");
        std::getline(std::cin, username);
    } while (username.empty() || username.find('|') != std::string::npos);

    // Запрашиваем пароль.
    // Проверяем, что он не пустой и не содержит перенос строки.
    do {
        fmt::print("Введите пароль: ");
        std::getline(std::cin, password);
    } while (password.empty() || password.find('\n') != std::string::npos);

    // Отправляем серверу данные авторизации.
    // Формат сообщения: AUTH|логин|пароль.
    if (!sendLine(connectSocket, "AUTH|" + username + "|" + password)) {

        // Если отправка не удалась, сообщаем об ошибке.
        fmt::print("Не удалось отправить данные авторизации.\n");

        closesocket(connectSocket);
        WSACleanup();
        return 1;
    }

    // Создаём строку для получения ответа сервера.
    std::string authResponse;

    // Получаем ответ сервера.
    if (!receiveLine(connectSocket, authResponse)) {

        // Если сервер не ответил или закрыл соединение.
        fmt::print("Сервер закрыл соединение.\n");

        closesocket(connectSocket);
        WSACleanup();
        return 1;
    }

    // Выводим полученный ответ.
    fmt::print("{}\n", authResponse);

    // Проверяем, начинается ли ответ с OK.
    // rfind("OK", 0) проверяет совпадение с начала строки.
    if (authResponse.rfind("OK", 0) != 0) {

        // Если ответ не начинается с OK,
        // пользователь не допускается к чату.
        closesocket(connectSocket);
        WSACleanup();
        return 0;
    }

    // Создаём атомарную переменную состояния подключения.
    // true означает, что соединение активно.
    std::atomic<bool> connected{ true };

    // Запускаем отдельный поток для получения сообщений.
    // Пока основной поток принимает ввод пользователя,
    // дополнительный поток получает сообщения от сервера.
    std::thread receiver(receiveLoop, connectSocket, std::ref(connected));

    // Просим пользователя вводить сообщения.
    fmt::print("Введите сообщения (exit — выход):\n");

    // Переменная для хранения сообщения.
    std::string message;

    // Пока соединение активно и пользователь вводит текст,
    // отправляем сообщения серверу.
    while (connected && std::getline(std::cin, message)) {

        // Если пользователь написал exit, выходим из цикла.
        if (message == "exit") break;

        // Отправляем непустое сообщение серверу.
        if (!sendLine(connectSocket, message)) break;
    }

    // Сообщаем, что клиент больше не активен.
    connected = false;

    // Завершаем сетевые операции на сокете.
    // SD_BOTH запрещает дальнейшую отправку и получение данных.
    shutdown(connectSocket, SD_BOTH);

    // Ожидаем завершения дополнительного потока.
    // Нельзя завершать программу, пока поток ещё работает с сокетом.
    if (receiver.joinable()) receiver.join();

    // Закрываем сокет.
    closesocket(connectSocket);

    // Освобождаем ресурсы Winsock.
    WSACleanup();

    // Возвращаем 0 — программа завершилась успешно.
    return 0;
}
