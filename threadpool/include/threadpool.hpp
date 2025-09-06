

#include <thread>
#include <mutex>
#include <semaphore>
#include <memory>
#include <list>
using namespace std;

#include <stdlib.h>

#include "log.hpp"
#include "Logger.hpp"
#include "Sem.hpp"
#include "sql_connection_pool.hpp"

#ifndef THREADPOOL_HPP
#define THREADPOOL_HPP

namespace tulun
{
    template <class T>
    class threadpool
    {
    private:
        int m_thread_number;                               // 线程池中的线程数
        int m_max_requests;                                // 请求队列中允许的最大请求数
        std::list<std::shared_ptr<std::thread>> m_threads; // 描述线程池的数组，其大小为m_thread_number
        std::list<T *> m_workqueue;                        // 请求队列
        std::mutex m_queuelocker;                          // 保护请求队列的互斥锁
        tulun::sem m_queuestat;               // 是否有任务需要处理
        tulun::connection_pool *m_connPool;                // 数据库
        int m_actor_model;                                 // 模型切换

    private:
        void worker();
        void run();

    public:
        threadpool(int actor_model, tulun::connection_pool *connpool, int thread_number = 8, int max_request = 10000);
        ~threadpool();
        bool append(T *request, int state);
        bool append_p(T *request);
    };

    template <class T>
    threadpool<T>::threadpool(int actor_model, tulun::connection_pool *connpool,
                              int thread_number, int max_request)
        : m_actor_model(actor_model),
          m_thread_number(thread_number),
          m_max_requests(max_request),
          m_threads(),
          m_connPool(connpool)
    {
        if (m_thread_number <= 0 || m_max_requests <= 0)
        {
            LOG_ERROR<<"thread_number <= 0 || m_max_requests <= 0";
            exit(1); // throw std::exception();
        }
        for (int i = 0; i < m_thread_number; ++i)
        {
            LOG_TRACE<<"make_shared<std::thread> ";
            m_threads.push_back(std::make_shared<std::thread>(&threadpool<T>::worker, this));
        }
    }
    template <class T>
    threadpool<T>::~threadpool()
    {
        for (auto &tha : m_threads)
        {
            if (tha && tha->joinable())
                tha->join();
        }
        m_threads.clear();
    }
    template <class T>
    bool threadpool<T>::append(T *request, int state)
    {
        LOG_TRACE<<"in append state: "<<state;
        {
            std::lock_guard<std::mutex> lock(m_queuelocker);
        
            if (m_workqueue.size() >= m_max_requests)
            {
                return false;
            }
            request->m_state = state;
            m_workqueue.push_back(request);
        }
        m_queuestat.post();
        return true;
    }
    template <class T>
    bool threadpool<T>::append_p(T *request)
    {
        LOG_TRACE<<" in append_p(T *request)";

        {
            std::lock_guard<std::mutex> lock(m_queuelocker);
            if (m_workqueue.size() >= m_max_requests)
            {
                return false;
            }
            LOG_INFO<<" m_workqueue.push_back(request)";
            m_workqueue.push_back(request);
        }
        m_queuestat.post();
        return true;
    }

    template<class T>
    void threadpool<T>::worker()
    {
        this->run();
    }
    template<class T>
    void threadpool<T>::run()
    {
        while(true)
        {
            LOG_TRACE<<"run: ";
            m_queuestat.wait();
            T *request = nullptr;
            {
                std::lock_guard<std::mutex> lock(m_queuelocker);
                if(m_workqueue.empty())
                {
                    continue;
                }
                request = m_workqueue.front();
                m_workqueue.pop_front();
            }
            if(nullptr == request)
            {
                continue;
            }
            LOG_INFO<<"m_actor_model: "<<m_actor_model;
            if(1 == m_actor_model)
            {
                LOG_INFO<<"request->m_state: "<<request->m_state;
                if(0 == request->m_state)
                {
                    LOG_INFO<<"call request->read_once(): ";
                    if(request->read_once())
                    {
                        request->improv = 1;
                        connectionRAII mysqlcon(&request->mysql,m_connPool);
                        LOG_INFO<<"call requset->process() ";
                        request->process();
                    }
                    else
                    {
                        request->improv = 1;
                        request->timer_flag = 1;
                    }
                }
                else
                {
                    LOG_INFO<<"call request->write() ";
                    if(request->write())
                    {
                        request->improv = 1;
                    }
                    else
                    {
                        request->improv = 1;
                        request->timer_flag = 1;
                    }

                }
            }
            else
            {
                connectionRAII mysqlcon(&request->mysql,m_connPool);
                LOG_INFO<<"request->process() ";
                request->process();
            }
        }
    }

} // namespace tulun

#endif