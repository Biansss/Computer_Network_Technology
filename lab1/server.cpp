/* * server.cpp - (纯 Linux/WSL 版本)
 * 编译: g++ server.cpp -o server -std=c++11 -pthread
 */

#include <iostream>
#include <string>
#include <vector>
#include <thread>         // (需求 5)
#include <mutex>          // (需求 7 - 同步)
#include <cstring>        // 用于 memset, perror
#include <algorithm>      // 用于 std::remove

// ---- (知识点 5: POSIX API) ----
#include <sys/socket.h>   // socket, bind, listen, accept
#include <netinet/in.h>   // sockaddr_in, INADDR_ANY, htons
#include <arpa/inet.h>    // inet_ntop
#include <unistd.h>       // close
// ---------------------------------

#define PORT 8080
#define BUFFER_SIZE 4096

// (知识点 7) 共享的客户端列表和互斥锁
std::vector<int> g_client_sockets;
std::mutex g_clients_mutex;

/*
 * 向所有客户端广播消息 (线程安全)
 */
void broadcast_message(const std::string& message, int sender_socket) {
    std::lock_guard<std::mutex> lock(g_clients_mutex);
    for (int client_socket : g_client_sockets) {
        if (client_socket != sender_socket) {
            send(client_socket, message.c_str(), message.length(), 0);
        }
    }
}

/*
 * (知识点 6) 每个客户端的处理线程函数
 */
void handle_client(int client_socket) {
    std::string client_name;
    char buffer[BUFFER_SIZE];
    std::string read_buffer; // (知识点 4) 处理粘包/半包

    // 1. (需求 1: 协议) 接收用户名
    int bytes_received = recv(client_socket, buffer, BUFFER_SIZE - 1, 0);
    if (bytes_received <= 0) {
        std::cerr << "Client disconnected before sending username." << std::endl;
        close(client_socket);
        return;
    }
    buffer[bytes_received] = '\0';
    client_name = std::string(buffer);
    client_name.erase(client_name.find_last_not_of("\r\n") + 1);

    // 2. 添加到全局列表 (临界区)
    {
        std::lock_guard<std::mutex> lock(g_clients_mutex);
        g_client_sockets.push_back(client_socket);
    }

    // 3. 广播加入信息
    std::string join_msg = "[SYSTEM] " + client_name + " has joined the chat.\n";
    std::cout << join_msg;
    broadcast_message(join_msg, client_socket);

    // 4. 循环处理消息
    while (true) {
        memset(buffer, 0, BUFFER_SIZE);
        bytes_received = recv(client_socket, buffer, BUFFER_SIZE, 0);

        if (bytes_received <= 0) {
            break; // 客户端断开
        }

        read_buffer.append(buffer, bytes_received);
        
        size_t pos;
        while ((pos = read_buffer.find('\n')) != std::string::npos) {
            std::string message = read_buffer.substr(0, pos);
            read_buffer.erase(0, pos + 1);

            std::string broadcast_msg = "[" + client_name + "] " + message + "\n";
            std::cout << broadcast_msg; // 服务器本地打印
            broadcast_message(broadcast_msg, client_socket);
        }
    }

    // 5. 客户端断开，清理
    std::string leave_msg = "[SYSTEM] " + client_name + " has left the chat.\n";
    std::cout << leave_msg;

    // 从全局列表移除 (临界区)
    {
        std::lock_guard<std::mutex> lock(g_clients_mutex);
        g_client_sockets.erase(
            std::remove(g_client_sockets.begin(), g_client_sockets.end(), client_socket),
            g_client_sockets.end()
        );
    }
    
    broadcast_message(leave_msg, -1); // -1 代表广播给所有人
    close(client_socket);
}

/*
 * 主函数 (主线程)
 */
int main() {
    // 1. 创建监听 Socket (返回的是 int)
    int listen_socket = socket(AF_INET, SOCK_STREAM, 0);
    if (listen_socket < 0) {
        perror("socket failed"); // perror 会打印 Linux 系统错误
        return -1;
    }

    // (可选) 允许端口复用，避免 "Address already in use"
    int opt = 1;
    setsockopt(listen_socket, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    // 2. 准备地址
    sockaddr_in server_addr;
    memset(&server_addr, 0, sizeof(server_addr));
    server_addr.sin_family = AF_INET;
    server_addr.sin_addr.s_addr = INADDR_ANY; // 监听 0.0.0.0 (所有网卡)
    server_addr.sin_port = htons(PORT);

    // 3. 绑定
    if (bind(listen_socket, (struct sockaddr*)&server_addr, sizeof(server_addr)) < 0) {
        perror("bind failed");
        close(listen_socket);
        return -1;
    }

    // 4. 监听
    if (listen(listen_socket, 10) < 0) {
        perror("listen failed");
        close(listen_socket);
        return -1;
    }

    std::cout << "Server is listening on port " << PORT << "..." << std::endl;

    // 5. Accept 循环
    while (true) {
        sockaddr_in client_addr;
        socklen_t client_len = sizeof(client_addr);
        
        // 6. 接受连接 (阻塞)
        int client_socket = accept(listen_socket, (struct sockaddr*)&client_addr, &client_len);

        if (client_socket < 0) {
            perror("accept failed");
            continue; 
        }

        char client_ip[INET_ADDRSTRLEN];
        inet_ntop(AF_INET, &client_addr.sin_addr, client_ip, INET_ADDRSTRLEN);
        std::cout << "New client connected from " << client_ip << ":" << ntohs(client_addr.sin_port) << std::endl;
        
        // 7. (知识点 6) 创建新线程
        std::thread(handle_client, client_socket).detach();
    }

    close(listen_socket);
    return 0;
}