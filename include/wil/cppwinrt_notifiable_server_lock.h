//*********************************************************
//
//    Copyright (c) Microsoft. All rights reserved.
//    This code is licensed under the MIT License.
//    THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF
//    ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED
//    TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A
//    PARTICULAR PURPOSE AND NONINFRINGEMENT.
//
//*********************************************************
//! @file
//! A server lock that runs a callback once all references are released.

#ifndef __WIL_CPPWINRT_NOTIFIABLE_MODULE_LOCK_INCLUDED
#define __WIL_CPPWINRT_NOTIFIABLE_MODULE_LOCK_INCLUDED

#ifdef WINRT_BASE_H
#error You must include this header before including any winrt header
#endif

#ifndef WINRT_CUSTOM_MODULE_LOCK
#error You must define 'WINRT_CUSTOM_MODULE_LOCK' at the project level
#endif

#include <combaseapi.h>
#include <cstdint>
#include <functional>
#include <memory>
#include <atomic>
#include <synchapi.h>

namespace wil
{
struct notifiable_server_lock
{
    uint32_t operator++() noexcept
    {
        ++m_count;
        return CoAddRefServerProcess();
    }

    explicit operator bool() const noexcept
    {
        return m_count.load() != 0;
    }

    uint32_t operator--() noexcept
    {
        const auto ref = CoReleaseServerProcess();
        if (ref == 0)
        {
            // Hold a snapshot so the notifier can replace itself without deadlocking.
            ::AcquireSRWLockShared(&m_lock);
            auto callback = m_notifier;
            ::ReleaseSRWLockShared(&m_lock);
            if (callback && *callback)
            {
#if defined(__cpp_exceptions) || defined(_CPPUNWIND)
                try
                {
                    (*callback)();
                }
                catch (...)
                {
                    // Notification is best-effort and cannot throw through IUnknown::Release.
                }
#else
                (*callback)();
#endif
            }
        }
        --m_count;
        return ref;
    }

    template <typename Func>
    void set_notifier(Func&& func)
    {
        replace_notifier(std::make_shared<std::function<void()>>(std::forward<Func>(func)));
    }

    void set_notifier(std::nullptr_t) noexcept
    {
        replace_notifier(nullptr);
    }

    static notifiable_server_lock& instance() noexcept
    {
        static notifiable_server_lock lock;
        return lock;
    }

private:
    notifiable_server_lock() = default;

    void replace_notifier(std::shared_ptr<std::function<void()>> next) noexcept
    {
        ::AcquireSRWLockExclusive(&m_lock);
        m_notifier.swap(next);
        ::ReleaseSRWLockExclusive(&m_lock);
    }

    SRWLOCK m_lock = SRWLOCK_INIT;
    std::atomic<uint32_t> m_count{0};
    std::shared_ptr<std::function<void()>> m_notifier;
};
} // namespace wil

namespace winrt
{
inline auto& get_module_lock() noexcept
{
    return wil::notifiable_server_lock::instance();
}
} // namespace winrt

#endif