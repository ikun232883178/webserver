#include <netinet/in.h> // struct sockaddr_in
#include <arpa/inet.h>  // htons inet_pton ,inet_ntoa;
#include <netdb.h>      // struct hosten;
#include <sys/socket.h> // socket connect

#include <string.h>

#include"Logger.hpp"

int Socket(const char *host, int clientPort)
{
    LOG_TRACE<<"host: "<<host;
    LOG_TRACE<<"clientPort: "<<clientPort;
    int sock = -1;
    unsigned int inaddr = 0;
    // unsigned long inaddr = 0;
    struct sockaddr_in addr = {0};
    struct hostent *hp = nullptr;

    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;

    inaddr = inet_addr(host);
    if (inaddr != INADDR_NONE)
    {
        addr.sin_addr.s_addr = inaddr;
    }
    else
    {
        hp = gethostbyname(host);
        if (nullptr == hp)
        {
            return sock;
        }
        else
        {
            memcpy(&addr.sin_addr, hp->h_addr_list[0], hp->h_length);
            // memcpy(&addr.sin_addr,hp->h_addr,hp->h_length);
        }
    }
    addr.sin_port = htons(clientPort);

    sock = socket(AF_INET, SOCK_STREAM, 0);
    if (sock < 0)
    {
        return sock;
    }
    if (connect(sock, (struct sockaddr *)&addr, sizeof(addr)) < 0)
    {
        return -1;
    }
    return sock;
}



/*
struct hostent
{
    char  *h_name;            // 主机的官方名称
    char **h_aliases;         // 主机别名列表
    int    h_addrtype;        // 地址类型，通常是 AF_INET
    int    h_length;          // 地址长度，对于 IPv4 是 4 字节
    char **h_addr_list;       // 以网络字节序表示的 IPv4 地址列表
};
#define h_addr h_addr_list[0] // 为了向后兼容，指向第一个地址的宏
 gethostbyname()、gethostbyaddr() 这类用于网络数据库操作的函数

 inet_addr()用于将点分十进制表示的 IPv4 地址转换为网络字节序的 32 位整数。
 以下是对该函数的详细解析：
1. 函数原型与头文件
#include <arpa/inet.h>

in_addr_t inet_addr(const char *cp);

返回值：成功时返回网络字节序的 in_addr_t 类型（通常是 uint32_t），
失败时返回 INADDR_NONE（即 0xFFFFFFFF）。
*/