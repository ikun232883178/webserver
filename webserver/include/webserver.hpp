
#include <string>
using namespace std;

#include <sys/epoll.h>  // epoll_event;
#include <netinet/in.h> // sockaddr_in

#include "threadpool.hpp"
#include "http_conn.hpp"

#ifndef WEB_SERVER_HPP
#define WEB_SERVER_HPP

namespace tulun
{
    const int MAX_FD = 65536;           // 最大文件描述符
    const int MAX_EVENT_NUMBER = 10000; // 最大事件数
    const int TIMESLOT = 5;             // 最小超时单位

    class WebServer
    {

    public:
        int m_port;
        char *m_root;
        int m_log_write;
        int m_close_log;
        int m_actormodel;

        int m_pipefd[2];
        int m_epollfd;
        http_conn *users;

        // 数据库相关
        tulun::connection_pool *m_connpool;
        std::string m_user;         // 登陆数据库用户名
        std::string m_password;     // 登陆数据库密码
        std::string m_databasename; // 使用数据库名
        int m_sql_num;

        // 线程池相关
        tulun::threadpool<http_conn> *m_pool;
        int m_thread_num;

        // epoll_event 相关
        epoll_event events[MAX_EVENT_NUMBER];

        int m_listenfd;
        int m_OPT_LINGER;
        int m_TRIGMode; // ET ; LT
        int m_LISTENTrigmode;
        int m_CONNTrigmode;

        // 定时器相关
        tulun::client_data *users_timer;
        tulun::Utils utils;

    public:
        WebServer();
        ~WebServer();

        void init(int port, const std::string &user, std::string &password,
                  const std::string &databasename, int log_write, int opt_linger,
                   int trigmode, int sql_num, int thread_num, int close_log, int actor_model);
        void thread_pool();
        void sql_pool();
        void log_write();
        void trig_mode();
        void eventListen();
        void eventLoop();
        void timer(int connfd, const struct sockaddr_in &client_address);
        void adjust_timer(tulun::util_timer *timer);           // 调整
        void deal_timer(tulun::util_timer *timer, int sockfd); // 分配,

        bool dealclientdata();
        bool dealwithsignal(bool &timeout, bool &stop_sever); // 处理信号
        void dealwithread(int sockfd);
        void dealwithwrite(int sockfd);
    };

}

#endif