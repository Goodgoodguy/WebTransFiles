#include "ThreadPool.h"
#include "Exception.h"

#include <assert.h>
#include <stdio.h>

using namespace mymuduo;

ThreadPool::ThreadPool(const string& nameArg)
    : name_(nameArg),
      mutex_(),
      notEmpty_(mutex_),
      notFull_(mutex_),
      running_(false),
      maxQueueSize_(0),
      threadSize_(0)
{
}

ThreadPool::~ThreadPool()
{
    if (running_)
    {
        stop();
    }
}

void ThreadPool::start(int numThreads)
{
    assert(!running_);
    running_ = true;
    threadSize_ = numThreads;
    // 创建线程
    threads_.reserve(threadSize_);
    for (int i = 0; i < threadSize_; ++i)
    {
        char id[32];
        snprintf(id, sizeof id, "%d", i+1);
        threads_.emplace_back(new Thread(
            std::bind(&ThreadPool::runInThread, this),
            name_+id
        ));
        threads_[i]->start();
    }

    // 如果threadSize_为0，说明是单线程模式，启动一个线程执行任务
    if (threadSize_ == 0 && !threads_.empty())
    {
        threads_[0]->start();
    }
}

void ThreadPool::stop()
{
    {
        MutexLockGuard lock(mutex_);
        running_ = false;
        notEmpty_.notifyAll();
        notFull_.notifyAll();
    }

    for (auto& thr : threads_)
    {
        thr->join();
    }
}

size_t ThreadPool::queueSize() const
{
    MutexLockGuard lock(mutex_);
    return queue_.size();
}
// 任务队列入队操作
void ThreadPool::run(Task task)
{
    if (threads_.empty())
    {
        // 如果线程池为空，直接执行任务
        task();
    }
    else
    {
        // 加锁，将任务添加到任务队列
        MutexLockGuard lock(mutex_);
        while (isFull() && running_)
        {
            notFull_.wait();
        }

        if (!running_) return;

        assert(!isFull());

        queue_.push_back(std::move(task));
        notEmpty_.notify();
    }
}
// 任务队列出队操作
ThreadPool::Task ThreadPool::take()
{
    MutexLockGuard lock(mutex_);
    // 等待任务队列非空
    while (queue_.empty() && running_)  // 队列为空，没有任务可执行，线程阻塞
    {
        notEmpty_.wait();
    }

    Task task;
    if (!queue_.empty())  // 任务队列不为空
    {
        task = queue_.front();  // 取出任务
        queue_.pop_front();
        if (maxQueueSize_ > 0)
        {
            notFull_.notify();  // 条件变量通知，任务队列不满
        }
    }

    return task;
}

void ThreadPool::runInThread()
{
    try
    {
        if (threadSize_ == 0)
        {
            // 单线程模式
            while (running_)
            {
                Task task(take());
                if (task)
                {
                    task();
                }
            }
        }
        else
        {
            // 多线程模式
            while (running_)
            {
                Task task(take());
                if (task)
                {
                    task();
                }
            }
        }
    }
    catch (const Exception& ex)
    {
        fprintf(stderr, "exception caught in ThreadPool %s\n", name_.c_str());
        fprintf(stderr, "reason: %s\n", ex.what());
        fprintf(stderr, "stack trace: %s\n", ex.stackTrace());
        abort();
    }
    catch (const std::exception& ex)
    {
        fprintf(stderr, "exception caught in ThreadPool %s\n", name_.c_str());
        fprintf(stderr, "reason: %s\n", ex.what());
        abort();
    }
    catch (...)
    {
        fprintf(stderr, "unknown exception caught in ThreadPool %s\n", name_.c_str());
        throw; // rethrow
    }
}

bool ThreadPool::isFull() const
{
    return maxQueueSize_ > 0 && queue_.size() >= maxQueueSize_;
} 