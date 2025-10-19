
#include <netinet/in.h>
#include <sys/stat.h>
#include <sys/uio.h>

#include <map>
#include <string>
#include <mutex>

using namespace std;

#include <mysql/mysql.h>

#include "sql_connection_pool.hpp"
#include "list_timer.hpp"
#include "log.hpp"

#ifndef HTTP_CONN_HPP
#define HTTP_CONN_HPP

namespace tulun
{
    static const int SLEN = 128;
    static const int FILENAME_LEN = 256;//用于存储客户端请求的本地文件完整路径
    static const int READ_BUFFER_SIZE = 1024 * 2;
    static const int WRITE_BUFFER_SIZE = 1024;

    class http_conn
    {
    public:
        enum METHOD // 方法
        {
            GET = 0, // 从服务器获取资源
            POST,    // 向服务器提交数据，通常用于创建新的资源或者更新部分资源
            HEAD,    // HEAD 方法与 GET 方法类似，但是服务器在响应 HEAD 请求时只返回响应头，而不返回响应体。
            PUT,     // PUT 方法用于向服务器上传资源
            DELETE,  // 用于请求服务器删除指定的资源
            TRACE,   // TRACE 方法用于回显服务器收到的请求，主要用于调试和测试
            OPTIONS, // 获取服务器支持的请求方法和其他相关信息
            CONNECT, // 主要用于建立与服务器的隧道连接，通常用于通过代理服务器访问 HTTPS 网站
            PATCH    // 方法用于对资源进行部分更新
        };
        std::string getMethod(METHOD method) const
        {
            std::string strmethod;
            switch(method)
            {
                case GET:     strmethod = " GET 从服务器获取资源"; break;
                case POST:    strmethod = " POST 向服务器提交数据，通常用于创建新的资源或者更新部分资源"; break;
                case HEAD:    strmethod = " HEAD 方法与 GET 方法类似，但是服务器在响应 HEAD 请求时只返回响应头，而不返回响应体"; break;
                case PUT:     strmethod = " PUT 方法用于向服务器上传资源"; break;
                case DELETE:  strmethod = " DELETE 用于请求服务器删除指定的资源"; break;
                case TRACE:   strmethod = " TRACE 方法用于回显服务器收到的请求，主要用于调试和测试"; break;
                case OPTIONS: strmethod = " OPTIONS 获取服务器支持的请求方法和其他相关信息"; break;
                case CONNECT: strmethod = " CONNECT 主要用于建立与服务器的隧道连接，通常用于通过代理服务器访问 HTTPS 网站"; break;
                case PATCH:   strmethod = " PATCH 方法用于对资源进行部分更新"; break;
            }
            return strmethod;
        }
        enum CHECK_STATE // 检查状态
        {
            CHECK_STATE_REQUESTLINE = 0, // 请求行 
            CHECK_STATE_HEADER,          // 请求标头字段
            CHECK_STATE_CONTENT          // 主题主要内容
        };
        std::string getCheckState(CHECK_STATE state) const 
        {
            std::string strstate ;
            switch(state)
            {
                case CHECK_STATE_REQUESTLINE: strstate = "CHECK_STATE_REQUESTLINE  请求"; break;
                case CHECK_STATE_HEADER: strstate = "CHECK_STATE_HEADER 标头";break;
                case CHECK_STATE_CONTENT: strstate = "CHECK_STATE_CONTENT 主题"; break;
            }
            return strstate;
        }
        enum HTTP_CODE // 编码
        {
            
            NO_REQUEST,        // 没有接收到有效的 HTTP 请求
            GET_REQUEST,       // 表示成功接收到一个 GET 类型的 HTTP 请求
            BAD_REQUEST,       // 客户端发送的 HTTP 请求格式不正确或者不符合 HTTP 协议规范，服务器无法理解该请求
            NO_RESOURCE,       // 客户端请求的资源在服务器上不存在
            FORBIDDEN_REQUEST, // 表示客户端虽然请求的资源存在，但是客户端没有权限访问该资源
            FILE_REQUEST,      // 请求的是一个文件资源
            INTERNAL_ERROR,    // 服务器在处理请求的过程中发生了内部错误，无法完成请求的处理
            CLOSED_CONNECTION  // 客户端与服务器之间的连接已经关闭
        };
        std::string Get_HTTPCODE(HTTP_CODE code) const
        {
            std::string strcode;
            switch(code)
            {
                case NO_REQUEST: strcode = "NO_REQUEST 没有接收到有效的 HTTP 请求"; break;
                case GET_REQUEST: strcode = "GET_REQUEST 成功接收到一个 GET 类型的 HTTP 请求"; break;
                case BAD_REQUEST: strcode = "BAD_REQUEST 客户端发送的 HTTP 请求格式不正确或者不符合 HTTP 协议规范，服务器无法理解该请求";break;
                case NO_RESOURCE: strcode ="NO_RESOURCE 客户端请求的资源在服务器上不存在"; break;
                case FORBIDDEN_REQUEST: strcode = "FORBIDDEN_REQUEST 客户端虽然请求的资源存在，但是客户端没有权限访问该资源"; break;
                case FILE_REQUEST: strcode = "FILE_REQUEST 请求的是一个文件资源"; break;
                case INTERNAL_ERROR: strcode = "INTERNAL_ERROR 服务器在处理请求的过程中发生了内部错误，无法完成请求的处理"; break;
                case CLOSED_CONNECTION: strcode = "CLOSED_CONNECTION 客户端与服务器之间的连接已经关闭"; break;
            }
            return strcode;
        }

        enum LINE_STATUS //行解析的状态
        {
            LINE_OK = 0,
            LINE_BAD, // 坏的
            LINE_OPEN // 当前读取的缓冲区数据不完整
        };

    private:
        int m_sockfd;//存储当前 HTTP 连接对应的套接字文件描述符，用于与客户端进行数据读写操作。
        struct sockaddr_in m_address;
        char m_read_buf[READ_BUFFER_SIZE];
        int m_read_idx;
        int m_checked_idx;
        int m_start_line;

        char m_write_buf[WRITE_BUFFER_SIZE];
        int m_write_idx;
        enum CHECK_STATE m_check_state;

        enum METHOD m_method;
        char m_real_file[FILENAME_LEN];
        char *m_url;//指向请求行中解析出的 URL 字符串（如 /index.html）
        char *m_version;//Http 版本
        char *m_host;//服务器域名和端口
        int m_content_length; //记录请求体的长度（从 Content-Length 头字段获取），用于判断请求体是否完整接收。
        bool m_linger;//优雅关闭
        char *m_file_address;//过 mmap 映射到内存的本地文件地址，用于高效读取文件内容并发送给客户端。
        struct stat m_file_stat;//存储请求文件的状态信息
        struct iovec m_iv[2];//
        int m_iv_count;

        int cgi;             // 是否启用的POST
        char *m_string;      ////存储请求头数据
        int bytes_to_send;   // 要发送的字节
        int bytes_have_send; // 字节已发送
        char * doc_root; 

        std::map<std::string, std::string> m_users;
        int m_TRIGMode;//记录连接的触发模式（LT 或 ET），用于控制 epoll 事件的处理方式。
        int m_close_log;//标记是否关闭日志输出（0 表示开启，1 表示关闭）。

        char sql_user[SLEN];
        char sql_passwd[SLEN];
        char sql_name[SLEN];

    private:
        void init();
        HTTP_CODE process_read();
        bool process_write(enum HTTP_CODE ret);

        HTTP_CODE parse_request_line(char *text); // 解析请求行
        HTTP_CODE parse_headers(char *text);      // 解析标头
        HTTP_CODE parse_content(char *text);      // 解析内容
        HTTP_CODE do_request();                   // 执行请求

        char * get_line()  { return m_read_buf + m_start_line; }
        enum LINE_STATUS parse_line();
        void unmap();

        bool add_response(const char *format, ...);          // 添加响应
        bool add_content(const char *content);              // 添加内容
        bool add_status_line(int status, const char *title); // 添加状态行
        bool add_headers(int content_length);                // 添加标题
        bool add_content_type();                             // 添加内容类型
        bool add_content_length(int content_length);         // 添加内容长度
        bool add_linger();
        bool add_blank_line(); // 添加空白行
    public:
        static int m_epollfd;
        static int m_user_count;
        MYSQL *mysql;
        int m_state; // 读为0, 写为1
    public:
        void init(int sockfd, const struct sockaddr_in &addr, char *, int, int, const string &user, const string &passwd, const std::string &sqlname);
        void close_conn(bool real_close = true); 
        void process();
        bool read_once();
        bool write();
        struct sockaddr_in *get_address() { return &m_address; }
        void initmysql_result(tulun::connection_pool *connpool);
        int timer_flag;//标记当前连接是否需要被定时器处理（如超时关闭）
        int improv;//标记连接是否已被处理（改善 / 优化状态），通常用于避免重复处理或确认处理完成。
    };
} // namespace tulun

#endif

/*
HTTP METHOD:
HTTP 请求方法，各自具备独特的用途和功能，以下是对各个枚举常量意义的详细阐释：
1. GET
含义：GET 方法主要用于从服务器获取资源。当客户端发起一个 GET 请求时，它是在请求服务器返回指定资源的表示形式。
应用场景：在浏览器中访问网页时，浏览器会发送 GET 请求以获取 HTML、CSS、JavaScript 文件以及图片等资源。例如，当你在浏览器地址栏输入 https://example.com 并回车，浏览器就会向 example.com 服务器发送一个 GET 请求，请求获取该网站的主页内容。
特点：GET 请求通常是幂等的，也就是说，多次发送相同的 GET 请求所产生的效果与发送一次的效果相同，且不会对服务器上的资源造成修改。
2. POST
含义：POST 方法用于向服务器提交数据，通常用于创建新的资源或者更新部分资源。
应用场景：在网页上填写表单并提交时，浏览器会使用 POST 请求将表单数据发送到服务器。例如，在注册新用户时，用户填写的用户名、密码、邮箱等信息会通过 POST 请求发送给服务器进行处理。
特点：POST 请求不是幂等的，因为每次发送相同的 POST 请求可能会在服务器上创建新的资源或对资源进行不同的修改。
3. HEAD
含义：HEAD 方法与 GET 方法类似，但是服务器在响应 HEAD 请求时只返回响应头，而不返回响应体。
应用场景：常用于在不获取资源内容的情况下，检查资源的元信息，如资源的修改时间、内容类型、大小等。例如，在下载大文件之前，可以先发送一个 HEAD 请求，获取文件的大小和修改时间，以决定是否需要下载该文件。
特点：HEAD 请求是幂等的，不会对服务器资源进行修改。
4. PUT
含义：PUT 方法用于向服务器上传资源，通常用于更新已存在的资源。如果指定的资源不存在，服务器可能会创建该资源。
应用场景：在更新数据库中的记录或者替换文件时，可以使用 PUT 请求。例如，将一个新的配置文件上传到服务器，替换原有的配置文件。
特点：PUT 请求是幂等的，多次发送相同的 PUT 请求会产生相同的效果。
5. DELETE
含义：DELETE 方法用于请求服务器删除指定的资源。
应用场景：在删除用户账户、文件或者数据库记录时，可以使用 DELETE 请求。例如，在一个用户管理系统中，管理员可以发送 DELETE 请求来删除某个用户的账户信息。
特点：DELETE 请求是幂等的，多次发送相同的 DELETE 请求，只要资源存在，最终结果都是该资源被删除。
6. TRACE
含义：TRACE 方法用于回显服务器收到的请求，主要用于调试和测试。
应用场景：客户端可以使用 TRACE 请求来检查请求在传输过程中是否被修改，以及中间代理服务器对请求的处理情况。
特点：由于 TRACE 请求可能会泄露敏感信息，存在一定的安全风险，因此在实际应用中使用较少。
7. OPTIONS
含义：OPTIONS 方法用于获取服务器支持的请求方法和其他相关信息。
应用场景：在进行跨域请求时，浏览器会先发送一个 OPTIONS 请求（预检请求），以检查服务器是否允许该跨域请求。服务器会返回支持的请求方法、允许的请求头、允许的跨域源等信息。
特点：OPTIONS 请求是幂等的，不会对服务器资源进行修改。
8. CONNECT
含义：CONNECT 方法主要用于建立与服务器的隧道连接，通常用于通过代理服务器访问 HTTPS 网站。
应用场景：当客户端需要通过代理服务器访问一个 HTTPS 网站时，会使用 CONNECT 请求与代理服务器建立隧道连接，然后通过该隧道与目标服务器进行安全通信。
特点：CONNECT 请求主要用于建立连接，本身不涉及对资源的操作。
9. PATCH
含义：PATCH 方法用于对资源进行部分更新，与 PUT 方法不同，PUT 通常是替换整个资源，而 PATCH 只更新资源的部分属性。
应用场景：在更新用户信息时，如果只需要更新用户的某个字段（如邮箱地址），可以使用 PATCH 请求，而不需要将整个用户信息重新发送给服务器。
特点：PATCH 请求通常不是幂等的，因为每次部分更新可能会对资源产生不同的影响。

状态码:
1. NO_REQUEST
含义：表示目前没有接收到有效的 HTTP 请求。可能是客户端尚未发送请求，或者请求还在传输过程中未被完整接收。
应用场景：在服务器程序中，当开始监听客户端连接并处理请求时，初始状态可以标记为 NO_REQUEST，等待客户端发送请求。例如，在一个基于网络套接字的 HTTP 服务器中，在等待客户端数据时，服务器会处于 NO_REQUEST 状态。
2. GET_REQUEST
含义：表示成功接收到一个 GET 类型的 HTTP 请求。GET 请求是客户端向服务器请求获取资源的常见方式。
应用场景：当服务器解析客户端请求的方法字段为 GET 时，将状态标记为 GET_REQUEST，随后可以根据请求的 URI 去查找并返回相应的资源。比如，浏览器访问网页时会发送 GET 请求，服务器接收到后就会进入这个状态进行后续处理。
3. BAD_REQUEST
含义：表示客户端发送的 HTTP 请求格式不正确或者不符合 HTTP 协议规范，服务器无法理解该请求。
应用场景：可能是请求头格式错误、请求方法不支持、请求 URI 格式有误等情况。例如，客户端发送的请求中缺少必要的请求头字段，或者使用了一个不存在的 HTTP 请求方法，服务器会将处理状态标记为 BAD_REQUEST，并通常会返回一个 400 Bad Request 的 HTTP 响应给客户端。
4. NO_RESOURCE
含义：表示客户端请求的资源在服务器上不存在。
应用场景：当服务器根据客户端请求的 URI 去查找对应的资源，但是在指定的位置没有找到该资源时，会将状态标记为 NO_RESOURCE。此时，服务器一般会返回一个 404 Not Found 的 HTTP 响应，告知客户端请求的资源未找到。比如，用户在浏览器中输入了一个错误的网页地址，服务器就可能返回这个状态。
5. FORBIDDEN_REQUEST
含义：表示客户端虽然请求的资源存在，但是客户端没有权限访问该资源。
应用场景：可能是因为资源设置了访问权限，客户端没有提供有效的身份验证信息，或者客户端的 IP 地址被服务器屏蔽等原因。服务器会将状态标记为 FORBIDDEN_REQUEST，并返回一个 403 Forbidden 的 HTTP 响应。例如，某些网站的管理页面只允许特定用户访问，普通用户访问时就会收到这个状态。
6. FILE_REQUEST
含义：表示客户端请求的是一个文件资源。服务器可以根据这个状态进行文件读取和发送的操作。
应用场景：当客户端请求的 URI 指向一个文件，如图片、文档等，服务器识别到这是一个文件请求后，将状态标记为 FILE_REQUEST，然后会尝试打开并读取该文件，将文件内容作为响应发送给客户端。
7. INTERNAL_ERROR
含义：表示服务器在处理请求的过程中发生了内部错误，无法完成请求的处理。
应用场景：可能是服务器端代码出现了异常，如数据库连接失败、内存分配错误等。服务器会将状态标记为 INTERNAL_ERROR，并返回一个 500 Internal Server Error 的 HTTP 响应给客户端。
8. CLOSED_CONNECTION
含义：表示客户端与服务器之间的连接已经关闭。
应用场景：可能是客户端主动关闭了连接，或者服务器在处理请求过程中由于某些原因（如超时、错误处理等）关闭了连接。当连接关闭后，服务器可以清理相关的资源，并结束对该客户端请求的处理。


struct iovec 的定义
在 <sys/uio.h> 头文件中，struct iovec 的定义如下：
c
struct iovec {
    void  *iov_base;    // Starting address
    size_t iov_len;     // Number of bytes to transfer
};
iov_base：指向要进行读写操作的数据缓冲区的起始地址。
iov_len：表示缓冲区的长度，即要读写的字节数。
相关系统调用
struct iovec 主要和 readv 与 writev 这两个系统调用配合使用，它们的原型如下：
#include <sys/uio.h>

ssize_t readv(int fd, const struct iovec *iov, int iovcnt);
ssize_t writev(int fd, const struct iovec *iov, int iovcnt);
fd：文件描述符，代表要进行读写操作的文件或设备。
iov：指向 struct iovec 数组的指针。
iovcnt：数组中 struct iovec 元素的数量。
示例代码
下面是一个简单的使用 struct iovec 和 writev 函数的示例：
include <stdio.h>
#include <sys/uio.h>
#include <unistd.h>

int main() {
    char part1[] = "Hello, ";
    char part2[] = "World!";

    struct iovec iov[2];
    iov[0].iov_base = part1;
    iov[0].iov_len = sizeof(part1) - 1;
    iov[1].iov_base = part2;
    iov[1].iov_len = sizeof(part2) - 1;

    ssize_t nwritten = writev(STDOUT_FILENO, iov, 2);
    if (nwritten == -1) {
        perror("writev");
        return 1;
    }

    printf("\nTotal bytes written: %zd\n", nwritten);
    return 0;
}

在这个示例中，我们定义了两个字符数组 part1 和 part2，并使用 struct iovec 数组 iov 来描述这两个缓冲区。然后使用 writev 函数将这两个缓冲区的数据一次性写入标准输出。

#define BUFFER_SIZE 10

int main() {
    // 定义两个缓冲区
    char buffer1[BUFFER_SIZE];
    char buffer2[BUFFER_SIZE];

    // 初始化 iovec 结构体数组
    struct iovec iov[2];
    iov[0].iov_base = buffer1;
    iov[0].iov_len = sizeof(buffer1);
    iov[1].iov_base = buffer2;
    iov[1].iov_len = sizeof(buffer2);

    // 使用 readv 函数从标准输入读取数据
    ssize_t nread = readv(STDIN_FILENO, iov, 2);
    if (nread == -1) {
        perror("readv");
        return 1;
    }

    // 输出读取到的数据
    printf("Read %zd bytes in total.\n", nread);
    printf("Data in buffer1: %.*s\n", (int)nread > BUFFER_SIZE? BUFFER_SIZE : (int)nread, buffer1);
    if (nread > BUFFER_SIZE) {
        printf("Data in buffer2: %.*s\n", (int)(nread - BUFFER_SIZE), buffer2);
    }

    return 0;
}

*/