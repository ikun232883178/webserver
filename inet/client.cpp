
#include <iostream>
#include <fstream>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <zlib.h>
#include <string.h>


#define MAX_EVENTS 1024
#define BUFFER_SIZE 1024 * 1024 // 1MB
#define PORT 8080
#define MAX_RETRY 3

#pragma pack(push, 1)
struct PacketHeader 
{
    uint32_t magic = 0xA55A0001;
    uint8_t  version = 1;
    uint8_t  type;
    uint16_t seq;
    uint32_t checksum; // CRC32校验
    uint64_t timestamp;
    uint32_t data_len;
};
#pragma pack(pop)

class FileClient {
public:
    FileClient(const std::string& server_ip) : server_ip(server_ip), sock(0) {}

    void transfer_file(const std::string& file_path) {
        create_socket();
        send_handshake();
        send_file_info(file_path);
        send_file_data(file_path);
    }

private:
    std::string server_ip;
    int sock;

    void create_socket() {
        sock = socket(AF_INET, SOCK_STREAM, 0);
        struct sockaddr_in server_addr{};
        server_addr.sin_family = AF_INET;
        server_addr.sin_port = htons(8080);
        inet_pton(AF_INET, server_ip.c_str(), &server_addr.sin_addr);

        if (connect(sock, (struct sockaddr*)&server_addr, sizeof(server_addr)) < 0) {
            throw std::runtime_error("Connection failed");
        }
    }

    void send_handshake() {
        PacketHeader hdr{};
        hdr.type = 0x01;
        send(sock, &hdr, sizeof(hdr), 0);
    }

    void send_file_info(const std::string& file_path) {
        std::ifstream file(file_path, std::ios::binary | std::ios::ate);
        size_t file_size = file.tellg();
        std::string file_name = file_path.substr(file_path.find_last_of('/') + 1);

        std::string info_data = file_name + "\0" + std::to_string(file_size);
        PacketHeader hdr{};
        hdr.type = 0x02;
        hdr.data_len = info_data.size();
        send(sock, &hdr, sizeof(hdr), 0);
        send(sock, info_data.c_str(), hdr.data_len, 0);
    }

    void send_file_data(const std::string& file_path) {
        std::ifstream file(file_path, std::ios::binary);
        char buffer[BUFFER_SIZE];
        size_t bytes_read;

        while ((bytes_read = file.readsome(buffer, BUFFER_SIZE)) > 0) {
            PacketHeader hdr{};
            hdr.type = 0x03;
            hdr.seq = 0; // 简化实现，实际需维护序列号
            hdr.data_len = bytes_read;
            
            // 填充数据并计算校验和
            memcpy(buffer + sizeof(hdr), buffer, bytes_read);
            hdr.checksum = crc32(0, (Bytef*)&hdr + 4, bytes_read + 12);
            
            send(sock, buffer, sizeof(hdr) + bytes_read, 0);
        }
    }
};

int main(int argc, char** argv) {
    if (argc < 3) {
        std::cerr << "Usage: " << argv<<"[0<<  <server_ip> <file_path>\n";
        return 1;
    }

    try {
        FileClient client(argv[1]);
        client.transfer_file(argv[2]);
        std::cout << "File transfer completed\n";
    } catch (const std::exception& e) {
        std::cerr << "Error: " << e.what() << "\n";
        return 1;
    }
    return 0;
}