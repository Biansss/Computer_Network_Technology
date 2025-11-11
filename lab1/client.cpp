/* * client.cpp - (纯 Linux/WSL 版本) - 支持断线重连 + 消息回显
 * 编译: g++ client.cpp -o client -std=c++11 -pthread
 */

#include <iostream>
#include <string>
#include <thread>
#include <cstring>
#include <atomic>
#include <chrono>

// ---- (知识点 5: POSIX API) ----
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
// ---------------------------------

#define SERVER_IP "127.0.0.1"
#define SERVER_PORT 8080
#define BUFFER_SIZE 4096

std::atomic<bool> g_is_running(true);
std::atomic<bool> g_is_connected(false);
std::atomic<int> g_client_socket(-1);
std::string g_username;

/*
 * 尝试连接到服务器
 */
bool try_connect() {
    // 创建新的 Socket
    int new_socket = socket(AF_INET, SOCK_STREAM, 0);
    if (new_socket < 0) {
        perror("socket failed");
        return false;
    }

    // 准备服务器地址
    sockaddr_in server_addr;
    memset(&server_addr, 0, sizeof(server_addr));
    server_addr.sin_family = AF_INET;
    server_addr.sin_port = htons(SERVER_PORT);
    
    if (inet_pton(AF_INET, SERVER_IP, &server_addr.sin_addr) <= 0) {
        perror("invalid server IP");
        close(new_socket);
        return false;
    }

    // 尝试连接
    std::cout << "[SYSTEM] Attempting to connect to " << SERVER_IP << ":" << SERVER_PORT << "..." << std::endl;
    
    if (connect(new_socket, (struct sockaddr*)&server_addr, sizeof(server_addr)) < 0) {
        std::cout << "[SYSTEM] Connection failed. Server may be offline." << std::endl;
        close(new_socket);
        return false;
    }

    // 发送用户名
    std::string username_msg = g_username + "\n";
    if (send(new_socket, username_msg.c_str(), username_msg.length(), 0) < 0) {
        perror("send username failed");
        close(new_socket);
        return false;
    }

    // 连接成功
    g_client_socket = new_socket;
    g_is_connected = true;
    
    std::cout << "[SYSTEM] Connected successfully!" << std::endl;
    std::cout << "[SYSTEM] You can now chat. Type 'exit' to quit.\n" << std::endl;
    
    return true;
}

/*
 * (知识点 6) 接收线程函数
 */
void receive_handler() {
    char buffer[BUFFER_SIZE];
    std::string read_buffer;

    while (g_is_running) {
        // 等待连接
        while (g_is_running && !g_is_connected) {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }

        if (!g_is_running) break;

        int current_socket = g_client_socket.load();
        if (current_socket < 0) continue;

        memset(buffer, 0, BUFFER_SIZE);
        int bytes_received = recv(current_socket, buffer, BUFFER_SIZE, 0);
        
        if (bytes_received <= 0) {
            if (g_is_connected) {
                std::cout << "\n========================================" << std::endl;
                std::cout << "[SYSTEM] Disconnected from server!" << std::endl;
                std::cout << "[SYSTEM] Entering waiting mode..." << std::endl;
                std::cout << "----------------------------------------" << std::endl;
                std::cout << "Commands:" << std::endl;
                std::cout << "  reconnect - Try to reconnect" << std::endl;
                std::cout << "  exit      - Quit the program" << std::endl;
                std::cout << "========================================\n" << std::endl;
                
                g_is_connected = false;
                
                // 关闭旧的socket
                if (current_socket >= 0) {
                    close(current_socket);
                    g_client_socket = -1;
                }
                
                read_buffer.clear();
            }
            continue;
        }

        read_buffer.append(buffer, bytes_received);

        size_t pos;
        while ((pos = read_buffer.find('\n')) != std::string::npos) {
            std::string message = read_buffer.substr(0, pos);
            read_buffer.erase(0, pos + 1);
            
            // 清除当前输入行，显示消息，然后重新显示输入提示
            std::cout << "\r\033[K";  // 清除当前行
            std::cout << message << std::endl;
            std::cout << g_username << " > " << std::flush;  // 重新显示输入提示
        }
    }
}

/*
 * 主函数 (主线程，负责发送和重连控制)
 */
int main() {
    // 1. 获取用户名
    std::cout << "Enter your username: ";
    std::getline(std::cin, g_username);

    // 2. 首次连接
    if (!try_connect()) {
        std::cout << "[ERROR] Initial connection failed." << std::endl;
        std::cout << "[SYSTEM] Entering waiting mode..." << std::endl;
        std::cout << "Type 'reconnect' to try again, or 'exit' to quit.\n" << std::endl;
    }

    // 3. 启动接收线程
    std::thread receiver_thread(receive_handler);

    // 4. 主循环 - 处理用户输入
    std::string line;
    while (g_is_running) {
        // 显示输入提示符
        if (g_is_connected) {
            std::cout << g_username << " > " << std::flush;
        } else {
            std::cout << "[Disconnected] > " << std::flush;
        }
        
        std::getline(std::cin, line);

        if (!g_is_running) {
            break;
        }

        // 退出命令
        if (line == "exit") {
            std::cout << "[SYSTEM] Exiting..." << std::endl;
            g_is_running = false;
            break;
        }

        // 重连命令
        if (line == "reconnect") {
            if (g_is_connected) {
                std::cout << "[SYSTEM] Already connected to server." << std::endl;
                continue;
            }
            
            std::cout << "[SYSTEM] Trying to reconnect..." << std::endl;
            
            if (try_connect()) {
                // 重连成功，继续
                continue;
            } else {
                std::cout << "[SYSTEM] Reconnection failed. Try again later." << std::endl;
                continue;
            }
        }

        // 未连接状态下的其他输入
        if (!g_is_connected) {
            std::cout << "[SYSTEM] Not connected to server." << std::endl;
            std::cout << "[SYSTEM] Use 'reconnect' to connect, or 'exit' to quit." << std::endl;
            continue;
        }

        // 跳过空消息
        if (line.empty()) {
            continue;
        }


        // 发送消息到服务器
        line += "\n";
        
        int current_socket = g_client_socket.load();
        if (current_socket < 0) {
            std::cout << "[ERROR] Invalid socket." << std::endl;
            continue;
        }

        int sent = send(current_socket, line.c_str(), line.length(), 0);
        if (sent < 0) {
            std::cout << "[ERROR] Send failed. Connection may be lost." << std::endl;
            g_is_connected = false;
            
            close(current_socket);
            g_client_socket = -1;
        }
    }

    // 5. 清理
    g_is_connected = false;
    
    int current_socket = g_client_socket.load();
    if (current_socket >= 0) {
        shutdown(current_socket, SHUT_RDWR);
        close(current_socket);
    }
    
    if (receiver_thread.joinable()) {
        receiver_thread.join();
    }
    
    std::cout << "[SYSTEM] Disconnected." << std::endl;
    
    return 0;
}