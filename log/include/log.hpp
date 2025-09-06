

#include <iostream>
#include <string>
#include <thread>
#include <memory>
using namespace std;
#include "block_queue.hpp"

#ifndef LOG_HPP
#define LOG_HPP

namespace tulun
{
    static const int slen = 128;
    static const int mlen = 256;
    class Log
    {
    private:
        char dir_name[slen]; // 路径名
        char log_name[slen]; // log文件名
        int m_split_lines;   // 日志文件的最大行数
        int m_log_buf_size;  // 日志缓冲区大小
        long long m_count;   // 日志行数记录
        int m_today;         // 因为按天分类,记录当前时间是那一天
        FILE *m_fp;          // 打开log的文件指针
        std::unique_ptr<char[]> m_buf;
        std::shared_ptr<tulun::block_queue<string>> m_log_queue;
        bool m_is_async; // 是否同步标志位
        std::unique_ptr<std::thread> m_thread;
        std::mutex m_mutex;
        static int m_close_log;

    private:
        Log();
        virtual ~Log();
        void async_write_log()
        {
            std::string single_log;
            while (!m_close_log &&  m_log_queue->pop(single_log))
            {
                std::lock_guard<std::mutex> lock(m_mutex);
                fputs(single_log.c_str(), m_fp);
            }
        }

    public:
        static int get_close_log()
        {
            return m_close_log;
        }
        static Log *get_instance()
        {
            static Log instance;
            return &instance;
        }
        // static void *flush_log_thread(void *args)
        static void flush_log_thread(void)
        {
            Log::get_instance()->async_write_log();
        }
        bool init(const char *filename, int close_log = 0, int log_buf_size = 1024 * 8,
                  int split_lines = 50000, int max_queue_size = 0);

        void write_log(int level, const char *format, ...);
        void flush(void);
    };
#if 0 
#define LOG_TRACE(format, ...)                                    \
    if (0 == tulun::Log::get_close_log())                                         \
    { \
        tulun::Log::get_instance()->write_log(0,"%s %s %d ",__FILE__,__func__,__LINE__);  \
        tulun::Log::get_instance()->write_log(0, format, ##__VA_ARGS__); \
        tulun::Log::get_instance()->flush();                             \
    }

#define LOG_DEBUG(format, ...)                                    \
    if (0 == tulun::Log::get_close_log())                                         \
    {   \
        tulun::Log::get_instance()->write_log(1,"%s %s %d ",__FILE__,__func__,__LINE__);  \
        tulun::Log::get_instance()->write_log(1, format, ##__VA_ARGS__); \
        tulun::Log::get_instance()->flush();                             \
    }

#define LOG_INFO(format, ...)                                     \
    if (0 == tulun::Log::get_close_log())                                         \
    {                  \
        tulun::Log::get_instance()->write_log(2,"%s %s %d ",__FILE__,__func__,__LINE__);  \
        tulun::Log::get_instance()->write_log(2, format, ##__VA_ARGS__); \
        tulun::Log::get_instance()->flush();                             \
    }

#define LOG_WARN(format, ...)                                     \
    if (0 == tulun::Log::get_close_log())                                         \
    {                                                             \
        tulun::Log::get_instance()->write_log(3,"%s %s %d ",__FILE__,__func__,__LINE__);  \
        tulun::Log::get_instance()->write_log(3, format, ##__VA_ARGS__); \
        tulun::Log::get_instance()->flush();                             \
    }

#define LOG_ERROR(format, ...)                                    \
    if (0 == tulun::Log::get_close_log())                                         \
    {                                                             \
        tulun::Log::get_instance()->write_log(4,"%s %s %d ",__FILE__,__func__,__LINE__);  \
        tulun::Log::get_instance()->write_log(4, format, ##__VA_ARGS__); \
        tulun::Log::get_instance()->flush();                             \
    }

#define LOG_FATAL(format, ...)                                    \
    if (0 == tulun::Log::get_close_log())                                         \
    {                                                             \
        tulun::Log::get_instance()->write_log(5,"%s %s %d ",__FILE__,__func__,__LINE__);  \
        tulun::Log::get_instance()->write_log(5, format, ##__VA_ARGS__); \
        tulun::Log::get_instance()->flush();                             \
    }
#endif
} // namespace tulun

#endif