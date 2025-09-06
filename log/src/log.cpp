
#include <sys/time.h>

#include <time.h>
#include <string.h>
#include <stdarg.h>

#include "log.hpp"

namespace tulun
{
    int Log::m_close_log = 0;

    Log::Log()
    {
        m_count = 0;
        m_is_async = false;
        m_fp = nullptr;
    }
    Log::~Log()
    {
        m_close_log = 1;
        if(m_thread)
        {
            m_thread->join();
        }
        m_thread.reset();
        if (nullptr != m_fp)
        {
            fclose(m_fp);
        }
        m_fp = nullptr;
    }
    bool Log::init(const char *filename, int close_log,
                   int log_buf_size, int split_lines, int max_queue_size)
    {
        if (max_queue_size >= 1)
        {
            m_is_async = true;
            m_log_queue.reset(new tulun::block_queue<string>(max_queue_size));
            m_thread.reset(new std::thread(&Log::flush_log_thread));
        }
        m_close_log = close_log;
        m_log_buf_size = log_buf_size;
        m_buf.reset(new char[m_log_buf_size]);
        m_split_lines = split_lines;

        time_t t = time(NULL);
        struct tm *sys_tm = localtime(&t);
        struct tm my_tm = *sys_tm;

        const char *p = strrchr(filename, '/');
        char log_full_name[mlen] = {0};
        if (p == NULL)
        {
            snprintf(log_full_name, sizeof(log_full_name), "%d_%02d_%02d_%s", my_tm.tm_year + 1900, my_tm.tm_mon + 1, my_tm.tm_mday, filename);
        }
        else
        {
            strcpy(log_name, p + 1);
            strncpy(dir_name, filename, p - filename + 1);
            snprintf(log_full_name, sizeof(log_full_name), "%s%d_%02d_%02d_%s", dir_name, my_tm.tm_year + 1900, my_tm.tm_mon + 1, my_tm.tm_mday, log_name);
        }

        m_today = my_tm.tm_mday;

        m_fp = fopen(log_full_name, "a");
        if (nullptr == m_fp)
        {
            return false;
        }
        return true;
    }
    void Log::write_log(int level, const char *format, ...)
    {
        struct timeval now = {0, 0};
        gettimeofday(&now, nullptr);
        time_t t = now.tv_sec;
        struct tm *sys_tm = localtime(&t);
        struct tm my_tm = *sys_tm;
        char s[slen] = {0};
        switch (level)
        {
        case 0:
            strcpy(s, "[trace]:");
            break;
        case 1:
            strcpy(s, "[debug]:");
            break;
        case 2:
            strcpy(s, "[info]:");
            break;
        case 3:
            strcpy(s, "[warn]:");
            break;
        case 4:
            strcpy(s, "[error]:");
            break;
        case 5:
            strcpy(s, "[fatal]:");
            break;
        }

        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_count++;

            if (m_today != my_tm.tm_mday || m_count % m_split_lines == 0) // everyday log
            {

                char new_log[256] = {0};
                fflush(m_fp);
                fclose(m_fp);
                char tail[16] = {0};

                snprintf(tail, 16, "%d_%02d_%02d_", my_tm.tm_year + 1900, my_tm.tm_mon + 1, my_tm.tm_mday);

                if (m_today != my_tm.tm_mday)
                {
                    snprintf(new_log, 255, "%s%s%s", dir_name, tail, log_name);
                    m_today = my_tm.tm_mday;
                    m_count = 0;
                }
                else
                {
                    snprintf(new_log, 255, "%s%s%s.%lld", dir_name, tail, log_name, m_count / m_split_lines);
                }
                m_fp = fopen(new_log, "a");
            }
        }

        va_list valst;
        va_start(valst, format);
        string log_str;
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            // 写入的具体时间内容格式
            int n = snprintf(m_buf.get(), 48, "%d-%02d-%02d %02d:%02d:%02d.%06ld %s ",
                             my_tm.tm_year + 1900, my_tm.tm_mon + 1, my_tm.tm_mday,
                             my_tm.tm_hour, my_tm.tm_min, my_tm.tm_sec, now.tv_usec, s);

            int m = vsnprintf(m_buf.get() + n, m_log_buf_size - 1, format, valst);
            m_buf[n + m] = '\n';
            m_buf[n + m + 1] = '\0';
            log_str = m_buf.get();
        }
        if(m_is_async && !m_log_queue->full())
        {
            m_log_queue->push(log_str);
        }
        else
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            fputs(log_str.c_str(),m_fp);
        }

        va_end(valst);
    }
    void Log::flush()
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        fflush(m_fp);
    }
}