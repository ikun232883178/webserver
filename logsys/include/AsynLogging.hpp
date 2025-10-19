
// C++ STL
#include<atomic>
#include<string>
#include<memory>
#include<thread>
#include<mutex>
#include<condition_variable>
#include<vector>
using namespace std;
// owner
#include "LogFile.hpp"
#include "CountDownLatch.hpp"
#ifndef ASYN_LOGGING_HPP
#define ASYN_LOGGING_HPP
/*
    AsynLogging 实现了异步日志记录机制：主程序通过 append 
    方法提交日志数据后，无需等待日志实际写入磁盘，而是由专门
    的工作线程在后台处理写入操作，从而减少日志记录对主程序流程的阻塞。
*/
namespace tulun
{
    class AsynLogging
    {
    private:
        void workthreadfunc();//工作线程的入口函数，负责后台处理日志数据（从缓冲区读取并写入文件）异步日志的核心逻辑
    private:
        const int flushInterval_; // 3s;日志刷新间隔（注释标注为3秒），工作线程会定期将缓冲区的数据写入磁盘
        std::atomic<bool> running_;//原子变量，标记日志系统是否运行（线程安全的状态控制）。
        const std::string basename_;//日志文件的基础名称（用于生成实际日志文件名，如加时间戳、序号等）。
        const size_t rollSize_;//日志文件滚动阈值（默认 128KB），当单个日志文件大小达到该值时，会创建新文件（避免单文件过大）。
        std::unique_ptr< std::thread > pthread_;//指向工作线程的智能指针，管理后台写入线程的生命周期。
        std::mutex mutex_;//互斥锁，用于保护多线程（主程序与工作线程）对缓冲区的并发访问。
        std::condition_variable cond_;//条件变量，配合互斥锁实现工作线程的等待 / 唤醒机制（如无数据时等待，有数据或超时后唤醒）。
        std::string currentBuffer_;//当前活跃的日志缓冲区，主程序通过 append 方法将日志数据写入此缓冲区。
        std::vector<std::string> buffers_;//已填满的缓冲区队列，当 currentBuffer_ 满后，会被移入此队列，等待工作线程处理。
        tulun::LogFile output_;//日志文件操作对象，负责实际将日志数据写入磁盘文件（封装了文件创建、滚动、写入等逻辑）。
        tulun::CountDownLatch latch_;//倒计时锁存器，用于确保工作线程初始化完成后，主程序才继续执行（避免主程序先写入数据而工作线程未就绪）。

    public:
        AsynLogging(const std::string &basename,
                    const size_t rollSize = 1024*128,
                    int flushInterval = 3);//初始化日志系统：指定日志基础名称、文件滚动大小、刷新间隔。
        ~AsynLogging();
        void append(const std::string &msg);
        void append(const char *msg, const size_t len);
        void start();
        void stop();
        void flush();
    };
}
#endif