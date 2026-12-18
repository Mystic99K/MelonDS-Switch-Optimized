#include <stdio.h>
#include <string.h>
#include <assert.h>
#include <atomic>

#include "../../Platform.h"

#include <switch.h>

namespace Platform
{

void StopEmu()
{
}

FILE* OpenFile(const char* path, const char* mode, bool mustexist)
{
    FILE* ret;

    if (mustexist)
    {
        ret = fopen(path, "rb");
        if (ret) ret = freopen(path, mode, ret);
    }
    else
        ret = fopen(path, mode);

    return ret;
}


FILE* OpenLocalFile(const char* path, const char* mode)
{
    char finalPath[256];
    sprintf(finalPath, "/switch/melonds/%s", path);

    FILE* ret = fopen(finalPath, mode);
    if (ret)
        return ret;

    sprintf(finalPath, "/melonds/%s", path);

    ret = fopen(finalPath, mode);
    if (ret)
        return ret;

    return fopen(path, mode);
}

FILE* OpenDataFile(const char* path)
{
	return OpenLocalFile(path, "rb");
}

void Sleep(u64 usecs)
{
    svcSleepThread(usecs * 1000);
}

struct ThreadEntryData
{
    std::function<void()> EntryPoint;
};

void ThreadEntry(void* param)
{
    ThreadEntryData* entryData = (ThreadEntryData*)param;
    entryData->EntryPoint();
    delete entryData;
}

#define STACK_SIZE (1024 * 1024 * 4)

std::atomic<int> nextWorkerIdx{0};

Thread* Thread_Create(std::function<void()> func)
{
    ::Thread* thread = new ::Thread();
    // Main/Emu runs on Core 0, AudioThread runs on Core 2.
    // Assign worker threads safely to Core 1 (cycling 1 -> 2 -> 1 if >1 worker, never >= 3).
    int core = 1 + (nextWorkerIdx.fetch_add(1, std::memory_order_relaxed) & 1);
    threadCreate(thread, ThreadEntry, new ThreadEntryData{func}, NULL, STACK_SIZE, 0x30, core);
    threadStart(thread);
    return (Thread*)thread;
}

void Thread_Free(Thread* thread)
{
    threadClose((::Thread*)thread);
    delete ((::Thread*)thread);
}

void Thread_Wait(Thread* thread)
{
    threadWaitForExit((::Thread*)thread);
}

struct MySemaphore
{
    ::CondVar condvar;
    ::Mutex mutex;
    std::atomic<s64> count{0};
    std::atomic<u32> waiters{0};
};

Semaphore* Semaphore_Create()
{
    MySemaphore* sema = new MySemaphore();
    mutexInit(&sema->mutex);
    condvarInit(&sema->condvar);
    return (Semaphore*)sema;
}

void Semaphore_Free(Semaphore* sema)
{
    delete (MySemaphore*)sema;
}

void Semaphore_Reset(Semaphore* sema)
{
    MySemaphore* mysema = (MySemaphore*)sema;
    mutexLock(&mysema->mutex);
    mysema->count.store(0, std::memory_order_seq_cst);
    mutexUnlock(&mysema->mutex);
}

void Semaphore_Wait(Semaphore* sema)
{
    MySemaphore* mysema = (MySemaphore*)sema;

    // Fast-path: atomic spin-then-wait to avoid Horizon OS kernel contention
    for (int spin = 0; spin < 256; ++spin)
    {
        s64 c = mysema->count.load(std::memory_order_acquire);
        if (c > 0 && mysema->count.compare_exchange_weak(c, c - 1, std::memory_order_acq_rel, std::memory_order_relaxed))
            return;
        asm volatile("yield" ::: "memory");
    }

    mutexLock(&mysema->mutex);
    mysema->waiters.fetch_add(1, std::memory_order_seq_cst);
    while (true)
    {
        s64 c = mysema->count.load(std::memory_order_seq_cst);
        if (c > 0)
        {
            if (mysema->count.compare_exchange_weak(c, c - 1, std::memory_order_seq_cst, std::memory_order_relaxed))
                break;
            continue;
        }
        condvarWait(&mysema->condvar, &mysema->mutex);
    }
    mysema->waiters.fetch_sub(1, std::memory_order_release);
    mutexUnlock(&mysema->mutex);
}

void Semaphore_Post(Semaphore* sema, int num)
{
    if (num <= 0) return;

    MySemaphore* mysema = (MySemaphore*)sema;
    mysema->count.fetch_add(num, std::memory_order_seq_cst);
    if (mysema->waiters.load(std::memory_order_seq_cst) > 0)
    {
        mutexLock(&mysema->mutex);
        mutexUnlock(&mysema->mutex);
        condvarWake(&mysema->condvar, num);
    }
}

Mutex* Mutex_Create()
{
    ::Mutex* mutex = new ::Mutex();
    mutexInit(mutex);
    return (Mutex*)mutex;
}

void Mutex_Free(Mutex* mutex)
{
    delete (::Mutex*)mutex;
}

void Mutex_Lock(Mutex* mutex)
{
    mutexLock((::Mutex*)mutex);
}

void Mutex_Unlock(Mutex* mutex)
{
    mutexUnlock((::Mutex*)mutex);
}

bool Mutex_TryLock(Mutex* mutex)
{
    return mutexTryLock((::Mutex*)mutex);
}

void* GL_GetProcAddress(const char* proc)
{
    return NULL;
}

bool MP_Init()
{
    return false;
}

void MP_DeInit()
{}

int MP_SendPacket(u8* data, int len)
{
    return 0;
}

int MP_RecvPacket(u8* data, bool block)
{
    return 0;
}

bool LAN_Init()
{
    return false;
}

void LAN_DeInit()
{}

int LAN_SendPacket(u8* data, int len)
{
    return 0;
}

int LAN_RecvPacket(u8* data)
{
    return 0;
}

}