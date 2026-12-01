
#define WIN32_LEAN_AND_MEAN // Исключаем лишние компоненты Windows.

#include <WinSock2.h> // Библиотека для сетевых подключений.
#include <ws2tcpip.h> // Дополнительные функции работы с IP.
#include <windows.h> // Функции Windows и настройка консоли.
#include <fmt/core.h> // Форматированный вывод через fmt.

#include "DataBase.h" // Подключаем функции работы с базой данных.

#include <algorithm> // Нужен для std::remove.
#include <mutex>     // Средства синхронизации потоков.
#include <string>    // Работа со строками.
#include <thread>    // Создание отдельных потоков.
#include <vector>    // Хранение списка подключённых клиентов.

#pragma comment(lib, "ws2_32.lib") // Подключаем библиотеку Winsock.

// Порт, на котором сервер принимает подключения.
// Должен совпадать с портом клиента.
constexpr unsigned short PORT = 8080;

namespace { // Начало анонимного пространства имён.

    // Мьютекс защищает список клиентов от одновременного изменения потоками.
    std::mutex clientsMutex;

    // Вектор хранит сокеты всех пользователей, подключённых к чату.
    std::vector<SOCKET> clients;

    // Функция получения одной строки от клиента.
    bool receiveLine(SOCKET socket, std::string& line) {

        // Очищаем строку перед получением новых данных.
        line.clear();

        // Переменная для хранения одного символа.
        char symbol = 0;

        // Читаем данные, пока не встретим конец строки.
        while (true) {

            // Получаем один байт от клиента.
            int received = recv(socket, &symbol, 1, 0);

            // Если клиент отключился или произошла ошибка,
            // возвращаем false.
            if (received <= 0) return false;

            // Если встретили перенос строки, строка получена полностью.
            if (symbol == '\n') return true;

            // Игнорируем возврат каретки.
            if (symbol != '\r') line += symbol;

            // Ограничиваем длину сообщения 8192 символами,
            // чтобы не допустить бесконтрольного накопления данных.
            if (line.size() > 8192) return false;
        }
    }

    // Функция отправки строки клиенту.
    bool sendLine(SOCKET socket, const std::string& message) {

        // Добавляем символ конца строки.
        const std::string data = message + "\n";

        // Счётчик отправленных байтов.
        size_t sentTotal = 0;

        // Отправляем данные до тех пор, пока не отправим всю строку.
        while (sentTotal < data.size()) {

            // Отправляем ещё не отправленную часть сообщения.
            int sent = send(socket, data.data() + sentTotal,
                static_cast<int>(data.size() - sentTotal), 0);

            // Проверяем успешность отправки.
            if (sent <= 0) return false;

            // Учитываем отправленные байты.
            sentTotal += static_cast<size_t>(sent);
        }

        return true;
    }

    // Функция удаления отключившегося клиента из общего списка.
    void removeClient(SOCKET client) {

        // Блокируем доступ к вектору.
        // Другой поток не сможет одновременно изменять список.
        std::lock_guard<std::mutex> lock(clientsMutex);

        // std::remove перемещает элементы, не равные client,
        // в начало диапазона.
        // erase удаляет оставшуюся часть вектора.
        clients.erase(
            std::remove(clients.begin(), clients.end(), client),
            clients.end()
        );
    }

    // Функция рассылки сообщения остальным участникам чата.
    // sender — сокет отправителя.
    // username — имя отправителя.
    // message — текст сообщения.
    void broadcastMessage(
        SOCKET sender,
        const std::string& username,
        const std::string& message
    ) {

        // Формируем сообщение в формате "Имя: текст".
        const std::string outgoing = username + ": " + message;

        // Блокируем список клиентов на время рассылки.
        std::lock_guard<std::mutex> lock(clientsMutex);

        // Перебираем все подключённые сокеты.
        for (SOCKET client : clients) {

            // Не отправляем сообщение обратно тому,
            // кто его изначально отправил.
            if (client != sender)
                sendLine(client, outgoing);
        }
    }

    // Главная функция обработки одного подключённого клиента.
    // Для каждого пользователя создаётся отдельный поток.
    void handleClient(SOCKET client) {

        // Строка для получения данных авторизации.
        std::string auth;

        // Получаем сообщение авторизации.
        if (!receiveLine(client, auth)) {

            // Если получить данные не удалось, закрываем соединение.
            closesocket(client);
            return;
        }

        // Проверяем, начинается ли сообщение с AUTH|.
        // Если нет, клиент отправил данные неправильного формата.
        if (auth.rfind("AUTH|", 0) != 0) {

            // Отправляем сообщение об ошибке.
            sendLine(client, "ERROR! Неверный формат авторизации.");

            closesocket(client);
            return;
        }

        // Ищем разделитель между логином и паролем.
        // Начинаем поиск с позиции 5, после AUTH|.
        const size_t separator = auth.find('|', 5);

        // Если разделитель не найден, формат неправильный.
        if (separator == std::string::npos) {

            sendLine(client, "ERROR! Неверный формат авторизации.");

            closesocket(client);
            return;
        }

        // Извлекаем логин.
        // substr(5, ...) берёт текст после AUTH| до разделителя.
        const std::string username = auth.substr(5, separator - 5);

        // Извлекаем пароль.
        // Берём всё, что находится после второго разделителя.
        const std::string password = auth.substr(separator + 1);

        // Переменная для ответа базы данных.
        std::string response;

        // Проверяем логин и пароль через функцию базы данных.
        // checkAuth возвращает true, если авторизация успешна.
        if (!checkAuth(username, password, response)) {

            // Если проверка не пройдена, отправляем ответ с ошибкой.
            sendLine(client, response);

            // Закрываем соединение.
            closesocket(client);

            return;
        }

        // Если авторизация успешна, отправляем ответ клиенту.
        if (!sendLine(client, response)) {

            // Если отправить ответ не удалось, закрываем соединение.
            closesocket(client);
            return;
        }

        // Добавляем успешно авторизованного пользователя в список клиентов.
        {
            // Защищаем вектор от одновременного изменения потоками.
            std::lock_guard<std::mutex> lock(clientsMutex);

            clients.push_back(client);
        }

        // Выводим в консоль информацию о подключившемся пользователе.
        fmt::print("Пользователь {} подключился.\n", username);

        // Переменная для хранения сообщений пользователя.
        std::string message;

        // Постоянно получаем сообщения от клиента.
        // Цикл работает, пока клиент не отключится.
        while (receiveLine(client, message)) {

            // Если пользователь отправил exit, завершаем цикл.
            if (message == "exit") break;

            // Игнорируем пустые сообщения.
            if (!message.empty()) {

                // Выводим сообщение в консоль сервера.
                fmt::print("{}: {}\n", username, message);

                // Рассылаем сообщение остальным пользователям.
                broadcastMessage(client, username, message);
            }
        }

        // Удаляем клиента из списка подключённых пользователей.
        removeClient(client);

        // Завершаем отправку и получение данных.
        shutdown(client, SD_BOTH);

        // Закрываем сокет клиента.
        closesocket(client);

        // Сообщаем в консоли сервера об отключении пользователя.
        fmt::print("Пользователь {} отключился.\n", username);
    }

} // Конец анонимного пространства имён.

// Главная функция сервера.
int main() {

    // Устанавливаем UTF-8 для вывода текста.
    SetConsoleOutputCP(CP_UTF8);

    // Устанавливаем UTF-8 для ввода.
    SetConsoleCP(CP_UTF8);

    // Структура для хранения информации Winsock.
    WSADATA wsaData{};

    // Запускаем Winsock версии 2.2.
    int result = WSAStartup(MAKEWORD(2, 2), &wsaData);

    // Проверяем успешность инициализации.
    if (result != 0) {

        fmt::print("Ошибка WSAStartup: {}\n", result);

        return 1;
    }

    // Открываем базу данных и создаём таблицу пользователей,
    // если её ещё нет.
    if (!openDB() || !createTable()) {

        fmt::print("Не удалось открыть или создать базу данных.\n");

        // Освобождаем ресурсы Winsock.
        WSACleanup();

        return 1;
    }

    // Создаём TCP-сокет сервера.
    SOCKET listenSocket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);

    // Проверяем, удалось ли создать сокет.
    if (listenSocket == INVALID_SOCKET) {

        fmt::print("Ошибка создания сокета: {}\n", WSAGetLastError());

        // Закрываем базу данных.
        closeDB();

        WSACleanup();

        return 1;
    }

    // Создаём структуру адреса сервера.
    sockaddr_in serverAddress{};

    // Указываем IPv4.
    serverAddress.sin_family = AF_INET;

    // Указываем порт 8080.
    serverAddress.sin_port = htons(PORT);

    // INADDR_ANY означает, что сервер принимает подключения
    // через все доступные IPv4-интерфейсы компьютера.
    serverAddress.sin_addr.s_addr = htonl(INADDR_ANY);

    // Привязываем сокет к IP-адресу и порту.
    // bind() сообщает операционной системе,
    // на каком адресе и порту должен работать сервер.
    if (bind(listenSocket,
        reinterpret_cast<sockaddr*>(&serverAddress),
        sizeof(serverAddress)) == SOCKET_ERROR) {

        fmt::print("Ошибка bind: {}\n", WSAGetLastError());

        closesocket(listenSocket);
        closeDB();
        WSACleanup();

        return 1;
    }

    // Переводим сокет в режим ожидания подключений.
    // SOMAXCONN задаёт максимально допустимую длину очереди подключений.
    if (listen(listenSocket, SOMAXCONN) == SOCKET_ERROR) {

        fmt::print("Ошибка listen: {}\n", WSAGetLastError());

        closesocket(listenSocket);
        closeDB();
        WSACleanup();

        return 1;
    }

    // Сообщаем, что сервер успешно запущен.
    fmt::print("Сервер запущен. Порт: {}\n", PORT);

    // Бесконечный цикл ожидания новых клиентов.
    while (true) {

        // accept() принимает входящее подключение.
        // listenSocket — сокет, который слушает подключения.
        // nullptr означает, что адрес клиента нам здесь не нужен.
        SOCKET client = accept(listenSocket, nullptr, nullptr);

        // Проверяем, успешно ли принято подключение.
        if (client == INVALID_SOCKET) {

            fmt::print("Ошибка accept: {}\n", WSAGetLastError());

            continue;
        }

        // Создаём новый поток для обработки клиента.
        // handleClient будет работать независимо от главного потока.
        // detach() отделяет поток, чтобы сервер мог принимать других клиентов,
        // не ожидая завершения предыдущего.
        std::thread(handleClient, client).detach();
    }

    // Эти строки предназначены для завершения работы сервера,
    // однако при текущем бесконечном цикле без механизма остановки
    // обычным образом они недостижимы.

    // Закрываем серверный сокет.
    closesocket(listenSocket);

    // Закрываем базу данных.
    closeDB();

    // Завершаем работу Winsock.
    WSACleanup();

    return 0;
}
