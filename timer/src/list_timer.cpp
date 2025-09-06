
#include <sys/epoll.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <signal.h>
#include <fcntl.h>
#include <errno.h>
#include <unistd.h>

#include <string.h>
#include <assert.h>

#include"Logger.hpp"
#include "list_timer.hpp"
#include "http_conn.hpp"

namespace tulun
{
    sort_timer_list::sort_timer_list()
    {
        head = NULL;
        tail = NULL;
    }
    sort_timer_list::~sort_timer_list()
    {
        util_timer *tmp = head;
        while (tmp)
        {
            head = tmp->next;
            delete tmp;
            tmp = head;
        }
    }

    void sort_timer_list::add_timer(util_timer *timer)
    {
        if (!timer)
        {
            return;
        }
        if (!head)
        {
            head = tail = timer;
            return;
        }
        if (timer->expire < head->expire)
        {
            timer->next = head;
            head->prev = timer;
            head = timer;
            return;
        }
        add_timer(timer, head);
    }
    void sort_timer_list::adjust_timer(util_timer *timer)
    {
        if (!timer)
        {
            return;
        }
        util_timer *tmp = timer->next;
        if (!tmp || (timer->expire < tmp->expire))
        {
            return;
        }
        if (timer == head)
        {
            head = head->next;
            head->prev = NULL;
            timer->next = NULL;
            add_timer(timer, head);
        }
        else
        {
            timer->prev->next = timer->next;
            timer->next->prev = timer->prev;
            add_timer(timer, timer->next);
        }
    }
    void sort_timer_list::del_timer(util_timer *timer)
    {
        if (!timer)
        {
            return;
        }
        if ((timer == head) && (timer == tail))
        {
            delete timer;
            head = NULL;
            tail = NULL;
            return;
        }
        if (timer == head)
        {
            head = head->next;
            head->prev = NULL;
            delete timer;
            return;
        }
        if (timer == tail)
        {
            tail = tail->prev;
            tail->next = NULL;
            delete timer;
            return;
        }
        timer->prev->next = timer->next;
        timer->next->prev = timer->prev;
        delete timer;
    }
    void sort_timer_list::tick()
    {
        LOG_TRACE<<"tick: head "<<head;
        if (!head)
        {
            return;
        }

        time_t cur = time(NULL);
        util_timer *tmp = head;
        while (tmp)
        {
            if (cur < tmp->expire)
            {
                break;
            }
            LOG_INFO<<"while(tmp): tmp user_data->sockfd: "<<tmp->user_data->sockfd;
            tmp->cb_func(tmp->user_data);
            head = tmp->next;
            if (head)
            {
                head->prev = NULL;
            }
            delete tmp;
            tmp = head;
        }
    }

    void sort_timer_list::add_timer(util_timer *timer, util_timer *lst_head)
    {
        util_timer *prev = lst_head;
        util_timer *tmp = prev->next;
        while (tmp)
        {
            if (timer->expire < tmp->expire)
            {
                prev->next = timer;
                timer->next = tmp;
                tmp->prev = timer;
                timer->prev = prev;
                break;
            }
            prev = tmp;
            tmp = tmp->next;
        }
        if (!tmp)
        {
            prev->next = timer;
            timer->prev = prev;
            timer->next = NULL;
            tail = timer;
        }
    }

    void Utils::init(int timeslot)
    {
        m_TIMESLOT = timeslot;
    }

    // 对文件描述符设置非阻塞
    int Utils::setnonblocking(int fd)
    {
        int old_option = fcntl(fd, F_GETFL);
        int new_option = old_option | O_NONBLOCK;
        fcntl(fd, F_SETFL, new_option);
        return old_option;
    }

    // 将内核事件表注册读事件，ET模式，选择开启EPOLLONESHOT
    void Utils::addfd(int epollfd, int fd, bool one_shot, int TRIGMode)
    {
        LOG_TRACE<<"addfd func epollfd: "<<epollfd<<" fd: "<<fd<<" one_shot: "<<one_shot<<" TRIGMode: "<<TRIGMode;
     
        epoll_event event;
        event.data.fd = fd;

        if (1 == TRIGMode)
            event.events = EPOLLIN | EPOLLET | EPOLLRDHUP;
        else
            event.events = EPOLLIN | EPOLLRDHUP;

        if (one_shot)
            event.events |= EPOLLONESHOT;
        epoll_ctl(epollfd, EPOLL_CTL_ADD, fd, &event);
        setnonblocking(fd);
        LOG_TRACE<<"function end";
    }

    // 信号处理函数
    void Utils::sig_handler(int sig)
    {
        // 为保证函数的可重入性，保留原来的errno
        int save_errno = errno;
        int msg = sig;
        send(u_pipefd[1], (char *)&msg, 1, 0);
        errno = save_errno;
    }

    // 设置信号函数
    void Utils::addsig(int sig, void(handler)(int), bool restart)
    {
        struct sigaction sa;
        memset(&sa, '\0', sizeof(sa));
        sa.sa_handler = handler;
        if (restart)
            sa.sa_flags |= SA_RESTART;
        sigfillset(&sa.sa_mask);
        assert(sigaction(sig, &sa, NULL) != -1);
    }

    // 定时处理任务，重新定时以不断触发SIGALRM信号
    void Utils::timer_handler()
    {
        LOG_INFO<<"in timer_handler: call m_timer_list.tick(): ";
        m_timer_list.tick();
        alarm(m_TIMESLOT);
    }

    void Utils::show_error(int connfd, const char *info)
    {
        send(connfd, info, strlen(info), 0);
        close(connfd);
    }

    int *Utils::u_pipefd = 0;
    int Utils::u_epollfd = 0;

    class Utils;
    void cb_func(client_data *user_data)
    {
        LOG_INFO<<"user_data: "<<user_data->sockfd;
        LOG_INFO<<" epoll_ctl(Utils::u_epollfd, EPOLL_CTL_DEL, user_data->sockfd, 0)";
        epoll_ctl(Utils::u_epollfd, EPOLL_CTL_DEL, user_data->sockfd, 0);
        assert(user_data);
        close(user_data->sockfd);

        http_conn::m_user_count--;
        LOG_INFO<<"http_conn::m_user_count: "<<http_conn::m_user_count;
    }

} // namespace tulun

/*
F_GETFD 和 F_GETFL 都是在使用 fcntl 系统调用时用到的命令，它们的作用和用途有所不同，下面为你详细介绍：
基本功能概述
F_GETFD：它的作用是获取文件描述符的文件描述符标志。
文件描述符标志和特定的文件描述符绑定，并且每个文件描述符都有自己独立的一套标志。

F_GETFL：该命令用于获取文件状态标志。文件状态标志和打开的文件表项相关联，
也就是说，只要是共享同一个文件表项的所有文件描述符，都会共享相同的文件状态标志。
具体区别
1. 标志含义
F_GETFD：目前只有一个有效的标志，即 FD_CLOEXEC。当这个标志被设置时，在执行 exec 系列函数时，该文件描述符会自动关闭。这能避免子进程继承不需要的文件描述符。
F_GETFL：它获取的文件状态标志包含了打开文件时使用的标志，例如 O_RDONLY（只读打开）、O_WRONLY（只写打开）、O_RDWR（读写打开）、O_APPEND（追加模式）、O_NONBLOCK（非阻塞模式）等。
2. 应用场景
F_GETFD：通常在需要控制子进程是否继承文件描述符时使用。
比如，在多进程编程中，父进程打开了一些文件描述符，
但不希望子进程在执行新程序时继承这些描述符，就可以设置 FD_CLOEXEC 标志。
F_GETFL：常用于查询文件的打开模式和状态，
以便根据不同的状态进行相应的操作。
例如，判断文件是否以非阻塞模式打开，从而决定后续的读写操作策略。

下面是一个简单的示例，展示了如何使用 F_GETFD 和 F_GETFL：
c
#include <stdio.h>
#include <fcntl.h>
#include <unistd.h>

int main() {
    int fd = open("test.txt", O_RDONLY);
    if (fd == -1) {
        perror("open");
        return 1;
    }

    // 获取文件描述符标志
    int fd_flags = fcntl(fd, F_GETFD);
    if (fd_flags == -1) {
        perror("fcntl F_GETFD");
        close(fd);
        return 1;
    }
    printf("File descriptor flags: %d\n", fd_flags);

    // 获取文件状态标志
    int fl_flags = fcntl(fd, F_GETFL);
    if (fl_flags == -1) {
        perror("fcntl F_GETFL");
        close(fd);
        return 1;
    }
    printf("File status flags: %d\n", fl_flags);

    close(fd);
    return 0;
}





在这个示例中，首先打开一个文件，然后分别使用 F_GETFD 和 F_GETFL 命令获取文件描述符标志和文件状态标志，并将其打印输出。
综上所述，F_GETFD 用于管理文件描述符在 exec 时的行为，而 F_GETFL 用于查询文件的打开模式和状态。

EPOLLONESHOT 是 Linux 系统中 epoll 机制里的一个重要标志，
epoll 是一种高效的 I/O 多路复用技术，可用于监控多个文件描述符上的 I/O 事件。
接下来会从其作用、使用场景、示例代码等方面详细介绍 EPOLLONESHOT。
作用
当一个文件描述符被设置了 EPOLLONESHOT 标志后，
epoll 会在该文件描述符上的某个事件发生并通知应用程序之后，
将该文件描述符从 epoll 实例的监控列表中移除。
这意味着，这个文件描述符后续即便还有新的事件产生，
epoll 也不会再向应用程序发出通知。
使用场景
避免多线程并发问题：
在多线程程序里，若多个线程同时对同一个文件描述符进行操作，
可能会引发竞态条件。
借助 EPOLLONESHOT 标志，能够保证在某个事件被处理期间，
不会有其他线程同时对该文件描述符进行操作，从而避免并发问题。
确保事件处理的完整性：
当一个事件需要完整处理时，设置 EPOLLONESHOT 可以保证在处理这个事件的过程中，
不会被同一文件描述符上的其他事件干扰。
示例代码
*/