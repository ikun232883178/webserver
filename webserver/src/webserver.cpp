

#include <unistd.h> // getcwd;
#include <sys/socket.h>
#include <netinet/in.h>
#include <signal.h>
#include <arpa/inet.h> // inet_ntoa;
#include <string.h>
#include <time.h>
#include <assert.h>

#include "Logger.hpp"
#include "webserver.hpp"

namespace tulun
{
    static const size_t STRLEN = 256;
    WebServer::WebServer()
    {
        users = new http_conn[MAX_FD];
        char server_path[STRLEN] = {0};
        getcwd(server_path, STRLEN); // 获取当前工作目录的路径名
        LOG_INFO << "server_path: " << server_path;
        char root[] = "/root";
        m_root = (char *)malloc(strlen(server_path) + strlen(root) + 1);
        int n = strlen(server_path);
        server_path[n - 4] = '\0';
        strcpy(m_root, server_path);
        strcat(m_root, root);
        LOG_INFO << "m_root: " << m_root;
        LOG_INFO<<"m_pipefd[0] : "<<m_pipefd[0]<<" m_pipefd[1]: "<<m_pipefd[1];
        users_timer = new tulun::client_data[MAX_FD];
    }

    WebServer::~WebServer()
    {
        close(m_epollfd);
        m_epollfd = -1;
        close(m_listenfd);
        m_listenfd = -1;
        close(m_pipefd[0]);
        close(m_pipefd[1]);
        delete[] users;
        users = nullptr;
        delete[] users_timer;
        users_timer = nullptr;
        delete m_pool;
        m_pool = nullptr;
    }

    void WebServer::init(int port, const std::string &user, std::string &password, const std::string &databasename,
                         int log_write, int opt_linger, int trigmode, int sql_num,
                         int thread_num, int close_log, int actor_model)
    {
        m_port = port;
        m_user = user;
        m_password = password;
        m_databasename = databasename;
        m_sql_num = sql_num;
        m_thread_num = thread_num;
        m_log_write = log_write;
        m_OPT_LINGER = opt_linger;
        m_TRIGMode = trigmode;
        m_close_log = close_log;
        m_actormodel = actor_model;
    }

    void WebServer::trig_mode()
    {

        if (0 == m_TRIGMode) // LT + LT
        {
            m_LISTENTrigmode = 0;
            m_CONNTrigmode = 0;
        }
        else if (1 == m_TRIGMode) // LT + ET
        {
            m_LISTENTrigmode = 0;
            m_CONNTrigmode = 1;
        }
        else if (2 == m_TRIGMode) // ET + LT
        {
            m_LISTENTrigmode = 1;
            m_CONNTrigmode = 0;
        }
        else if (3 == m_TRIGMode) // ET + ET
        {
            m_LISTENTrigmode = 1;
            m_CONNTrigmode = 1;
        }

        LOG_INFO << "m_LISTENTrigmode: " << m_LISTENTrigmode;
        LOG_INFO << "m_CONNTrigmode: " << m_CONNTrigmode;
    }

    void WebServer::log_write()
    {
        if (0 == m_close_log)
        {
            if (1 == m_log_write)
            {
                tulun::Log::get_instance()->init("./ServerLog", m_close_log, 2000, 8000, 800);
            }
            else
            {
                tulun::Log::get_instance()->init("./ServerLog", m_close_log, 2000, 8000, 0);
            }
        }
    }

    void WebServer::sql_pool()
    {
        LOG_TRACE << " sql_pool()";
        m_connpool = tulun::connection_pool::GetInstance();
        m_connpool->init("127.0.0.1", m_user, m_password, m_databasename, 3306, m_sql_num, m_close_log);
        LOG_TRACE << "call initmysql_result ";
        users->initmysql_result(m_connpool);

        LOG_TRACE << "sql_pool end";
    }

    void WebServer::thread_pool()
    {
        m_pool = new tulun::threadpool<tulun::http_conn>(m_actormodel, m_connpool, m_thread_num);
        LOG_TRACE << "new threadpool m_thread_num: " << m_thread_num;
    }
    void WebServer::eventListen()
    {
        m_listenfd = socket(PF_INET, SOCK_STREAM, 0);
        assert(m_listenfd >= 0);

        LOG_INFO << "WebServer m_OPT_LINGER: " << m_OPT_LINGER;
        // 优雅关闭连接
        if (0 == m_OPT_LINGER)
        {
            struct linger tmp = {1, 1}; // 控制套接字关闭时的延迟和数据处理方式//
            // tmp.l_onoff = 0;  // 0 表示关闭该选项
            // tmp.l_linger = 1; // 设置延迟时间为 1 秒
            setsockopt(m_listenfd, SOL_SOCKET, SO_LINGER, &tmp, sizeof(tmp));
            // SOL_SOCKET 表示要设置的是通用的套接字选项，这些选项不依赖于具体的协议（如 TCP 或 UDP），而是与套接字本身的行为相关
        }
        else if (1 == m_OPT_LINGER)
        {
            struct linger tmp = {1, 1};
            setsockopt(m_listenfd, SOL_SOCKET, SO_LINGER, &tmp, sizeof(tmp));
        }

        int ret = 0;
        struct sockaddr_in address = {};
        bzero(&address, sizeof(address));
        address.sin_family = AF_INET;
        address.sin_addr.s_addr = htonl(INADDR_ANY);
        address.sin_port = htons(m_port);

        int flag = 1;
        // SO_REUSEADDR 是一个通用套接字选项，其作用是允许在同一地址和端口上重复绑定套接字。
        // 开启这个选项后，即使之前的套接字连接还处于 TIME_WAIT 状态，新的套接字也能绑定到相同的地址和端口。
        setsockopt(m_listenfd, SOL_SOCKET, SO_REUSEADDR, &flag, sizeof(flag));
        ret = bind(m_listenfd, (struct sockaddr *)&address, sizeof(address));
        assert(ret >= 0);
        ret = listen(m_listenfd, 5);
        assert(ret >= 0);

        utils.init(TIMESLOT);
        // epoll创建内核事件表
        epoll_event events[MAX_EVENT_NUMBER];
        m_epollfd = epoll_create(5);
        assert(m_epollfd != -1);
        LOG_INFO<<"call utils.addfd "<<"  m_epollfd: "<<m_epollfd<<" m_listendfd: "<<m_listenfd;
        utils.addfd(m_epollfd, m_listenfd, false, m_LISTENTrigmode);
        tulun::http_conn::m_epollfd = m_epollfd;

        // socketpair 函数会将创建的两个相互连接的套接字的文件描述符分别存储在 sockfd[0] 和 sockfd[1] 中。
        ret = socketpair(PF_UNIX, SOCK_STREAM, 0, m_pipefd);
        LOG_INFO<<"call socketpair: m_pipefd[0]: "<<m_pipefd[0]<<" m_pipefd[1]: "<<m_pipefd[1];
        assert(ret != -1);
        utils.setnonblocking(m_pipefd[1]);
        utils.addfd(m_epollfd, m_pipefd[0], false, 0);

        utils.addsig(SIGPIPE, SIG_IGN);
        utils.addsig(SIGALRM, utils.sig_handler, false);
        utils.addsig(SIGTERM, utils.sig_handler, false);

        alarm(TIMESLOT);

        // 工具类,信号和描述符基础操作
        tulun::Utils::u_pipefd = m_pipefd;
        tulun::Utils::u_epollfd = m_epollfd;

        LOG_INFO << "m_epollfd: " << tulun::http_conn::m_epollfd;
        LOG_INFO << "m_listenfd: " << m_listenfd;
    }

    void WebServer::timer(int connfd, const struct sockaddr_in &client_address)
    {
        LOG_INFO << " WebServer::timer connfd:  " << connfd;
        users[connfd].init(connfd, client_address, m_root, m_CONNTrigmode, m_close_log, m_user, m_password, m_databasename);

        // 初始化client_data数据
        // 创建定时器，设置回调函数和超时时间，绑定用户数据，将定时器添加到链表中
        users_timer[connfd].address = client_address;
        users_timer[connfd].sockfd = connfd;

        tulun::util_timer *timer = new tulun::util_timer;
        timer->user_data = &users_timer[connfd];
        timer->cb_func = cb_func;
        time_t cur = time(nullptr);
        timer->expire = cur + 3 * TIMESLOT;
        users_timer[connfd].timer = timer;
        LOG_INFO << "utils.m_timer_list.add_timer(timer): " << timer;
        utils.m_timer_list.add_timer(timer);
        LOG_INFO << "function end";
    }
    // 若有数据传输，则将定时器往后延迟3个单位
    // 并对新的定时器在链表上的位置进行调整
    void WebServer::adjust_timer(tulun::util_timer *timer)
    {
        time_t cur = time(nullptr);
        timer->expire = cur + 3 * TIMESLOT;
        utils.m_timer_list.adjust_timer(timer);
    }
    void WebServer::deal_timer(tulun::util_timer *timer, int sockfd)
    {
        LOG_TRACE<<"deal_timer: timer: "<<timer;
        LOG_TRACE<<"deal_timer: sockfd: "<<sockfd;
        LOG_TRACE<<"call timer->cb_func(&users_timer[sockfd])";
        timer->cb_func(&users_timer[sockfd]);
        if (nullptr != timer)
        {
            LOG_TRACE<<" utils.m_timer_list.del_timer(timer)";
            utils.m_timer_list.del_timer(timer);
        }
    }
    bool WebServer::dealclientdata()
    {
        LOG_TRACE << "新客户的链接请求到达";
        struct sockaddr_in client_address;
        socklen_t client_addrlength = sizeof(client_address);
        if (0 == m_LISTENTrigmode)
        {
            LOG_TRACE << "0 == m_LISTENTrigmode: " << (0 == m_LISTENTrigmode);
            int connfd = accept(m_listenfd, (struct sockaddr *)&client_address, &client_addrlength);
            LOG_INFO << "accept ret connfd: " << connfd;
            if (connfd < 0)
            {
                LOG_ERROR << " accept error: " << strerror(errno);
                return false;
            }
            if (http_conn::m_user_count >= MAX_FD)
            {
                utils.show_error(connfd, "Internal server busy");
                LOG_ERROR << "Internal server busy: m_user_count: " << http_conn::m_user_count;
                return false;
            }
            LOG_TRACE<<"call timer(connfd,client_address)";
            timer(connfd, client_address);
        }
        else
        {
            LOG_TRACE << "0 != m_LISTENTrigmode: " << (0 != m_LISTENTrigmode);
            while (1)
            {
                int connfd = accept(m_listenfd, (struct sockaddr *)&client_address, &client_addrlength);
                LOG_INFO << "accept ret connfd: " << connfd;
                if (connfd < 0)
                {
                    LOG_ERROR << "accept error : " << strerror(errno);
                    break;
                }
                if (http_conn::m_user_count >= MAX_FD)
                {
                    utils.show_error(connfd, "Internal server busy");
                    LOG_ERROR << "Internal server busy m_user_count: " << http_conn::m_user_count;
                    break;
                }
                timer(connfd, client_address);
            }
            return false;
        }
        LOG_TRACE << " function end ";
        return true;
    }

    bool WebServer::dealwithsignal(bool &timeout, bool &stop_server)
    {
        LOG_INFO<<"call dealwithsignal timeout: "<<timeout<<" stop_server: "<<stop_server;
        int ret = 0;
        int sig;
        char signals[1024];
        ret = recv(m_pipefd[0], signals, sizeof(signals), 0);
        LOG_INFO<<"call recv:m_pipefd[0]:" <<m_pipefd[0]<<"  ret: "<<ret;
        if (ret == -1)
        {
            return false;
        }
        else if (ret == 0)
        {
            return false;
        }
        else
        {
            for (int i = 0; i < ret; ++i)
            {
                LOG_INFO<<"signals[i]: "<<static_cast<int>(signals[i]);
                LOG_INFO<<" SIGALRM: "<<14;
                LOG_INFO<<" SIGTERM: "<<15;
                switch (signals[i])
                {
                case SIGALRM: // 当使用alarm函数设置一个定时器后，当定时器时间到达，就会产生SIGALRM信号
                    timeout = true;
                    break;

                case SIGTERM: // SIGTERM是一种信号（Signal），用于在类 Unix 操作系统中请求一个进程终止
                    stop_server = true;
                    break;
                }
            }
        }
        LOG_TRACE<<" end ";
        return true;
    }
    void WebServer::dealwithread(int sockfd)
    {
        util_timer *timer = users_timer[sockfd].timer;
        LOG_TRACE<<"sockfd: "<<sockfd<<" timer: "<<timer;
        LOG_TRACE<<" m_actormode: "<<m_actormodel;
        // reactor
        if (1 == m_actormodel)
        {
            LOG_INFO<<"1 == actormodel";
            if (timer)
            {
                adjust_timer(timer);
            }

            // 若监测到读事件，将该事件放入请求队列
            LOG_TRACE<<"若监测到读事件，将该事件放入请求队列 call m_pool->append(users+sockfd)";
            m_pool->append(users + sockfd, 0);

            while (true)
            {
                if (1 == users[sockfd].improv)
                {
                    if (1 == users[sockfd].timer_flag)
                    {
                        deal_timer(timer, sockfd);
                        users[sockfd].timer_flag = 0;
                    }
                    users[sockfd].improv = 0;
                    break;
                }
            }
        }
        else
        {
            // proactor
            LOG_TRACE<<"(0 == m_actormodel) : proactor: 主动器";
            LOG_TRACE<<"sockfd: "<<sockfd<<" users[sockfd]: "<<&users[sockfd];
            if (users[sockfd].read_once())
            {
                LOG_INFO << "deal with the client ip: " << inet_ntoa(users[sockfd].get_address()->sin_addr);

                // 若监测到读事件，将该事件放入请求队列
                LOG_INFO<<"若监测到读事件，将该事件放入请求队列 m_pool->append_p(users+sockf)";
                m_pool->append_p(users + sockfd);

                if (timer)
                {
                    adjust_timer(timer);
                }
            }
            else
            {
                deal_timer(timer, sockfd);
            }
        }
    }

    void WebServer::dealwithwrite(int sockfd)
    {
        util_timer *timer = users_timer[sockfd].timer;
        // reactor
        if (1 == m_actormodel)
        {
            if (timer)
            {
                adjust_timer(timer);
            }

            m_pool->append(users + sockfd, 1);

            while (true)
            {
                if (1 == users[sockfd].improv)
                {
                    if (1 == users[sockfd].timer_flag)
                    {
                        deal_timer(timer, sockfd);
                        users[sockfd].timer_flag = 0;
                    }
                    users[sockfd].improv = 0;
                    break;
                }
            }
        }
        else
        {
            // proactor
            if (users[sockfd].write())
            {
                LOG_INFO << "send data to the client " << inet_ntoa(users[sockfd].get_address()->sin_addr);

                if (timer)
                {
                    adjust_timer(timer);
                }
            }
            else
            {
                deal_timer(timer, sockfd);
            }
        }
    }

    void WebServer::eventLoop()
    {
        bool timeout = false;
        bool stop_server = false;

        LOG_TRACE << "start runing";
        while (!stop_server)
        {
            LOG_TRACE << "call epoll_wait: ";
            int number = epoll_wait(m_epollfd, events, MAX_EVENT_NUMBER, -1);
            LOG_TRACE << "epoll_wait ret number  = " << number;
            if (number < 0 && errno != EINTR)
            {
                LOG_ERROR << "epoll failure";
                break;
            }

            for (int i = 0; i < number; i++)
            {
                int sockfd = events[i].data.fd;

                // 处理新到的客户连接

                if (sockfd == m_listenfd)
                {
                    LOG_TRACE << " 处理新到的客户连接: sockfd: " << sockfd;
                    LOG_TRACE << "m_listenfd : " << m_listenfd;
                    bool flag = dealclientdata();
                    if (false == flag)
                    {
                        continue;
                    }
                }
                else if (events[i].events & (EPOLLRDHUP | EPOLLHUP | EPOLLERR))
                {
                    // 服务器端关闭连接，移除对应的定时器
                    LOG_INFO<<"服务器端关闭连接，移除对应的定时器 ";
                    util_timer *timer = users_timer[sockfd].timer;
                    deal_timer(timer, sockfd);
                }

                else if ((sockfd == m_pipefd[0]) && (events[i].events & EPOLLIN))
                {
                    // 处理信号
                    LOG_INFO << " 处理信号";
                    bool flag = dealwithsignal(timeout, stop_server);
                    if (false == flag)
                    {
                        LOG_ERROR << "dealclientdata failure";
                    }
                }
                // 处理客户连接上接收到的数据
                else if (events[i].events & EPOLLIN)
                {
                    LOG_INFO<<"处理客户连接上接收到的数据";
                    dealwithread(sockfd);
                }
                else if (events[i].events & EPOLLOUT)
                {
                    LOG_INFO<<"写数据 ";
                    dealwithwrite(sockfd);
                }
            }
            if (timeout)
            {
                LOG_INFO<<"timeout: "<<timeout;
                LOG_INFO<<"call utils.timer_handler(): ";
                utils.timer_handler();
                LOG_INFO << "timer tick"; // 定时器滴答
                timeout = false;
            }
        }

        LOG_TRACE << " running stop ";
    }

}

/*
水平触发（Level Triggered，LT）
触发机制：只要文件描述符（FD）对应的缓冲区还有未处理的数据，或者还可以继续写入数据，epoll 就会持续触发该 FD 的事件。也就是说，只要条件满足（有数据可读或者可写），epoll 就会一直通知应用程序。
特点：
编程简单：开发人员不用过于关注数据的处理进度，只要有数据就会收到通知。
数据处理要求低：即使一次没有把缓冲区的数据读完，后续还会继续收到通知。

边缘触发（Edge Triggered，ET）
触发机制：只有在文件描述符对应的缓冲区状态发生变化时，epoll 才会触发该 FD 的事件。例如，当有新的数据到达或者原本不可写的缓冲区现在可以写入数据时，才会触发事件。一旦触发，应用程序必须一次性处理完所有数据，否则后续不会再收到通知。
特点：
效率高：相较于 LT 模式，ET 模式减少了不必要的事件触发，从而提高了系统的性能。
编程复杂：开发人员需要确保一次性处理完所有数据，否则可能会丢失数据。

struct linger 结构体用于设置套接字在关闭时的行为，它的定义位于 <sys/socket.h> 头文件中。
这个结构体常与 setsockopt 函数一起使用，以控制套接字关闭时的延迟和数据处理方式。


setsockopt 是一个在网络编程中非常重要的函数，它用于设置套接字（socket）的选项。下面详细解释 setsockopt(sockfd, SOL_SOCKET, SO_LINGER, &ling, sizeof(ling)) 这一调用。
函数原型
c
#include <sys/socket.h>

int setsockopt(int sockfd, int level, int optname, const void *optval, socklen_t optlen);
参数解释
sockfd：
这是一个整数类型的参数，代表要设置选项的套接字描述符。套接字描述符是在创建套接字时由系统返回的一个唯一标识，类似于文件描述符，用于后续对该套接字进行各种操作，如读写数据、设置选项等。例如，使用 socket() 函数创建套接字后会返回一个描述符，将其赋值给一个变量，之后就可以用这个变量作为 sockfd 来调用 setsockopt 函数。
level：
该参数指定了选项所在的协议层。SOL_SOCKET 表示要设置的是通用的套接字选项，这些选项不依赖于具体的协议（如 TCP 或 UDP），而是与套接字本身的行为相关。除了 SOL_SOCKET，还可能有其他的值，例如 IPPROTO_TCP 用于设置 TCP 协议相关的选项，IPPROTO_IP 用于设置 IP 协议相关的选项。
optname：
此参数指定了要设置的具体选项名称。SO_LINGER 是一个通用套接字选项，用于控制套接字关闭时的行为。当设置了 SO_LINGER 选项后，可以决定在调用 close() 函数关闭套接字时，是否等待所有未发送的数据都发送完毕，以及等待的时间。
optval：
这是一个指向包含选项值的缓冲区的指针。对于 SO_LINGER 选项，optval 指向一个 struct linger 类型的结构体，该结构体定义了 SO_LINGER 选项的具体值。struct linger 结构体通常定义如下：
c
struct linger {
    int l_onoff;    // 开关，0 表示关闭该选项，非 0 表示开启
    int l_linger;   // 延迟时间，单位为秒
};
l_onoff 字段用于开启或关闭 SO_LINGER 选项。当 l_onoff 为 0 时，SO_LINGER 选项被关闭，close() 函数会立即返回，未发送的数据会在后台继续发送；当 l_onoff 非 0 时，SO_LINGER 选项被开启，此时 l_linger 字段指定了在调用 close() 函数后，等待未发送数据发送完毕的最长时间。
l_linger 字段表示延迟时间。如果在 l_linger 时间内所有未发送的数据都发送完毕，close() 函数会正常返回；如果超过 l_linger 时间仍有数据未发送完毕，连接会被强制关闭，未发送的数据会丢失。
optlen：
该参数指定了 optval 所指向的缓冲区的长度。对于 SO_LINGER 选项，optlen 应该是 sizeof(struct linger)，以确保函数能够正确读取 struct linger 结构体中的信息。
示例代码
c
#include <stdio.h>
#include <sys/socket.h>
#include <unistd.h>

int main() {
    int sockfd = socket(AF_INET, SOCK_STREAM, 0);
    if (sockfd == -1) {
        perror("socket");
        return 1;
    }

    struct linger ling;
    ling.l_onoff = 1;  // 开启延迟关闭
    ling.l_linger = 10; // 设置延迟时间为 10 秒

    if (setsockopt(sockfd, SOL_SOCKET, SO_LINGER, &ling, sizeof(ling)) == -1) {
        perror("setsockopt");
        close(sockfd);
        return 1;
    }

    close(sockfd);
    return 0;
}





在上述示例中，创建了一个 TCP 套接字，然后定义了一个 struct linger 结构体并设置其 l_onoff 为 1（开启 SO_LINGER 选项），l_linger 为 10 秒（表示在调用 close() 函数后，最多等待 10 秒让未发送的数据发送完毕）。最后使用 setsockopt 函数将这些设置应用到套接字上。
返回值
如果函数调用成功，返回值为 0。
如果调用失败，返回值为 -1，并设置相应的 errno 错误码，可以使用 perror() 函数输出错误信息。
综上所述，setsockopt(sockfd, SOL_SOCKET, SO_LINGER, &ling, sizeof(ling)) 这一调用的作用是设置指定套接字的 SO_LINGER 选项，以控制套接字关闭时的行为。


 setsockopt(m_listenfd, SOL_SOCKET, SO_REUSEADDR, &flag, sizeof(flag));
在网络编程中，这段代码使用 setsockopt 函数为套接字设置 SO_REUSEADDR 选项。下面为你详细解释代码中各部分的含义。
代码整体功能
这段代码的主要功能是允许在同一地址和端口上重复绑定套接字。通常在服务器程序中，当服务器关闭后又迅速重启时，如果没有设置 SO_REUSEADDR 选项，可能会因为之前的连接还处于 TIME_WAIT 状态而导致新的服务器无法绑定到相同的地址和端口。设置该选项后就能避免这个问题。
代码逐行解释
int flag = 1;
定义一个整型变量 flag 并将其初始化为 1。在 setsockopt 函数里，flag 作为选项值的载体，当 flag 为 1 时，意味着开启对应的选项；若为 0，则表示关闭该选项。这里把 flag 设为 1，目的是开启 SO_REUSEADDR 选项。
setsockopt(m_listenfd, SOL_SOCKET, SO_REUSEADDR, &flag, sizeof(flag));
这是 setsockopt 函数的调用，下面详细解释其各个参数：
m_listenfd：
这是一个整数类型的参数，代表要设置选项的套接字描述符。套接字描述符是在创建套接字时由系统返回的一个唯一标识，类似于文件描述符，用于后续对该套接字进行各种操作，像读写数据、设置选项等。一般而言，m_listenfd 是通过 socket() 函数创建的用于监听连接的套接字描述符。
SOL_SOCKET：
此参数指定了选项所在的协议层。SOL_SOCKET 表示要设置的是通用的套接字选项，这些选项不依赖于具体的协议（如 TCP 或 UDP），而是与套接字本身的行为相关。
SO_REUSEADDR：
该参数指定了要设置的具体选项名称。SO_REUSEADDR 是一个通用套接字选项，其作用是允许在同一地址和端口上重复绑定套接字。开启这个选项后，即使之前的套接字连接还处于 TIME_WAIT 状态，新的套接字也能绑定到相同的地址和端口。
&flag：
这是一个指向包含选项值的缓冲区的指针。这里传递的是 flag 变量的地址，setsockopt 函数会从该地址读取选项值。由于 flag 被初始化为 1，所以实际上是开启了 SO_REUSEADDR 选项。
sizeof(flag)：
该参数指定了 &flag 所指向的缓冲区的长度。sizeof(flag) 计算出 flag 变量的字节大小，确保 setsockopt 函数能正确读取选项值。
示例代码
c
#include <stdio.h>
#include <sys/socket.h>
#include <arpa/inet.h>
#include <unistd.h>

int main() {
    int m_listenfd = socket(AF_INET, SOCK_STREAM, 0);
    if (m_listenfd == -1) {
        perror("socket");
        return 1;
    }

    int flag = 1;
    if (setsockopt(m_listenfd, SOL_SOCKET, SO_REUSEADDR, &flag, sizeof(flag)) == -1) {
        perror("setsockopt");
        close(m_listenfd);
        return 1;
    }

    struct sockaddr_in server_addr;
    server_addr.sin_family = AF_INET;
    server_addr.sin_addr.s_addr = INADDR_ANY;
    server_addr.sin_port = htons(8080);

    if (bind(m_listenfd, (struct sockaddr *)&server_addr, sizeof(server_addr)) == -1) {
        perror("bind");
        close(m_listenfd);
        return 1;
    }

    if (listen(m_listenfd, 5) == -1) {
        perror("listen");
        close(m_listenfd);
        return 1;
    }

    printf("Server is listening on port 8080...\n");

    close(m_listenfd);
    return 0;
}








在这个示例中，首先创建了一个 TCP 套接字，接着设置了 SO_REUSEADDR 选项，然后将套接字绑定到本地地址的 8080 端口并开始监听连接。
返回值
若函数调用成功，返回值为 0。
若调用失败，返回值为 -1，并且会设置相应的 errno 错误码，可使用 perror() 函数输出错误信息。
综上所述，这段代码通过 setsockopt 函数为套接字开启了 SO_REUSEADDR 选项，使得套接字能够在同一地址和端口上重复绑定。



socketpair 函数的原型如下：
c
#include <sys/socket.h>

int socketpair(int domain, int type, int protocol, int sockfd[2]);
socketpair 函数的主要作用是创建一对相互连接的套接字，
这两个套接字可以用于在同一进程内的不同线程或者不同进程之间进行双向通信。
这对套接字就像是一个管道，数据可以在两个端点之间双向流动。
参数解释
PF_UNIX：
domain 参数指定了套接字的协议族。PF_UNIX（也可以使用 AF_UNIX，在很多系统中二者是等价的）表示使用 Unix 域套接字协议族。
Unix 域套接字主要用于在同一台主机上的进程间通信，相比于网络套接字，它不涉及网络协议栈，通信效率更高，
并且可以传递文件描述符等特殊信息。
SOCK_STREAM：
type 参数指定了套接字的类型。SOCK_STREAM 表示创建的是面向连接的流式套接字，
提供可靠的、面向连接的、基于字节流的通信方式，类似于 TCP 套接字的通信特性。
数据在传输过程中不会丢失、乱序，并且会保证数据的完整性。
0：
protocol 参数指定了使用的具体协议。当该参数为 0 时，表示使用默认的协议。
对于 PF_UNIX 协议族和 SOCK_STREAM 类型的套接字，默认协议是适合流式通信的协议。
m_pipefd：
sockfd 是一个整型数组，长度为 2。
socketpair 函数会将创建的两个相互连接的套接字的文件描述符分别存储在 sockfd[0] 和 sockfd[1] 中。
这两个文件描述符就代表了这对套接字的两个端点，进程可以通过这两个文件描述符进行数据的读写操作。
返回值解释
ret：
socketpair 函数调用成功时返回 0，表示成功创建了一对相互连接的套接字。
如果调用失败，返回 -1，并设置相应的 errno 错误码，用于指示具体的错误原因。常见的错误包括内存不足、权限问题等。
示例代码
c
#include <stdio.h>
#include <sys/socket.h>
#include <unistd.h>

int main() {
    int m_pipefd[2];
    int ret = socketpair(PF_UNIX, SOCK_STREAM, 0, m_pipefd);
    if (ret == -1) {
        perror("socketpair");
        return 1;
    }

    // 示例：向一个套接字写入数据，从另一个套接字读取数据
    const char *message = "Hello, socketpair!";
    ssize_t sent = write(m_pipefd[0], message, sizeof(message));
    if (sent == -1) {
        perror("write");
        close(m_pipefd[0]);
        close(m_pipefd[1]);
        return 1;
    }

    char buffer[100];
    ssize_t received = read(m_pipefd[1], buffer, sizeof(buffer));
    if (received == -1) {
        perror("read");
        close(m_pipefd[0]);
        close(m_pipefd[1]);
        return 1;
    }

    buffer[received] = '\0';
    printf("Received: %s\n", buffer);

    close(m_pipefd[0]);
    close(m_pipefd[1]);
    return 0;
}






在上述示例中，首先调用 socketpair 函数创建了一对 Unix 域流式套接字，然后向其中一个套接字写入数据，
再从另一个套接字读取数据，最后关闭这两个套接字。
综上所述，ret = socketpair(PF_UNIX, SOCK_STREAM, 0, m_pipefd);
这行代码的作用是创建一对用于同一主机上进程间或线程间双向通信的 Unix 域流式套接字，
并将它们的文件描述符存储在 m_pipefd 数组中。


SIGPIPE 信号
含义
SIGPIPE 是一个在网络编程和管道操作中常见的信号，其编号通常为 13 。
当进程尝试向一个已经关闭写端的管道或者一个已经关闭连接的套接字写入数据时，就会收到 SIGPIPE 信号。
触发场景
管道操作：在使用管道进行进程间通信时，如果读端进程已经关闭了管道的读端，而写端进程还在尝试向管道写入数据，
那么写端进程就会收到 SIGPIPE 信号。
网络编程：在 TCP 连接中，如果对端已经关闭了连接，而本端进程还在尝试向该连接发送数据，就会触发 SIGPIPE 信号。
默认行为
SIGPIPE 信号的默认行为是终止进程。这意味着如果程序没有对 SIGPIPE 信号进行处理，当触发该信号时，程序会直接退出。
示例代码
c
#include <stdio.h>
#include <signal.h>
#include <unistd.h>

int main() {
    int pipefd[2];
    if (pipe(pipefd) == -1) {
        perror("pipe");
        return 1;
    }

    // 关闭读端
    close(pipefd[0]);

    // 尝试向已关闭读端的管道写入数据，会触发 SIGPIPE 信号
    write(pipefd[1], "test", 4);

    return 0;
}
在这个示例中，创建了一个管道，然后关闭了管道的读端，接着尝试向管道写入数据，此时就会触发 SIGPIPE 信号，由于没有对该信号进行处理，程序会终止。
SIG_IGN
含义
SIG_IGN 是一个特殊的信号处理函数指针，它是 signal 或 sigaction 函数用于设置信号处理方式时的一个常量。
SIG_IGN 代表忽略该信号，也就是当进程接收到指定的信号时，不做任何处理，直接忽略该信号。
使用场景
在很多情况下，我们不希望某些信号导致程序终止，此时可以使用 SIG_IGN 来忽略这些信号。
例如，在网络编程中，为了避免 SIGPIPE 信号导致程序异常退出，通常会选择忽略该信号。
示例代码
c
#include <stdio.h>
#include <signal.h>
#include <unistd.h>

int main() {
    // 忽略 SIGPIPE 信号
    signal(SIGPIPE, SIG_IGN);

    int pipefd[2];
    if (pipe(pipefd) == -1) {
        perror("pipe");
        return 1;
    }

    // 关闭读端
    close(pipefd[0]);

    // 尝试向已关闭读端的管道写入数据，由于忽略了 SIGPIPE 信号，write 会返回 -1 并设置 errno 为 EPIPE
    ssize_t result = write(pipefd[1], "test", 4);
    if (result == -1) {
        perror("write");
    }

    return 0;
}






在这个示例中，使用 signal 函数将 SIGPIPE 信号的处理方式设置为 SIG_IGN，即忽略该信号。之后尝试向已关闭读端的管道写入数据，此时不会触发程序终止，write 函数会返回 -1 并设置 errno 为 EPIPE，程序可以根据这个错误码进行相应的处理。
总结
SIGPIPE 是一个在管道和网络编程中常见的信号，当向已关闭的管道或连接写入数据时会触发，默认行为是终止进程。
SIG_IGN 是一个用于忽略信号的常量，可以通过 signal 或 sigaction 函数将信号的处理方式设置为 SIG_IGN，从而避免信号对程序的影响。


C 语言中的 recv 函数
在 C 语言里，recv 函数在 <sys/socket.h> 头文件中定义，用于从套接字接收数据。
函数原型
c
ssize_t recv(int sockfd, void *buf, size_t len, int flags);

参数解释
sockfd：表示套接字描述符，即要接收数据的套接字。
buf：是一个指向缓冲区的指针，用于存储接收到的数据。
len：代表缓冲区的大小，也就是最多接收的字节数。
flags：用于指定接收数据的方式，一般设为 0。
返回值
返回实际接收到的字节数，若发生错误则返回 -1。要是连接关闭，就返回 0。
*/