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
#ifndef __WIL_WINDOWING_INCLUDED
#define __WIL_WINDOWING_INCLUDED

// The SDK leaf headers need the target architecture and Windows types set up first.
#ifndef _WINDEF_
#include <windows.h>
#endif
#include <WinUser.h>
#include <exception>
#include <memory>

#include "common.h"

#if WINAPI_FAMILY_PARTITION(WINAPI_PARTITION_DESKTOP)
namespace wil
{
namespace details
{
#pragma warning(push)
#pragma warning(disable : 4702) // The callback may unconditionally throw.
    template <typename Callback>
    BOOL InvokeEnumCallback(Callback& callback, HWND hwnd, wistd::true_type)
    {
        callback(hwnd);
        return TRUE;
    }
#pragma warning(pop)

    template <typename Callback>
    BOOL InvokeEnumCallback(Callback& callback, HWND hwnd, wistd::false_type)
    {
        using result_t = decltype(callback(hwnd));
        static_assert(wistd::is_same<result_t, bool>::value || wistd::is_same<result_t, HRESULT>::value,
                      "Callback must return void, bool, or HRESULT");
        return wistd::is_same<result_t, HRESULT>::value ? callback(hwnd) == S_OK : !!callback(hwnd);
    }

    template <typename TCallback>
    BOOL __stdcall EnumWindowsCallbackNoThrow(HWND hwnd, LPARAM lParam)
    {
        auto& callback = *reinterpret_cast<TCallback*>(lParam);
        return InvokeEnumCallback(callback, hwnd, typename wistd::is_void<decltype(callback(hwnd))>::type{});
    }

    template <typename TEnumApi, typename TCallback>
    void DoEnumWindowsNoThrow(TEnumApi&& enumApi, TCallback&& callback) noexcept
    {
        enumApi(EnumWindowsCallbackNoThrow<wistd::remove_reference_t<TCallback>>, reinterpret_cast<LPARAM>(std::addressof(callback)));
    }

#ifdef WIL_ENABLE_EXCEPTIONS
    template <typename TCallback>
    struct EnumWindowsCallbackData
    {
        std::exception_ptr exception;
        TCallback* pCallback;
    };

    template <typename TCallback>
    BOOL __stdcall EnumWindowsCallback(HWND hwnd, LPARAM lParam)
    {
        auto pCallbackData = reinterpret_cast<EnumWindowsCallbackData<TCallback>*>(lParam);
        try
        {
            return EnumWindowsCallbackNoThrow<TCallback>(hwnd, reinterpret_cast<LPARAM>(pCallbackData->pCallback));
        }
        catch (...)
        {
            pCallbackData->exception = std::current_exception();
            return FALSE;
        }
    };

    template <typename TEnumApi, typename TCallback>
    void DoEnumWindows(TEnumApi&& enumApi, TCallback&& callback)
    {
        using Callback = wistd::remove_reference_t<TCallback>;
        EnumWindowsCallbackData<Callback> callbackData = {nullptr, std::addressof(callback)};
        enumApi(EnumWindowsCallback<Callback>, reinterpret_cast<LPARAM>(&callbackData));
        if (callbackData.exception)
        {
            std::rethrow_exception(callbackData.exception);
        }
    }
#endif
} // namespace details

template <typename TCallback>
void for_each_window_nothrow(TCallback&& callback) noexcept
{
    details::DoEnumWindowsNoThrow(&EnumWindows, wistd::forward<TCallback>(callback));
}

template <typename TCallback>
void for_each_thread_window_nothrow(_In_ DWORD threadId, TCallback&& callback) noexcept
{
    auto boundEnumThreadWindows = [threadId](WNDENUMPROC enumproc, LPARAM lParam) noexcept -> BOOL {
        return EnumThreadWindows(threadId, enumproc, lParam);
    };
    details::DoEnumWindowsNoThrow(boundEnumThreadWindows, wistd::forward<TCallback>(callback));
}

template <typename TCallback>
void for_each_child_window_nothrow(_In_ HWND hwndParent, TCallback&& callback) noexcept
{
    auto boundEnumChildWindows = [hwndParent](WNDENUMPROC enumproc, LPARAM lParam) noexcept -> BOOL {
        return EnumChildWindows(hwndParent, enumproc, lParam);
    };
    details::DoEnumWindowsNoThrow(boundEnumChildWindows, wistd::forward<TCallback>(callback));
}

#ifdef WIL_ENABLE_EXCEPTIONS
template <typename TCallback>
void for_each_window(TCallback&& callback)
{
    details::DoEnumWindows(&EnumWindows, wistd::forward<TCallback>(callback));
}

template <typename TCallback>
void for_each_thread_window(_In_ DWORD threadId, TCallback&& callback)
{
    auto boundEnumThreadWindows = [threadId](WNDENUMPROC enumproc, LPARAM lParam) noexcept -> BOOL {
        return EnumThreadWindows(threadId, enumproc, lParam);
    };
    details::DoEnumWindows(boundEnumThreadWindows, wistd::forward<TCallback>(callback));
}

template <typename TCallback>
void for_each_child_window(_In_ HWND hwndParent, TCallback&& callback)
{
    auto boundEnumChildWindows = [hwndParent](WNDENUMPROC enumproc, LPARAM lParam) noexcept -> BOOL {
        return EnumChildWindows(hwndParent, enumproc, lParam);
    };
    details::DoEnumWindows(boundEnumChildWindows, wistd::forward<TCallback>(callback));
}
#endif

} // namespace wil
#endif // WINAPI_FAMILY_PARTITION(WINAPI_PARTITION_DESKTOP)
#endif // __WIL_WINDOWING_INCLUDED