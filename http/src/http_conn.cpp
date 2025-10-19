
#include <string.h>

#include <sys/mman.h>
#include <fcntl.h>
#include <sys/epoll.h>
#include "Logger.hpp"
#include "http_conn.hpp"

#include <mysql/mysql.h>

#include <fstream>
#include <map>
#include <string>
#include <mutex>
using namespace std;

// 定义http响应的一些状态信息
const char *ok_200_title = "OK";
// 错误请求
const char *error_400_title = "Bad Request";
// 您的请求语法错误或本质上无法满足
const char *error_400_form = "Your request has bad syntax or is inherently impossible to staisfy.\n";
// 禁止
const char *error_403_title = "Forbidden";
// 您没有从该服务器获取文件的权限
const char *error_403_form = "You do not have permission to get file form this server.\n";
// 未找到
const char *error_404_title = "Not Found";
// 在此服务器上找不到请求的文件
const char *error_404_form = "The requested file was not found on this server.\n";
// 内部错误
const char *error_500_title = "Internal Error";
// 服务请求文件时出现异常问题
const char *error_500_form = "There was an unusual problem serving the request file.\n";

namespace tulun
{
    std::mutex m_lock;
    std::map<std::string, std::string> users;

    // 对文件描述符设置非阻塞
    int setnonblocking(int fd)
    {
        int old_option = fcntl(fd, F_GETFL);
        int new_option = old_option | O_NONBLOCK;
        fcntl(fd, F_SETFL, new_option);
        return old_option;
    }
    // 将内核事件表注册读事件，ET模式，选择开启EPOLLONESHOT // trigger 触发器
    void addfd(int epollfd, int fd, bool one_shot, int TRIGMode)
    {
        LOG_INFO << "epollfd: " << epollfd << " fd: " << fd << " one_shot: " << one_shot << " TRIGMode: " << TRIGMode;
        struct epoll_event event;
        event.data.fd = fd;
        if (1 == TRIGMode)
        {
            event.events = EPOLLIN | EPOLLET | EPOLLRDHUP;
        }
        else
        {
            event.events = EPOLLIN | EPOLLRDHUP;
        }
        if (one_shot)
        {
            event.events |= EPOLLONESHOT;
        }
        LOG_TRACE << "call  epoll_ctl(epollfd, EPOLL_CTL_ADD, fd, &event)";
        epoll_ctl(epollfd, EPOLL_CTL_ADD, fd, &event);
        setnonblocking(fd);
    }
    // 从内核事件表删除描述符
    void removefd(int epollfd, int fd)
    {
        epoll_ctl(epollfd, EPOLL_CTL_DEL, fd, 0);
        close(fd);
    }
    // 将事件重置为EPOLLONESHOT
    void modfd(int epollfd, int fd, int ev, int TRIGMode)
    {
        epoll_event event;
        event.data.fd = fd;

        if (1 == TRIGMode)
            event.events = ev | EPOLLET | EPOLLONESHOT | EPOLLRDHUP;
        else
            event.events = ev | EPOLLONESHOT | EPOLLRDHUP;

        epoll_ctl(epollfd, EPOLL_CTL_MOD, fd, &event);
    }
    int http_conn::m_user_count = 0;
    int http_conn::m_epollfd = -1;

    //
    void http_conn::initmysql_result(tulun::connection_pool *connpool)
    {
        // 先从连接池中取一个连接
        LOG_TRACE << " 先从连接池中取一个连接";
        MYSQL *mysql = nullptr;
        tulun::connectionRAII mysqlcon(&mysql, connpool);
        // 在user表中检索username，passwd数据，浏览器端输入
        //  mysql_query 查询执行成功，返回值为 0 查询执行失败，返回值为非零值
        if (mysql_query(mysql, "select username,passwd from user"))
        {
            LOG_ERROR << "select error :" << mysql_error(mysql);
        }
        // 从表中检索完整的结果集
        MYSQL_RES *result = mysql_store_result(mysql);
        // 返回结果集中的列数
        // int num_fields = mysql_num_fields(mysql);
        // 返回所有字段结构的数组
        // MYSQL_FIELD *fields = mysql_fetch_fields(result);
        // 从结果集中获取下一行，将对应的用户名和密码，存入map中
        while (MYSQL_ROW row = mysql_fetch_row(result))
        {
            std::string name(row[0]);
            std::string passwd(row[1]);
            LOG_INFO << "name: " << name << " passwd: " << passwd;
            users[name] = passwd;
        }
        mysql_free_result(result);
        result = nullptr;
        LOG_TRACE << "end";
    }

    // 关闭连接，关闭一个连接，客户总量减一
    void http_conn::close_conn(bool real_close)
    {
        if (real_close && (m_sockfd != -1))
        {
            removefd(m_epollfd, m_sockfd);
            m_sockfd = -1;
            m_user_count--;
        }
    }
    // 初始化连接,外部调用初始化套接字地址
    void http_conn::init(int sockfd, const struct sockaddr_in &addr, char *root, int TRIGMode,
                         int close_log, const string &user, const string &passwd, const std::string &sqlname)
    {
        m_sockfd = sockfd;
        m_address = addr;
        LOG_TRACE << "in addfd: m_sockfd: " << m_sockfd;
        addfd(m_epollfd, sockfd, true, m_TRIGMode);
        // 当浏览器出现连接重置时，可能是网站根目录出错或http响应格式出错或者访问的文件中内容完全为空
        doc_root = root;
        m_TRIGMode = TRIGMode;
        m_close_log = close_log;

        strcpy(sql_user, user.c_str());
        strcpy(sql_passwd, passwd.c_str());
        strcpy(sql_name, sqlname.c_str());

        init();
    }
    // 初始化新接受的连接
    // check_state默认为分析请求行状态
    void http_conn::init()
    {
        mysql = NULL;
        bytes_to_send = 0;
        bytes_have_send = 0;
        m_check_state = CHECK_STATE_REQUESTLINE;
        m_linger = false;//关闭优雅关闭
        m_method = GET;
        m_url = 0;
        m_version = 0;
        m_content_length = 0;
        m_host = 0;
        m_start_line = 0;
        m_checked_idx = 0;
        m_read_idx = 0;
        m_write_idx = 0;
        cgi = 0;
        m_state = 0;
        timer_flag = 0;
        improv = 0;

        memset(m_read_buf, 0, READ_BUFFER_SIZE);
        memset(m_write_buf, 0, WRITE_BUFFER_SIZE);
        memset(m_real_file, 0, FILENAME_LEN);
    }
    // 从状态机，用于分析出一行内容
    // 返回值为行的读取状态，有LINE_OK,LINE_BAD,LINE_OPEN
    http_conn::LINE_STATUS http_conn::parse_line()
    {
        LOG_TRACE << "in parse_line";

        char temp = '\0';
        LOG_TRACE << "m_checked_idx: " << m_checked_idx << " m_read_idx: " << m_read_idx;
        LOG_TRACE << "m_read_buf: " << m_read_buf;

        for (; m_checked_idx < m_read_idx; ++m_checked_idx)
        {
            temp = m_read_buf[m_checked_idx];
            //LOG_INFO << "m_checked_idx: " << m_checked_idx << " temp: " << static_cast<int>(temp) << " " << temp;
            if (temp == '\r')
            {
                LOG_TRACE << " if (temp == '\r')";
                LOG_TRACE << " if (m_read_buf[m_checked_idx + 1])" << static_cast<int>(m_read_buf[m_checked_idx + 1]);
                if ((m_checked_idx + 1) == m_read_idx)
                {
                    return LINE_OPEN;
                }
                else if (m_read_buf[m_checked_idx + 1] == '\n')
                {
                    m_read_buf[m_checked_idx++] = '\0';
                    m_read_buf[m_checked_idx++] = '\0';
                    LOG_TRACE << "ret LINE_OK: "<<m_read_buf;
                    return LINE_OK;
                }
            }
            else if (temp == '\n')
            {
                LOG_TRACE << "else if (temp == '\n') ";
                if (m_checked_idx > 1 && m_read_buf[m_checked_idx - 1] == '\r')
                {
                    m_read_buf[m_checked_idx - 1] = '\0';
                    m_read_buf[m_checked_idx++] = '\0';
                    return LINE_OK;
                }
                LOG_TRACE << "return LINE_BAD";
                return LINE_BAD;
            }
        }
        return LINE_OPEN;
    }

    // 循环读取客户数据，直到无数据可读或对方关闭连接
    // 非阻塞ET工作模式下，需要一次性将数据读完
    bool http_conn::read_once()
    {

        LOG_TRACE << "in read_once: m_read_idx: " << m_read_idx << " m_TRIGMode: " << m_TRIGMode;

        if (m_read_idx >= READ_BUFFER_SIZE)
        {
            return false;
        }
        int bytes_read = 0;
        // LT读取数据
        if (0 == m_TRIGMode)
        {
            LOG_TRACE << "0 == m_TRIGMODE  LT读取数据";
            bytes_read = recv(m_sockfd, m_read_buf + m_read_idx, READ_BUFFER_SIZE - m_read_idx, 0);
            LOG_INFO << "call recv: m_sockfd: " << m_sockfd;
            LOG_INFO << " bytes_read: " << bytes_read;
            LOG_INFO << "m_read_buf : " << m_read_buf;
            LOG_INFO << "m_read_idx: " << m_read_idx;
            LOG_INFO << "m_read_buf + m_read_idx : " << m_read_buf + m_read_idx;
            m_read_idx += bytes_read;
            if (bytes_read <= 0)
            {
                return false;
            }
            return true;
        }
        else
        {
            // ET读数据
            LOG_TRACE << "1 == m_TRIGMODE" << "  ET读数据 ";
            while (true)
            {
                bytes_read = recv(m_sockfd, m_read_buf + m_read_idx, READ_BUFFER_SIZE - m_read_idx, 0);
                if (bytes_read == -1)
                {
                    if (errno == EAGAIN || errno == EWOULDBLOCK)
                    {
                        break;
                    }
                    return false;
                }
                else if (bytes_read == 0)
                {
                    return false;
                }
                m_read_idx += bytes_read;
            }
            return true;
        }
    }
    // 解析http请求行，获得请求方法，目标url及http版本号
    http_conn::HTTP_CODE http_conn::parse_request_line(char *text)
    {
        LOG_TRACE << "text: " << text;

        m_url = strpbrk(text, " \t");
        LOG_INFO << "m_url: " << m_url;

        if (nullptr == m_url || *m_url == '\0')
        {
            return BAD_REQUEST;
        }
        *m_url++ = '\0';
        char *method = text;
        if (strcasecmp(method, "GET") == 0)
        {
            m_method = GET;
        }
        else if (strcasecmp(method, "POST") == 0)
        {
            m_method = POST;
            cgi = 1;
        }
        else
        {
            return BAD_REQUEST;
        }

        LOG_INFO << "m_method: " << m_method << " " << getMethod(m_method);

        m_url += strspn(m_url, " \t");//检索匹配连续的\t
        m_version = strpbrk(m_url, " \t");//查找从m_url开始后第一个\t的位置
        LOG_INFO << "m_version : " << m_version;
        if (nullptr == m_version)
        {
            return BAD_REQUEST;
        }

        *m_version++ = '\0';
        m_version += strspn(m_version, " \t");//可能不止一个\t，GET https://www.baidu.com/ HTTP/1.1
        LOG_INFO << "m_version: " << m_version;
        if (strcasecmp(m_version, "HTTP/1.1") != 0)
        {
            return BAD_REQUEST;
        }
        if (strncasecmp(m_url, "http://", 7) == 0)
        {
            m_url += 7;
            m_url = strchr(m_url, '/');
        }

        if (strncasecmp(m_url, "https://", 8) == 0)
        {
            m_url += 8;
            m_url = strchr(m_url, '/');
        }

        LOG_INFO << "m_version: " << m_version;

        // for(int i = 0;m_url[i] != '\0'; ++i)
        //   {
        //       printf("%d => %d => %c \n",i,m_url[i],m_url[i]);
        //   }
        if (nullptr == m_url || m_url[0] != '/')
        {
            return BAD_REQUEST;
        }

        // 当url为/时，显示判断界面
        if (strlen(m_url) == 1)
        {
            strcat(m_url, "judge.html");
        }

        LOG_INFO << "m_url : " << m_url;
        m_check_state = CHECK_STATE_HEADER;
        return NO_REQUEST;
        //return 
    }

    // 解析http请求的一个头部信息
    http_conn::HTTP_CODE http_conn::parse_headers(char *text)
    {
        if (text[0] == '\0')
        {
            if (m_content_length != 0) //
            {
                m_check_state = CHECK_STATE_CONTENT;
                LOG_INFO<<"m_check_state = CHECK_STATE_CONTENT";
                return NO_REQUEST;
            }
            return GET_REQUEST;
        }
        else if (strncasecmp(text, "Connection:", 11) == 0)
        {
            text += 11;
            text += strspn(text, " \t");
            if (strcasecmp(text, "keep-alive") == 0)
            {
                m_linger = true;
            }
        }
        else if (strncasecmp(text, "Content-length:", 15) == 0)
        {
            text += 15;
            text += strspn(text, " \t");
            m_content_length = atol(text);
        }
        else if (strncasecmp(text, "Host:", 5) == 0)
        {
            text += 5;
            text += strspn(text, " \t");
            m_host = text;
        }
        else
        {
            LOG_INFO << " oop!unknow header: " << text;
        }
        return NO_REQUEST;
    }
    // 判断http请求是否被完整读入
    http_conn::HTTP_CODE http_conn::parse_content(char *text)
    {
        if (m_read_idx >= (m_content_length + m_checked_idx))
        {
            text[m_content_length] = '\0';
            // POST请求中最后为输入的用户名和密码
            m_string = text;
            return GET_REQUEST;
        }
        return NO_REQUEST;
    }

    // 处理
    http_conn::HTTP_CODE http_conn::process_read()
    {
        LINE_STATUS line_status = LINE_OK;
        HTTP_CODE ret = NO_REQUEST;
        char *text = 0;
        LOG_TRACE << "in process_read: m_check_state: " << m_check_state << " line_status: " << line_status;

        while ((m_check_state == CHECK_STATE_CONTENT && line_status == LINE_OK) ||
               ((line_status = parse_line()) == LINE_OK))
        {
            text = get_line();
            m_start_line = m_checked_idx;
            LOG_TRACE << "while => pares_line : text: " << text;
            LOG_TRACE << "m_start_line: " << m_start_line;
            LOG_TRACE << "m_check_state: " << m_check_state << " " << getCheckState(m_check_state);
            switch (m_check_state)
            {
            case CHECK_STATE_REQUESTLINE:
            {
                ret = parse_request_line(text);
                LOG_INFO << "parse_request_line ret: " << static_cast<int>(ret) << " " << Get_HTTPCODE(ret);
                if (ret == BAD_REQUEST)
                {
                    return BAD_REQUEST;
                }
                break;
            }
            case CHECK_STATE_HEADER:
            {
                ret = parse_headers(text);
                LOG_INFO<<" parse_headers(text) text: "<<text<<" ret: "<<static_cast<int>(ret) << " " << Get_HTTPCODE(ret);
                if (ret == BAD_REQUEST)
                {
                    return BAD_REQUEST;
                }
                else if (ret == GET_REQUEST)
                {
                    return do_request();
                }
                break;
            }
            case CHECK_STATE_CONTENT:
            {
                ret = parse_content(text);
                if (ret == GET_REQUEST)
                {
                    return do_request();
                }
                line_status = LINE_OPEN;
                break;
            }
            default:
                return INTERNAL_ERROR;
            }
        }
        LOG_TRACE << " end http_conn::process_read ";
        return NO_REQUEST;
    }
    http_conn::HTTP_CODE http_conn::do_request()
    {
        strcpy(m_real_file, doc_root);
        int len = strlen(doc_root);
        const char *p = strrchr(m_url, '/');
        LOG_INFO<<"m_real_file: "<<m_real_file;
        LOG_INFO<<"m_url: "<<m_url;
        // 处理cgi
        if (cgi == 1 && (*(p + 1) == '2' || *(p + 1) == '3'))
        {

            // 根据标志判断是登录检测还是注册检测
            char flag = m_url[1];

            char *m_url_real = (char *)malloc(sizeof(char) * 200);
            strcpy(m_url_real, "/");
            strcat(m_url_real, m_url + 2);
            strncpy(m_real_file + len, m_url_real, FILENAME_LEN - len - 1);
            LOG_INFO<<"m_real_file: "<<m_real_file;
            free(m_url_real);

            // 将用户名和密码提取出来
            // user=123&passwd=123
            char name[100], password[100];
            int i;
            for (i = 5; m_string[i] != '&'; ++i)
                name[i - 5] = m_string[i];
            name[i - 5] = '\0';

            int j = 0;
            for (i = i + 10; m_string[i] != '\0'; ++i, ++j)
                password[j] = m_string[i];
            password[j] = '\0';

            if (*(p + 1) == '3')
            {
                // 如果是注册，先检测数据库中是否有重名的
                // 没有重名的，进行增加数据
                char *sql_insert = (char *)malloc(sizeof(char) * 200);
                strcpy(sql_insert, "INSERT INTO user(username, passwd) VALUES(");
                strcat(sql_insert, "'");
                strcat(sql_insert, name);
                strcat(sql_insert, "', '");
                strcat(sql_insert, password);
                strcat(sql_insert, "')");

                if (users.find(name) == users.end())
                {
                    m_lock.lock();
                    int res = mysql_query(mysql, sql_insert);
                    users.insert(pair<string, string>(name, password));
                    m_lock.unlock();

                    if (!res)
                        strcpy(m_url, "/log.html");
                    else
                        strcpy(m_url, "/registerError.html");
                }
                else
                    strcpy(m_url, "/registerError.html");
            }
            // 如果是登录，直接判断
            // 若浏览器端输入的用户名和密码在表中可以查找到，返回1，否则返回0
            else if (*(p + 1) == '2')
            {
                if (users.find(name) != users.end() && users[name] == password)
                    strcpy(m_url, "/welcome.html");
                else
                    strcpy(m_url, "/logError.html");
            }
        }

        LOG_INFO<<"p "<<p;
        if (*(p + 1) == '0')
        {
            char *m_url_real = (char *)malloc(sizeof(char) * 200);
            strcpy(m_url_real, "/register.html");
            strncpy(m_real_file + len, m_url_real, strlen(m_url_real));

            free(m_url_real);
        }
        else if (*(p + 1) == '1')
        {
            char *m_url_real = (char *)malloc(sizeof(char) * 200);
            strcpy(m_url_real, "/log.html");
            strncpy(m_real_file + len, m_url_real, strlen(m_url_real));

            free(m_url_real);
        }
        else if (*(p + 1) == '5')
        {
            char *m_url_real = (char *)malloc(sizeof(char) * 200);
            strcpy(m_url_real, "/picture.html");
            strncpy(m_real_file + len, m_url_real, strlen(m_url_real));

            free(m_url_real);
        }
        else if (*(p + 1) == '6')
        {
            char *m_url_real = (char *)malloc(sizeof(char) * 200);
            strcpy(m_url_real, "/video.html");
            strncpy(m_real_file + len, m_url_real, strlen(m_url_real));

            free(m_url_real);
        }
        else if (*(p + 1) == '7')
        {
            char *m_url_real = (char *)malloc(sizeof(char) * 200);
            strcpy(m_url_real, "/fans.html");
            strncpy(m_real_file + len, m_url_real, strlen(m_url_real));

            free(m_url_real);
        }
        else
            strncpy(m_real_file + len, m_url, FILENAME_LEN - len - 1);

        if (stat(m_real_file, &m_file_stat) < 0)//若 stat 调用失败（返回值 <0），说明文件不存在
            return NO_RESOURCE;//获取 m_real_file 对应的文件元信息（如是否存在、类型、权限等），存入 m_file_stat 结构体

        if (!(m_file_stat.st_mode & S_IROTH))//检查文件是否允许其他用户读取
            return FORBIDDEN_REQUEST;

        if (S_ISDIR(m_file_stat.st_mode))//用于判断文件是否为目录
            return BAD_REQUEST;

        LOG_INFO<<" int fd = open(m_real_file, O_RDONLY): "<<m_real_file;
        int fd = open(m_real_file, O_RDONLY);

        m_file_address = (char *)mmap(0, m_file_stat.st_size, PROT_READ, MAP_PRIVATE, fd, 0);
        LOG_INFO<<"m_file_address: "<<m_file_address;
        close(fd);
        LOG_TRACE<<" end: ";
        return FILE_REQUEST;
    }
    void http_conn::unmap()//释放通过 mmap 建立的内存映射关系，避免资源泄漏
    {
        if (m_file_address)
        {
            LOG_TRACE<<" call munmp: "<<m_file_address;
            munmap(m_file_address, m_file_stat.st_size);
            m_file_address = 0;
        }
    }
    bool http_conn::write()
    {
        int temp = 0;

        if (bytes_to_send == 0)
        {
            modfd(m_epollfd, m_sockfd, EPOLLIN, m_TRIGMode);
            init();
            return true;
        }

        while (1)
        {
            LOG_INFO << "types_to_send : " << bytes_to_send;
            LOG_INFO << "m_sockfd: " << m_sockfd;
            temp = writev(m_sockfd, m_iv, m_iv_count);
            LOG_INFO<<"temp: "<<temp;
            LOG_INFO<<"m_iv[0]: "<<(char*)(m_iv[0].iov_base)<<" "<<m_iv[0].iov_len;
            LOG_INFO<<"m_iv[1]: "<<(char*)(m_iv[1].iov_base)<<" "<<m_iv[1].iov_len;

            if (temp < 0)
            {
                if (errno == EAGAIN)
                {
                    modfd(m_epollfd, m_sockfd, EPOLLOUT, m_TRIGMode);
                    return true;
                }
                unmap();
                return false;
            }

            bytes_have_send += temp;
            bytes_to_send -= temp;
            if (bytes_have_send >= m_iv[0].iov_len)
            {
                m_iv[0].iov_len = 0;
                m_iv[1].iov_base = m_file_address + (bytes_have_send - m_write_idx);
                m_iv[1].iov_len = bytes_to_send;
            }
            else
            {
                m_iv[0].iov_base = m_write_buf + bytes_have_send;
                m_iv[0].iov_len = m_iv[0].iov_len - bytes_have_send;
            }

            if (bytes_to_send <= 0)
            {
                unmap();
                modfd(m_epollfd, m_sockfd, EPOLLIN, m_TRIGMode);

                if (m_linger)
                {
                    init();
                    return true;
                }
                else
                {
                    return false;
                }
            }
        }
    }
    //响应
    bool http_conn::add_response(const char *format, ...)
    {
        if (m_write_idx >= WRITE_BUFFER_SIZE)
        {
            return false;
        }
        va_list arg_list;
        va_start(arg_list, format);
        int len = vsnprintf(m_write_buf + m_write_idx, WRITE_BUFFER_SIZE - 1 - m_write_idx, format, arg_list);
        if (len >= (WRITE_BUFFER_SIZE - 1 - m_write_idx))
        {
            va_end(arg_list);
            return false;
        }
        m_write_idx += len;
        va_end(arg_list);

        LOG_INFO << "request: " << m_write_buf;

        return true;
    }
    bool http_conn::add_status_line(int status, const char *title)
    {
        return add_response("%s %d %s\r\n", "HTTP/1.1", status, title);
    }
    bool http_conn::add_headers(int content_len)
    {
        return add_content_length(content_len) && add_linger() && add_blank_line();
    }
    bool http_conn::add_content_length(int content_len)
    {
        return add_response("Content-Length:%d\r\n", content_len);
    }
    bool http_conn::add_content_type()
    {
        return add_response("Content-Type:%s\r\n", "text/html");
    }
    bool http_conn::add_linger()
    {
        return add_response("Connection:%s\r\n", (m_linger == true) ? "keep-alive" : "close");
    }
    bool http_conn::add_blank_line()
    {
        return add_response("%s", "\r\n");
    }
    bool http_conn::add_content(const char *content)
    {
        return add_response("%s", content);
    }
    bool http_conn::process_write(HTTP_CODE ret)
    {
        LOG_TRACE << " ret : " << static_cast<int>(ret) << " " << Get_HTTPCODE(ret);
        switch (ret)
        {
        case INTERNAL_ERROR:
        {
            add_status_line(500, error_500_title);
            add_headers(strlen(error_500_form));
            if (!add_content(error_500_form))
                return false;
            break;
        }
        case BAD_REQUEST:
        {
            add_status_line(404, error_404_title);
            add_headers(strlen(error_404_form));
            if (!add_content(error_404_form))
                return false;
            break;
        }
        case FORBIDDEN_REQUEST:
        {
            add_status_line(403, error_403_title);
            add_headers(strlen(error_403_form));
            if (!add_content(error_403_form))
                return false;
            break;
        }
        case FILE_REQUEST:
        {
            add_status_line(200, ok_200_title);
            LOG_INFO<<"m_file_stat.st_size: "<<m_file_stat.st_size;
            if (m_file_stat.st_size != 0)
            {
                add_headers(m_file_stat.st_size);
                m_iv[0].iov_base = m_write_buf;
                m_iv[0].iov_len = m_write_idx;
                m_iv[1].iov_base = m_file_address;
                m_iv[1].iov_len = m_file_stat.st_size;
                m_iv_count = 2;
                bytes_to_send = m_write_idx + m_file_stat.st_size;
                LOG_INFO<<"bytes_to_send: "<<bytes_to_send;
                LOG_INFO<<"m_write_buf: "<<m_write_buf;
                LOG_INFO<<"m_write_idx: "<<m_write_idx;
                LOG_INFO<<"m_file_address: "<<m_file_address;
                LOG_INFO<<"m_file_stat.st_size: "<<m_file_stat.st_size;
                return true;
            }
            else
            {
                const char *ok_string = "<html><body></body></html>";
                add_headers(strlen(ok_string));
                if (!add_content(ok_string))
                    return false;
            }
        }
        default:
            return false;
        }
        m_iv[0].iov_base = m_write_buf;
        m_iv[0].iov_len = m_write_idx;
        m_iv_count = 1;
        bytes_to_send = m_write_idx;
        return true;
    }
    void http_conn::process()
    {
        LOG_TRACE << "in process";
        HTTP_CODE read_ret = process_read();
        LOG_INFO << "read_ret: " << static_cast<int>(read_ret) << Get_HTTPCODE(read_ret);
        if (read_ret == NO_REQUEST)
        {
            modfd(m_epollfd, m_sockfd, EPOLLIN, m_TRIGMode);
            return;
        }
        bool write_ret = process_write(read_ret);
        LOG_INFO << "read_ret : " << static_cast<int>(read_ret) << Get_HTTPCODE(read_ret);
        LOG_INFO<<"write_ret: "<<write_ret;
        if (!write_ret)
        {
            close_conn();
        }
        modfd(m_epollfd, m_sockfd, EPOLLOUT, m_TRIGMode);
        LOG_TRACE << "end process";
    }

} // namespace tulun

/*
EPOLLIN：表示对应的文件描述符可以进行读操作。
EPOLLOUT：表示对应的文件描述符可以进行写操作。
EPOLLERR：表示对应的文件描述符发生错误。
EPOLLHUP：表示对应的文件描述符被挂断。
EPOLLET：将 epoll 设置为边缘触发（Edge Triggered）模式，默认是水平触发（Level Triggered）模式。
EPOLLRDHUP :
是一个可以和其他 epoll 事件标志（如 EPOLLIN、EPOLLOUT 等）一起使用的标志。该标志用于检测对端关闭连接或半关闭连接（关闭读端）的情况。在 epoll 监听的文件描述符为套接字（socket）时，EPOLLRDHUP 能帮助程序及时感知对端连接状态的变化。
使用场景
网络编程：在网络编程中，特别是基于 TCP 协议的网络应用里，程序需要时刻关注对端的连接状态。当对端关闭连接或者半关闭连接时，使用 EPOLLRDHUP 标志可以让程序迅速做出响应，比如释放相关资源、关闭本地套接字等。
服务器程序：对于多客户端连接的服务器程序，EPOLLRDHUP 能帮助服务器及时发现客户端异常断开连接的情况，从而清理相应的资源，避免资源泄漏。
工作原理
设置标志：在使用 epoll_ctl 函数将套接字文件描述符添加到 epoll 实例时，把 EPOLLRDHUP 标志与其他需要监听的事件标志（如 EPOLLIN）进行按位或操作，然后设置到 struct epoll_event 结构体的 events 字段中。
事件监测：epoll_wait 函数会持续监测 epoll 实例中所有文件描述符上的事件。当套接字的对端关闭连接或者半关闭连接（关闭读端）时，epoll 会检测到 EPOLLRDHUP 事件。
事件通知：一旦检测到 EPOLLRDHUP 事件，epoll_wait 函数会返回包含该事件的 struct epoll_event 结构体数组，应用程序可以根据事件信息进行相应的处理。
EPOLLONESHOT:
 是 epoll 机制里的一个重要标志，主要用于处理文件描述符上的事件。下面会从它的含义、使用场景、工作原理、示例代码以及注意事项等方面详细介绍。
含义
EPOLLONESHOT 是一个可以和其他事件标志（如 EPOLLIN、EPOLLOUT 等）一起使用的标志。
当一个文件描述符被设置了 EPOLLONESHOT 标志后，epoll 会在该文件描述符上的某个事件（如可读、可写）首次发生时通知应用程序，之后即便该文件描述符上还有相同类型的事件发生，epoll 也不会再发出通知，除非应用程序再次通过 epoll_ctl 函数对该文件描述符重新设置监听事件。
使用场景
避免多线程竞争问题：在多线程程序中，多个线程可能会同时处理同一个文件描述符上的事件。
若不使用 EPOLLONESHOT，可能会出现多个线程同时处理同一个事件的情况，从而引发数据竞争和不一致的问题。
使用 EPOLLONESHOT 可以确保一个文件描述符上的事件只被一个线程处理一次，处理完后需要重新设置监听事件，这样能有效避免多线程竞争问题。
确保事件顺序处理：在某些场景下，需要保证文件描述符上的事件按顺序依次处理，EPOLLONESHOT 可以确保每次只有一个事件被处理，处理完成后再重新监听下一个事件，从而保证事件处理的顺序性。
工作原理
设置标志：在使用 epoll_ctl 函数将文件描述符添加到 epoll 实例时，将 EPOLLONESHOT 标志与其他事件标志（如 EPOLLIN）按位或操作后设置到 struct epoll_event 结构体的 events 字段中。
事件通知：当文件描述符上的指定事件首次发生时，epoll_wait 函数会返回该事件，应用程序可以对其进行处理。
后续事件处理：在事件处理完成后，由于设置了 EPOLLONESHOT 标志，即使文件描述符上还有相同类型的事件发生，epoll_wait 也不会再返回该事件。应用程序需要再次使用 epoll_ctl 函数对该文件描述符重新设置监听事件，才能继续接收后续事件通知。


EAGAIN 和 EWOULDBLOCK：这两个错误码通常代表着相同的含义。在非阻塞 I/O 操作里，当操作无法立即完成时，就会返回这两个错误码中的一个。
EAGAIN：表示 “再次尝试”，意味着当前操作因为资源暂时不可用而无法立即完成，建议稍后再次尝试。
EWOULDBLOCK：表示 “操作会阻塞”，意思是在非阻塞模式下，如果执行该操作会导致阻塞，就会返回此错误码。

strpbrk 是 C 语言标准库中的一个字符串处理函数，其主要功能是在一个字符串中查找另一个字符串中任意字符首次出现的位置


strcasecmp 是 C 语言标准库中的一个字符串比较函数，其主要作用是在不区分大小写的情况下比较两个字符串。以下将从函数原型、参数、返回值、工作原理、示例代码、复杂度分析和注意事项等方面进行详细介绍。
函数原型
c
#include <strings.h>

int strcasecmp(const char *s1, const char *s2);
注意，strcasecmp 并不是标准 C 库的一部分，而是 POSIX 标准的一部分，在某些系统中，你可能需要包含 <strings.h> 头文件来使用它。在 Windows 系统中，对应的函数是 _stricmp。
参数
s1：指向要进行比较的第一个字符串的指针。
s2：指向要进行比较的第二个字符串的指针。
返回值
如果 s1 和 s2 在忽略大小写的情况下相等，函数返回 0。
如果按照字典序，忽略大小写后 s1 小于 s2，函数返回一个小于 0 的值。
如果按照字典序，忽略大小写后 s1 大于 s2，函数返回一个大于 0 的值。
工作原理
strcasecmp 函数会逐个字符比较 s1 和 s2 中的字符，在比较过程中会忽略字符的大小写。它会将每个字符转换为相同的大小写形式（通常是小写），然后进行比较，直到找到不相等的字符或者到达字符串的末尾（即遇到 '\0' 字符）。
示例代码
下面是一个使用 strcasecmp 函数的示例：
strcasecmp-example
使用 strcasecmp 函数的示例代码
V1
生成 strcasecmp_example.c
代码解释
在这个示例中，我们定义了三个字符串 str1、str2 和 str3。然后使用 strcasecmp 函数分别比较 str1 和 str2，以及 str1 和 str3。根据比较结果，输出相应的信息。
复杂度分析
时间复杂度：strcasecmp 函数的时间复杂度是
O(n)
，其中
n
 是两个字符串中较短的那个字符串的长度。因为函数需要遍历两个字符串中的字符，直到找到不相等的字符或者到达字符串末尾。
空间复杂度：该函数的空间复杂度是
O(1)
，因为它只使用了常数级的额外空间。
注意事项
非标准 C 函数：如前面提到的，strcasecmp 是 POSIX 标准的一部分，而不是标准 C 库的一部分。如果你的代码需要具有更好的可移植性，在 Windows 系统上使用时要使用 _stricmp 函数替代。
字符编码：strcasecmp 函数通常假设字符串使用的是 ASCII 编码。在处理多字节字符集或者 Unicode 字符串时，该函数可能无法正常工作，你可能需要使用更高级的字符串比较函数，例如 wcscasecmp（用于宽字符字符串）。


strspn 是 C 语言标准库中的一个字符串处理函数，它用于计算字符串中从开头开始连续包含指定字符集合中字符的长度。下面为你详细介绍该函数。
函数原型
c
#include <string.h>

size_t strspn(const char *str1, const char *str2);


参数
str1：指向要进行检查的字符串的指针。函数会从这个字符串的开头开始检查。
str2：指向包含允许字符的字符串的指针。str1 中的字符只有在 str2 中出现时，才会被计入结果。
返回值
返回一个 size_t 类型的值，表示 str1 中从开头开始连续包含 str2 中字符的字符数。

HTTP 协议中的 Keep - Alive
含义
在 HTTP 协议里，最初的 HTTP 1.0 是无状态且每次请求 - 响应完成后就会关闭 TCP 连接。而 Keep - Alive 机制允许在同一个 TCP 连接上进行多次 HTTP 请求和响应，避免了每次请求都重新建立 TCP 连接的开销。
工作原理
请求头与响应头：客户端在请求头中添加 Connection: Keep - Alive 来表明希望使用持久连接。服务器如果支持并同意使用持久连接，会在响应头中也添加 Connection: Keep - Alive。
多次请求响应：在建立持久连接后，客户端可以在这个连接上连续发送多个 HTTP 请求，服务器依次处理并返回响应，而不需要每次都重新建立 TCP 连接。
超时机制：为了避免长时间占用资源，会有一个超时时间（Keep - Alive: timeout=5, max=100 ），表示连接最多保持 5 秒，并且最多处理 100 个请求。超过这个时间或请求数量限制，连接会被关闭。
优点
减少连接建立开销：建立 TCP 连接需要经过三次握手等过程，会消耗一定的时间和资源。使用 Keep - Alive 可以减少这些开销，提高请求响应的速度。
提高性能：尤其是在需要频繁发送请求的场景下，如网页中包含多个资源（图片、脚本等）的加载，能显著提升页面加载速度。
缺点
占用资源：如果有大量的持久连接长时间保持，会占用服务器和客户端的资源，可能导致性能下降。
复杂性增加：需要处理连接的管理和超时等问题，增加了开发和维护的复杂性。
TCP 协议中的 Keep - Alive
含义
TCP 的 Keep - Alive 是一种机制，用于检测长时间空闲的 TCP 连接是否仍然有效。当连接在一段时间内没有数据传输时，发送方会发送 Keep - Alive 探测包来确认对方是否还处于连接状态。
工作原理
参数设置：可以通过操作系统的参数设置 Keep - Alive 的相关参数，如空闲时间（多长时间没有数据传输开始发送探测包）、探测间隔（每隔多长时间发送一次探测包）和探测次数（最多发送多少次探测包）。
探测包：当连接空闲时间超过设置的阈值时，发送方会发送 Keep - Alive 探测包。如果收到对方的响应，说明连接仍然有效；如果多次发送探测包都没有收到响应，就认为连接已经断开，会关闭该连接。
优点
及时发现连接异常：可以在连接出现异常（如网络中断、对方主机崩溃等）时及时发现，避免长时间占用无效的连接资源。
保持连接的有效性：在一些需要长时间保持连接的应用场景中，如数据库连接、实时通信等，确保连接的有效性。
缺点
增加网络流量：即使在没有数据传输的情况下，也会定期发送探测包，增加了网络流量。
误判可能：在网络状况不稳定的情况下，可能会出现误判，将正常的连接误判为断开。
示例代码（Python 实现简单的 HTTP Keep - Alive 请求）
http-keep-alive-example
Python 实现简单的 HTTP Keep - Alive 请求示例代码
V1
生成 http_keep_alive_example.py
代码解释
使用 requests.Session() 创建一个会话对象，该对象会自动处理 Keep - Alive 机制。
发送两个请求，由于使用了同一个会话对象，这两个请求会在同一个 TCP 连接上完成。
最后关闭会话，释放连接资源。

*/

/*
HTTP 1.0 是早期的 HTTP 协议版本，它的请求由请求行、请求头和可选的请求体组成。下面为你详细介绍并给出示例。
请求格式
1. 请求行
请求行包含三个部分：请求方法、请求的 URI（统一资源标识符）和 HTTP 协议版本，各部分之间用空格分隔，最后以回车换行符 \r\n 结尾。
请求方法：常见的有 GET、POST、HEAD 等。
GET：用于从服务器获取资源。
POST：用于向服务器提交数据，通常用于表单提交等场景。
HEAD：与 GET 类似，但只请求资源的头部信息，不返回资源的主体内容。
请求的 URI：指定要请求的资源的路径。
HTTP 协议版本：在 HTTP 1.0 中，版本号为 HTTP/1.0。
2. 请求头
请求头包含了关于请求的额外信息，如客户端支持的内容类型、字符编码、缓存控制等。每个请求头字段由字段名、冒号、字段值组成，每行以回车换行符 \r\n 结尾，所有请求头字段结束后，再加上一个空行 \r\n 表示请求头的结束。
3. 请求体
请求体是可选的，通常在使用 POST 方法提交数据时会包含请求体。请求体包含了要提交的数据，其格式由 Content-Type 请求头字段指定。
示例
GET 请求示例
plaintext
GET /index.html HTTP/1.0
User-Agent: Mozilla/5.0 (Windows NT 10.0; Win64; x64)
*/

// Accept: text/html,application/xhtml+xml,application/xml;q=0.9,*/*;q=0.8
/*
Accept-Language: en-US,en;q=0.5
Accept-Encoding: gzip, deflate
Connection: close
请求行：GET /index.html HTTP/1.0 表示客户端使用 GET 方法请求服务器上的 /index.html 资源，使用的是 HTTP 1.0 协议。
请求头：
User-Agent：标识客户端的类型和版本信息。
Accept：表示客户端可以接受的响应内容类型。
Accept-Language：表示客户端偏好的语言。
Accept-Encoding：表示客户端支持的内容编码方式。
Connection: close：表示请求完成后关闭 TCP 连接。
请求体：由于是 GET 请求，通常不包含请求体，所以最后是一个空行。
POST 请求示例
plaintext
POST /login.php HTTP/1.0
User-Agent: Mozilla/5.0 (Windows NT 10.0; Win64; x64)
*/

// Accept: text/html,application/xhtml+xml,application/xml;q=0.9,*/*;q=0.8
/*
Accept-Language: en-US,en;q=0.5
Accept-Encoding: gzip, deflate
Content-Type: application/x-www-form-urlencoded
Content-Length: 20
Connection: close

username=test&password=123456
请求行：POST /login.php HTTP/1.0 表示客户端使用 POST 方法向服务器的 /login.php 资源提交数据，使用的是 HTTP 1.0 协议。
请求头：
Content-Type: application/x-www-form-urlencoded：表示请求体的数据格式是表单编码格式。
Content-Length: 20：表示请求体的长度为 20 个字节。
请求体：username=test&password=123456 是要提交的表单数据。
代码示例（Python 发送 HTTP 1.0 请求）
http-10-request-example
Python 发送 HTTP 1.0 请求示例代码
V1
生成 http_10_request_example.py
代码解释
创建一个 TCP 套接字并连接到服务器。
构造一个 HTTP 1.0 的 GET 请求，包括请求行和请求头。
发送请求并接收服务器的响应。
打印响应内容并关闭套接字。

mmap 是一个在 Linux 等操作系统中非常重要的系统调用，它可以将一个文件或者设备对象映射到进程的地址空间中，实现文件内容与进程虚拟内存的直接交互。下面将从函数原型、参数、返回值、使用场景、注意事项等方面对 mmap 函数进行详细解释。
函数原型
在不同的头文件中，mmap 函数有不同的声明形式，常用的原型如下：
c
#include <sys/mman.h>

void *mmap(void *addr, size_t length, int prot, int flags, int fd, off_t offset);
参数解释
addr：指定映射的起始地址。通常将其设置为 NULL，这样操作系统会自动选择一个合适的地址进行映射。
length：要映射的文件区域的长度，单位为字节。
prot：指定映射区域的保护权限，可使用以下几个常量进行按位或组合：
PROT_READ：映射区域可读。
PROT_WRITE：映射区域可写。
PROT_EXEC：映射区域可执行。
PROT_NONE：映射区域不可访问。
flags：控制映射的类型和行为，常用的标志如下：
MAP_SHARED：对映射区域的写入操作会反映到实际文件中，多个进程可以共享该映射。
MAP_PRIVATE：对映射区域的写入操作不会反映到实际文件中，而是创建一个该文件的私有副本，修改只在本进程中可见。
MAP_ANONYMOUS：创建一个匿名映射，不与任何文件关联，通常用于创建共享内存。
MAP_FIXED：如果 addr 参数指定的地址无法使用，映射会失败。
fd：要映射的文件描述符。如果使用 MAP_ANONYMOUS 标志，则该参数会被忽略，通常设置为 -1。
offset：文件中映射区域的起始偏移量，必须是系统页面大小（通常为 4KB）的整数倍。
返回值
若映射成功，mmap 函数会返回映射区域的起始地址。
若映射失败，会返回 MAP_FAILED（通常被定义为 (void *) -1），同时 errno 会被设置为相应的错误码。
使用场景
文件 I/O 操作：通过 mmap 可以将文件内容映射到内存中，这样就可以像访问内存一样直接访问文件内容，避免了频繁的 read 和 write 系统调用，提高了文件 I/O 的效率。
共享内存：多个进程可以通过 MAP_SHARED 标志将同一个文件映射到各自的地址空间中，从而实现进程间的共享内存通信。
内存管理：可以使用 MAP_ANONYMOUS 标志创建匿名映射，用于分配大块的内存区域，替代 malloc 函数。
示例代码
以下是一个简单的使用 mmap 函数读取文件内容的示例：
c
#include <stdio.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>

int main() {
    int fd;
    struct stat sb;
    char *map;

    // 打开文件
    fd = open("test.txt", O_RDONLY);
    if (fd == -1) {
        perror("open");
        return 1;
    }

    // 获取文件的状态信息
    if (fstat(fd, &sb) == -1) {
        perror("fstat");
        close(fd);
        return 1;
    }

    // 进行内存映射
    map = mmap(NULL, sb.st_size, PROT_READ, MAP_SHARED, fd, 0);
    if (map == MAP_FAILED) {
        perror("mmap");
        close(fd);
        return 1;
    }

    // 输出文件内容
    printf("%.*s", (int)sb.st_size, map);

    // 解除映射
    if (munmap(map, sb.st_size) == -1) {
        perror("munmap");
    }

    // 关闭文件
    close(fd);

    return 0;
}
代码解释
打开文件：使用 open 函数打开一个文件，并获取其文件描述符 fd。
获取文件状态：使用 fstat 函数获取文件的状态信息，包括文件大小 sb.st_size。
进行内存映射：调用 mmap 函数将文件内容映射到内存中，返回映射区域的起始地址 map。
访问文件内容：通过指针 map 可以像访问内存一样直接访问文件内容。
解除映射：使用 munmap 函数解除内存映射。
关闭文件：使用 close 函数关闭文件。
注意事项
偏移量：offset 参数必须是系统页面大小的整数倍，否则 mmap 函数会失败。
文件权限：映射区域的保护权限不能超过文件的打开权限。例如，如果文件以只读模式打开，那么映射区域不能设置为可写。
同步问题：如果使用 MAP_SHARED 标志，对映射区域的写入操作会反映到实际文件中，但这些修改不会立即同步到磁盘，需要使用 msync 函数进行强制同步。
内存泄漏：在使用完映射区域后，必须调用 munmap 函数解除映射，否则会导致内存泄漏。同时，要确保在解除映射之前，没有其他指针引用该映射区域。

vsnprintf 是 C 标准库中的一个函数，定义在 <stdio.h> 头文件中。该函数主要用于将格式化的数据写入字符串。下面为你详细介绍它的用法、参数、返回值和示例。
函数原型
c
int vsnprintf(char *str, size_t size, const char *format, va_list ap);

参数解释
str：指向用于存储格式化结果的字符数组的指针。
size：str 所指向的字符数组的最大可存储字节数，包含字符串结束符 '\0'。
format：格式化字符串，和 printf 函数的格式化字符串用法相同，可包含普通字符和格式说明符。
ap：va_list 类型的变量，它保存了可变参数列表。通常由 va_start 宏初始化。
返回值
若格式化后的字符串长度小于 size，则返回写入到 str 中的字符数（不包含字符串结束符 '\0'）。
若格式化后的字符串长度大于或等于 size，则返回若有足够空间时应写入的字符数（不包含字符串结束符 '\0'），此时 str 会被截断为 size - 1 个字符，并以 '\0' 结尾。
若发生错误，返回负数。
示例代码
c
#include <stdio.h>
#include <stdarg.h>

// 自定义函数，使用 vsnprintf 格式化字符串
void custom_printf(const char *format, ...) {
    va_list args;
    va_start(args, format);

    // 先计算所需的缓冲区大小
    int len = vsnprintf(NULL, 0, format, args);
    if (len < 0) {
        printf("Error in vsnprintf\n");
        va_end(args);
        return;
    }

    // 分配足够的内存
    char *buffer = (char *)malloc(len + 1);
    if (buffer == NULL) {
        printf("Memory allocation failed\n");
        va_end(args);
        return;
    }

    // 再次调用 vsnprintf 将格式化后的字符串写入缓冲区
    vsnprintf(buffer, len + 1, format, args);
    va_end(args);

    // 打印格式化后的字符串
    printf("%s\n", buffer);

    // 释放分配的内存
    free(buffer);
}

int main() {
    custom_printf("Hello, %s! You are %d years old.", "John", 30);
    return 0;
}
代码解释
custom_printf 函数是一个自定义的格式化输出函数，借助 vsnprintf 实现。
首先调用 vsnprintf 并将 str 参数设为 NULL、size 参数设为 0，以此计算格式化后的字符串所需的长度。
接着使用 malloc 分配足够的内存。
再次调用 vsnprintf 将格式化后的字符串写入分配的缓冲区。
最后打印缓冲区内容并释放分配的内存。
注意事项
要保证 str 指向的缓冲区有足够的空间，不然字符串会被截断。
若 size 为 0，str 可以为 NULL，但此时函数仅计算所需的缓冲区大小，不会写入任何数据。
使用完 va_list 类型的变量后，要调用 va_end 进行清理。

mmap 是一个在 Unix 和类 Unix 系统（包括 Linux）中非常重要的系统调用，它定义在 <sys/mman.h> 头文件中。该函数的主要作用是将一个文件或者设备的内容映射到进程的地址空间，从而让进程可以像访问内存一样直接访问文件或设备，以此提升 I/O 操作的效率。以下是对 mmap 函数的详细介绍。
函数原型
c
void *mmap(void *addr, size_t length, int prot, int flags, int fd, off_t offset);
参数解释
addr：指定映射的起始地址，通常设为 NULL，这样系统会自动选择合适的地址。
length：要映射的字节数，也就是映射区域的大小。
prot：描述映射区域的访问权限，它是一个位掩码，可以取以下值中的一个或多个：
PROT_READ：映射区域可读取。
PROT_WRITE：映射区域可写入。
PROT_EXEC：映射区域可执行。
PROT_NONE：映射区域不可访问。
flags：控制映射的行为，常见的标志有：
MAP_SHARED：对映射区域的写入会反映到文件中，并且会被其他映射同一文件的进程看到。
MAP_PRIVATE：对映射区域的写入不会反映到文件中，而是创建一个该文件的私有副本，其他进程看不到这些修改。
MAP_ANONYMOUS：创建一个匿名映射，不与任何文件关联，通常用于创建进程的私有内存区域。
MAP_FIXED：如果 addr 参数不为 NULL，则要求系统必须使用指定的地址进行映射。
fd：文件描述符，指定要映射的文件。如果使用 MAP_ANONYMOUS 标志，则 fd 通常设为 -1。
offset：文件中映射的起始偏移量，必须是系统页面大小的整数倍。
返回值
若映射成功，返回映射区域的起始地址。
若映射失败，返回 MAP_FAILED（通常被定义为 (void *) -1），并且会设置 errno 来指示错误原因。
示例代码
c
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>

int main() {
    int fd;
    char *map;
    struct stat sb;

    // 打开文件
    fd = open("test.txt", O_RDWR);
    if (fd == -1) {
        perror("open");
        return EXIT_FAILURE;
    }

    // 获取文件的状态信息
    if (fstat(fd, &sb) == -1) {
        perror("fstat");
        close(fd);
        return EXIT_FAILURE;
    }

    // 进行内存映射
    map = mmap(NULL, sb.st_size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (map == MAP_FAILED) {
        perror("mmap");
        close(fd);
        return EXIT_FAILURE;
    }

    // 访问映射区域
    printf("File content: %s\n", map);

    // 修改映射区域的内容
    map[0] = 'H';

    // 解除映射
    if (munmap(map, sb.st_size) == -1) {
        perror("munmap");
        close(fd);
        return EXIT_FAILURE;
    }

    // 关闭文件描述符
    close(fd);

    return EXIT_SUCCESS;
}
代码解释
打开文件：运用 open 函数打开一个名为 test.txt 的文件，获取其文件描述符。
获取文件状态：使用 fstat 函数获取文件的状态信息，从而得到文件的大小。
进行内存映射：调用 mmap 函数将文件映射到进程的地址空间，设置映射区域为可读可写，并且是共享映射。
访问和修改映射区域：像访问普通内存一样访问和修改映射区域的内容。
解除映射：使用 munmap 函数解除映射。
关闭文件描述符：调用 close 函数关闭文件描述符。
注意事项
映射区域的大小必须是系统页面大小的整数倍，不然可能会导致映射失败。
若使用 MAP_SHARED 标志，对映射区域的修改会反映到文件中，所以在修改后可能需要调用 msync 函数将修改同步到磁盘。
解除映射前，要确保不再需要访问映射区域，否则可能会导致未定义行为。

stat 函数是 Unix 和类 Unix 系统（如 Linux）中用于获取文件或文件系统状态信息的重要函数，它定义在 <sys/stat.h> 头文件中。下面将详细介绍 stat 函数。
函数原型
stat 有三个相关的函数，原型分别如下：

c
#include <sys/types.h>
#include <sys/stat.h>
#include <unistd.h>

int stat(const char *pathname, struct stat *statbuf);
int fstat(int fd, struct stat *statbuf);
int lstat(const char *pathname, struct stat *statbuf);
参数解释
pathname：对于 stat 和 lstat 函数，pathname 是一个指向以空字符结尾的字符串的指针，该字符串表示要获取状态信息的文件或目录的路径名。
fd：fstat 函数使用文件描述符 fd 来指定要获取状态信息的文件。文件描述符通常是通过 open、creat 等函数返回的。
statbuf：这是一个指向 struct stat 结构体的指针，函数会将获取到的文件状态信息填充到这个结构体中。struct stat 结构体的定义通常如下：

c
struct stat {
    dev_t     st_dev;         // ID of device containing file 
    ino_t     st_ino;         // inode number 
    mode_t    st_mode;        // protection 
    nlink_t   st_nlink;       // number of hard links 
    uid_t     st_uid;         // user ID of owner 
    gid_t     st_gid;         // group ID of owner 
    dev_t     st_rdev;        // device ID (if special file) 
    off_t     st_size;        // total size, in bytes 
    blksize_t st_blksize;     // blocksize for filesystem I/O 
    blkcnt_t  st_blocks;      // number of 512B blocks allocated 
    time_t    st_atime;       // time of last access 
    time_t    st_mtime;       // time of last modification 
    time_t    st_ctime;       // time of last status change 
};
返回值
若函数调用成功，返回值为 0。
若调用失败，返回 -1，并设置 errno 来指示具体的错误原因。常见的错误包括文件或目录不存在（ENOENT）、权限不足（EACCES）等。
函数区别
stat：该函数会跟随符号链接。也就是说，如果 pathname 是一个符号链接，stat 函数会返回符号链接所指向的文件的状态信息。
lstat：此函数不会跟随符号链接。若 pathname 是一个符号链接，lstat 函数会返回符号链接本身的状态信息，而不是它所指向的文件的状态信息。
fstat：该函数通过文件描述符来获取文件状态信息，适用于已经打开的文件。
示例代码
c
#include <stdio.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <unistd.h>

int main() {
    struct stat fileStat;
    const char *filename = "test.txt";

    if (stat(filename, &fileStat) == -1) {
        perror("stat");
        return 1;
    }

    printf("File information for %s:\n", filename);
    printf("---------------------------\n");
    printf("File size: %lld bytes\n", (long long)fileStat.st_size);
    printf("Number of hard links: %ld\n", (long)fileStat.st_nlink);
    printf("User ID of owner: %ld\n", (long)fileStat.st_uid);
    printf("Group ID of owner: %ld\n", (long)fileStat.st_gid);
    printf("File mode: %o\n", fileStat.st_mode);
    printf("Time of last access: %ld\n", (long)fileStat.st_atime);
    printf("Time of last modification: %ld\n", (long)fileStat.st_mtime);
    printf("Time of last status change: %ld\n", (long)fileStat.st_ctime);

    return 0;
}
代码解释
代码中定义了一个 struct stat 类型的变量 fileStat 用于存储文件状态信息。
调用 stat 函数获取文件 test.txt 的状态信息。
若 stat 调用成功，将打印出文件的各种状态信息，如文件大小、硬链接数量、所有者的用户 ID 和组 ID、文件模式以及访问、修改和状态改变的时间等。
注意事项
要确保提供的路径名或文件描述符是有效的，否则函数会调用失败。
不同的系统可能对 struct stat 结构体的定义有细微差别，但基本的字段是相似的。在使用时，要以实际系统的定义为准。
struct stat  详解
struct stat 是在 Unix 和类 Unix 系统（如 Linux）里用于存储文件或文件系统状态信息的结构体，它在 <sys/stat.h> 头文件中被定义。该结构体一般会和 stat、fstat、lstat 等系统调用搭配使用，这些系统调用会把文件的状态信息填充到 struct stat 结构体中。下面详细介绍 struct stat 结构体的各个成员。
结构体定义
c
struct stat {
    dev_t     st_dev;         // ID of device containing file 
    ino_t     st_ino;         // inode number
    mode_t    st_mode;        // protection 
    nlink_t   st_nlink;       // number of hard links 
    uid_t     st_uid;         // user ID of owner 
    gid_t     st_gid;         // group ID of owner 
    dev_t     st_rdev;        // device ID (if special file) 
    off_t     st_size;        // total size, in bytes 
    blksize_t st_blksize;     // blocksize for filesystem I/O 
    blkcnt_t  st_blocks;      // number of 512B blocks allocated 
    time_t    st_atime;       // time of last access 
    time_t    st_mtime;       // time of last modification 
    time_t    st_ctime;       // time of last status change 
};
成员解释
st_dev
类型：dev_t
说明：包含该文件的设备的 ID。设备 ID 是一个标识文件所在设备的唯一值，可用于判断文件是否位于同一物理设备上。
st_ino
类型：ino_t
说明：文件的 inode 编号。在 Unix 文件系统中，每个文件都有一个唯一的 inode 编号，它存储了文件的元数据信息。
st_mode
类型：mode_t
说明：文件的访问权限和文件类型。这是一个位掩码，可通过特定的宏来提取文件类型和权限信息。常见的文件类型宏有：
S_ISREG(m)：判断是否为普通文件。
S_ISDIR(m)：判断是否为目录。
S_ISCHR(m)：判断是否为字符设备文件。
S_ISBLK(m)：判断是否为块设备文件。
S_ISFIFO(m)：判断是否为命名管道（FIFO）。
S_ISLNK(m)：判断是否为符号链接。
S_ISSOCK(m)：判断是否为套接字文件。
权限信息可通过 S_IRUSR、S_IWUSR、S_IXUSR 等宏来提取，分别代表用户的读、写、执行权限。
st_nlink
类型：nlink_t
说明：文件的硬链接数量。硬链接是指向同一个 inode 的不同文件名，当一个文件有多个硬链接时，所有链接都指向同一个文件数据。
st_uid
类型：uid_t
说明：文件所有者的用户 ID。用户 ID 是系统中唯一标识用户的整数。
st_gid
类型：gid_t
说明：文件所有者所在组的组 ID。组 ID 是系统中唯一标识用户组的整数。
st_rdev
类型：dev_t
说明：如果文件是字符设备或块设备文件，该成员存储设备的特殊设备 ID。对于其他类型的文件，该值无意义。
st_size
类型：off_t
说明：文件的总大小，以字节为单位。对于普通文件，这就是文件内容的字节数；对于目录，大小通常是文件系统为存储目录项所分配的空间。
st_blksize
类型：blksize_t
说明：文件系统 I/O 操作的块大小。这是文件系统在进行数据读写时使用的基本块大小。
st_blocks
类型：blkcnt_t
说明：文件分配的 512 字节块的数量。该值反映了文件在磁盘上实际占用的物理块数。
st_atime
类型：time_t
说明：文件的最后访问时间。当文件被读取时，该时间会更新。
st_mtime
类型：time_t
说明：文件内容的最后修改时间。当文件内容被修改时，该时间会更新。
st_ctime
类型：time_t
说明：文件状态的最后改变时间。当文件的权限、所有者、链接数等元数据发生改变时，该时间会更新。
示例代码
c
#include <stdio.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <unistd.h>
#include <time.h>

int main() {
    struct stat fileStat;
    const char *filename = "test.txt";

    if (stat(filename, &fileStat) == -1) {
        perror("stat");
        return 1;
    }

    printf("File information for %s:\n", filename);
    printf("---------------------------\n");
    printf("Device ID: %ld\n", (long)fileStat.st_dev);
    printf("Inode number: %ld\n", (long)fileStat.st_ino);
    printf("File mode: %o\n", fileStat.st_mode);
    printf("Number of hard links: %ld\n", (long)fileStat.st_nlink);
    printf("User ID of owner: %ld\n", (long)fileStat.st_uid);
    printf("Group ID of owner: %ld\n", (long)fileStat.st_gid);
    if (S_ISCHR(fileStat.st_mode) || S_ISBLK(fileStat.st_mode)) {
        printf("Device ID: %ld\n", (long)fileStat.st_rdev);
    }
    printf("File size: %lld bytes\n", (long long)fileStat.st_size);
    printf("Block size for filesystem I/O: %ld bytes\n", (long)fileStat.st_blksize);
    printf("Number of 512B blocks allocated: %ld\n", (long)fileStat.st_blocks);
    printf("Time of last access: %s", ctime(&fileStat.st_atime));
    printf("Time of last modification: %s", ctime(&fileStat.st_mtime));
    printf("Time of last status change: %s", ctime(&fileStat.st_ctime));

    return 0;
}





代码解释
代码通过 stat 函数获取文件 test.txt 的状态信息，并将其存储在 struct stat 结构体 fileStat 中。
随后打印出 struct stat 结构体中各个成员的值，其中使用 ctime 函数将时间戳转换为可读的日期和时间格式。
注意事项
不同的系统可能对 struct stat 结构体的定义有细微差别，但基本的字段是相似的。在使用时，要以实际系统的定义为准。
时间戳 st_atime、st_mtime 和 st_ctime 是 time_t 类型，它表示从 1970 年 1 月 1 日 00:00:00 UTC 到指定时间的秒数。可以使用 ctime、localtime 等函数将其转换为可读的日期和时间格式。
*/