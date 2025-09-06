
#include <iostream>
#include <thread>
#include <condition_variable>
#include <mutex>
#include <deque>
#include <atomic>
using namespace std;

#include <stdlib.h>
#include <assert.h>

#include <sys/time.h>

#ifndef BLOCK_QUEUE_HPP
#define BLOCK_QUEUE_HPP

namespace tulun
{
    template <class T>
    class block_queue
    {
    private:
        mutable std::mutex m_mutex;
       // std::condition_variable m_empycond;
       // std::condition_variable m_fullcond;
        std::condition_variable m_cond;
        std::deque<T> m_array;
        std::atomic<bool> m_stop; // false run ;
        int m_max_size;

        bool isFull() const { return m_array.size() >= m_max_size; }
        bool isEmpty() const { return m_array.size() == 0; }

    public:
        block_queue(int maxsize = 1000)
            : m_stop(false)
        {
            if (maxsize <= 0)
            {
                exit(1);
            }
            m_max_size = maxsize;
        }

        ~block_queue()
        {
            clear();
            m_max_size = 0;
        }
        void clear()
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_array.clear();
        }
        bool full() const
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            return (m_array.size() >= m_max_size);
        }
        bool empty() const
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            return (m_array.size() == 0);
        }
        bool front(T &value)
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            bool res = false;
            if (m_array.size() > 0)
            {
                res = true;
                value = m_array.front();
                m_array.pop_front();
            }
            return res;
        }
        bool back(T &value)
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            bool res = false;
            if (m_array.size() > 0)
            {
                res = true;
                value = m_array.back();
                m_array.pop_back();
            }
            return res;
        }
        int size() const
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            return m_array.size();
        }
        int max_size() const
        {
            return m_max_size;
        }

        bool push(const T &val)
        {
            std::unique_lock<std::mutex> lock(m_mutex);
            bool res = true;
            if (m_array.size() >= m_max_size)
            {
                res = false;
            }
            else
            {
                m_array.push_back(val);
            }
            m_cond.notify_all();
            return res;
        }
        bool pop(T &val)
        {
            std::unique_lock<std::mutex> lock(m_mutex);
    
            while(m_array.size() <= 0)
            {
                m_cond.wait(lock);
            }
            val = m_array.front();
            m_array.pop_front();
            return true;
        }
        bool pop(T &val, int ms_timeout)
        {
            std::unique_lock<std::mutex> lock(m_mutex);
            if(m_array.size() <= 0)
            {
                m_cond.wait_for(lock,std::chrono::milliseconds(ms_timeout));
            }
            if(m_array.size() <= 0)
            {
                return false;
            }
            val = m_array.front();
            m_array.pop_front();
            return true;
        }
    };

} // namespace tulun

#endif