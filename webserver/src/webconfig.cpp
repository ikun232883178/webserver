

#include <getopt.h>
#include <stdlib.h>
#include "webconfig.hpp"

namespace tulun
{
    // int PORT;           // 端口号
    // int LOGWrite;       // 日志写入方式
    // int TRIGMode;       // 触发组合模式
    // int LISTENTrigmode; // listenfd触发模式
    // int CONNTrigmode;   // connfd触发模式
    // int OPT_LINGER;     // 优雅关闭链接
    // int sql_num;        // 数据库连接池数量
    // int thread_num;     // 线程池内的线程数量
    // int close_log;      // 是否关闭日志
    // int actor_model;    // 并发模型选择
    // struct Config

    Config::Config()
    {
        PORT = 9006; //端口号,默认9006
        LOGWrite = 0;       //  日志写入方式，默认同步
        TRIGMode = 0;       // 触发组合模式,默认listenfd LT + connfd LT
        LISTENTrigmode = 0; // listenfd触发模式，默认LT
        CONNTrigmode = 0;   // connfd触发模式，默认LT
        OPT_LINGER = 0;     // 优雅关闭链接，默认不使用
        sql_num = 0;        // 数据库连接池数量,默认8
        thread_num = 4;     // 线程池内的线程数量,默认 4
        close_log = 0;      // 关闭日志,默认不关闭
        actor_model = 0;    // 并发模型,默认是proactor
    }
    Config::~Config()
    {
    }
    void Config::parse_arg(int argc, char *argv[])
    {
        int opt;
        const char *str = "p:l:m:o:s:t:c:a:";
        while ((opt = getopt(argc, argv, str)) != -1)
        {
            switch (opt)
            {
            case 'p':
            {
                PORT = atoi(optarg);
                break;
            }
            case 'l':
            {
                LOGWrite = atoi(optarg);
                break;
            }
            case 'm':
            {
                TRIGMode = atoi(optarg);
                break;
            }
            case 'o':
            {
                OPT_LINGER = atoi(optarg);
                break;
            }
            case 's':
            {
                sql_num = atoi(optarg);
                break;
            }
            case 't':
            {
                thread_num = atoi(optarg);
                break;
            }
            case 'c':
            {
                close_log = atoi(optarg);
                break;
            }
            case 'a':
            {
                actor_model = atoi(optarg);
                break;
            }
            default:
                break;
            }
        }
    }

} // namespace tulun

/*

Proactor 模式是一种用于处理异步 I/O 操作的设计模式，它在网络编程和高性能 I/O 处理中发挥着重要作用。下面从基本概念、工作原理、与 Reactor 模式对比、优缺点、应用场景和示例代码等方面详细介绍 Proactor 模式。
基本概念
Proactor 模式是一种事件驱动的设计模式，它基于异步 I/O 模型，将 I/O 操作的发起和完成都交给操作系统内核处理。在该模式中，应用程序只需发起一个异步 I/O 请求，内核会在 I/O 操作完成后通知应用程序，应用程序可以直接处理操作结果，而无需在操作进行过程中进行干预。
工作原理
发起异步 I/O 请求：应用程序向操作系统内核发起一个异步 I/O 请求，同时指定一个完成处理程序（回调函数）。
内核处理 I/O 操作：操作系统内核接收到请求后，负责实际的 I/O 操作，如从磁盘读取数据或从网络接收数据。
操作完成通知：当 I/O 操作完成后，内核会调用应用程序预先指定的完成处理程序，将操作结果传递给应用程序。
处理操作结果：应用程序在完成处理程序中对操作结果进行处理，如解析数据、更新状态等。
与 Reactor 模式对比
Reactor 模式：是一种同步 I/O 多路复用模型，应用程序注册对 I/O 事件的关注，当事件发生时，事件多路分离器（如 select、poll、epoll 等）会通知应用程序，应用程序再进行相应的 I/O 操作。Reactor 模式中，应用程序需要主动发起和处理 I/O 操作。
Proactor 模式：基于异步 I/O 模型，应用程序只需发起异步 I/O 请求，I/O 操作由内核完成，操作完成后内核通知应用程序处理结果。Proactor 模式中，应用程序不需要主动进行 I/O 操作，而是专注于处理操作结果。
优缺点
优点
高性能：由于 I/O 操作由内核异步处理，应用程序可以在 I/O 操作进行的同时处理其他任务，提高了系统的并发性能和响应速度。
资源利用率高：避免了线程在 I/O 操作上的阻塞，减少了线程的创建和销毁开销，提高了系统资源的利用率。
简化编程模型：应用程序只需关注 I/O 操作的结果，无需处理复杂的 I/O 操作过程，简化了编程模型。
缺点
平台依赖性强：不同的操作系统对异步 I/O 的支持和实现方式不同，导致 Proactor 模式的实现具有较强的平台依赖性。
调试和维护复杂：由于异步操作的特性，调试和维护 Proactor 模式的代码相对复杂，需要对异步编程有深入的理解。
应用场景
高性能网络服务器：如 Web 服务器、数据库服务器等，需要处理大量的并发连接和 I/O 操作，Proactor 模式可以显著提高服务器的性能和吞吐量。
实时系统：在实时系统中，需要快速响应 I/O 事件，Proactor 模式的异步特性可以满足实时性要求。
*/