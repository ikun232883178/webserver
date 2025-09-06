
#include <iostream>
#include <fstream>
#include <vector>
#include <unordered_map>
#include <thread>
#include <atomic>
#include <sys/epoll.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <unistd.h>
#include <cstring>
#include <fcntl.h>
#include <zlib.h> // 用于压缩校验

#pragma pack(push, 1)
struct PacketHeader {
    uint32_t magic = 0xA55A0001;
    uint8_t  version = 1;
    uint8_t  type;
    uint16_t seq;
    uint32_t checksum; // CRC32校验
    uint64_t timestamp;
    uint32_t data_len;
};
#pragma pack(pop)

#define MAX_EVENTS 1024
#define BUFFER_SIZE 1024 * 1024 // 1MB
#define PORT 8080
#define MAX_RETRY 3

class FileServer {
public:
    FileServer() : server_fd(0), epoll_fd(0), running(false) {}

    ~FileServer() {
        if (running) stop();
    }

    void start() {
        create_socket();
        enable_epoll();
        running = true;
        worker_thread = std::thread(&FileServer::event_loop, this);
    }

    void stop() {
        running = false;
        close(server_fd);
        close(epoll_fd);
    }

private:
    int server_fd, epoll_fd;
    std::atomic<bool> running;
    std::thread worker_thread;
    std::unordered_map<int, std::string> client_files;
    std::unordered_map<int, uint64_t> client_offsets;

    void create_socket() {
        struct sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = INADDR_ANY;
        addr.sin_port = htons(PORT);

        server_fd = socket(AF_INET, SOCK_STREAM, 0);
        if (server_fd < 0) throw std::runtime_error("Socket creation failed");

        setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, &addr, sizeof(addr));
        bind(server_fd, (struct sockaddr*)&addr, sizeof(addr));
        listen(server_fd, SOMAXCONN);
    }

    void enable_epoll() {
        epoll_fd = epoll_create1(0);
        struct epoll_event ev{};
        ev.events = EPOLLIN;
        ev.data.fd = server_fd;
        epoll_ctl(epoll_fd, EPOLL_CTL_ADD, server_fd, &ev);
    }

    void event_loop() {
        struct epoll_event events[MAX_EVENTS];
        char buffer[BUFFER_SIZE];

        while (running) {
            int nfds = epoll_wait(epoll_fd, events, MAX_EVENTS, 5000);
            for (int i = 0; i < nfds; ++i) {
                if (events[i].data.fd == server_fd) {
                    handle_accept();
                } else {
                    handle_client(events[i].data.fd, buffer);
                }
            }
        }
    }

    void handle_accept() {
        struct sockaddr_in client_addr{};
        socklen_t addr_len = sizeof(client_addr);
        int client_fd = accept(server_fd, (struct sockaddr*)&client_addr, &addr_len);
        
        if (client_fd < 0) return;
        
        // 设置非阻塞
        int flags = fcntl(client_fd, F_GETFL, 0);
        fcntl(client_fd, F_SETFL, flags | O_NONBLOCK);

        struct epoll_event ev{};
        ev.events = EPOLLIN | EPOLLET;
        ev.data.fd = client_fd;
        epoll_ctl(epoll_fd, EPOLL_CTL_ADD, client_fd, &ev);
    }

    void handle_client(int client_fd, char* buffer) {
        int bytes = recv(client_fd, buffer, BUFFER_SIZE, 0);
        
        if (bytes <= 0) {
            close(client_fd);
            return;
        }

        PacketHeader* hdr = (PacketHeader*)buffer;
        if (hdr->magic != 0xA55A0001) {
            send_error(client_fd, "Invalid magic number");
            return;
        }

        switch(hdr->type) {
            case 0x02: // FILE_INFO
                handle_file_info(client_fd, hdr);
                break;
            case 0x03: // DATA_CHUNK
                handle_data_chunk(client_fd, hdr);
                break;
        }
    }

    void handle_file_info(int client_fd, PacketHeader* hdr) {
        std::string file_path = "/received_files/" + std::string((char*)hdr + 1, hdr->data_len);
        client_files[client_fd] = file_path;
        client_offsets[client_fd] = 0;

        // 发送ACK
        PacketHeader ack_hdr{};
        ack_hdr.type = 0x04;
        ack_hdr.seq = hdr->seq;
        send_packet(client_fd, &ack_hdr);
    }

    void handle_data_chunk(int client_fd, PacketHeader* hdr) {
        std::ofstream& file = get_file(client_fd);
        off_t offset = hdr->seq * BUFFER_SIZE;

        // 校验数据
        if (verify_checksum(hdr)) {
            file.write((char*)hdr + 1, hdr->data_len);
            client_offsets[client_fd] += hdr->data_len;

            // 发送ACK
            PacketHeader ack_hdr{};
            ack_hdr.type = 0x04;
            ack_hdr.seq = hdr->seq;
            send_packet(client_fd, &ack_hdr);
        } else {
            send_error(client_fd, "Checksum mismatch");
        }
    }

    std::ofstream& get_file(int client_fd) {
        std::string path = client_files[client_fd];
        static std::unordered_map<int, std::ofstream> files;
        if (!files.count(client_fd)) {
            files[client_fd].open(path, std::ios::binary | std::ios::app);
        }
        return files[client_fd];
    }

    void send_packet(int fd, PacketHeader* hdr) {
        hdr->checksum = crc32(0, (Bytef*)hdr + 4, sizeof(PacketHeader) - 4);
        send(fd, hdr, sizeof(PacketHeader), 0);
    }

    void send_error(int fd, const std::string& msg) {
        PacketHeader hdr{};
        hdr.type = 0x05;
        hdr.data_len = msg.size();
        send(fd, &hdr, sizeof(hdr), 0);
        send(fd, msg.c_str(), msg.size(), 0);
    }

    uint32_t crc32(uint32_t crc, const Bytef* buf, uInt len) {
        static const uint32_t table[] = {
            0x00000000, 0x77073096, 0xee0e612c, 0x990951ba,
            // ... 完整CRC表（此处需填充完整256项）
        };
        crc ^= ~0U;
        for (uInt i = 0; i < len; ++i) {
            crc = (crc >> 8) ^ table[(buf[i] ^ crc) & 0xff];
        }
        return crc ^ ~0U;
    }

    bool verify_checksum(PacketHeader* hdr) {
        uint32_t calc = crc32(0, (Bytef*)hdr + 4, hdr->data_len + 12);
        return calc == hdr->checksum;
    }
};

int main(int argc, char** argv) {
    try {
        FileServer server;
        server.start();
        std::cout << "Server started on port " << PORT << "\n";
        std::cin.get();
        server.stop();
    } catch (const std::exception& e) {
        std::cerr << "Error: " << e.what() << "\n";
        return 1;
    }
    return 0;
}