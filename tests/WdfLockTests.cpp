// Copyright (c) Microsoft Corporation. All rights reserved.
// Licensed under the MIT License.

// Tests the WDF lock guards against a minimal stand-in for wdf.h, because the WDK is not a dependency of the tests. The stand-ins
// carry the same lock annotations as the real functions: the '.prefast' flavor of this test compiles this file with the
// concurrency checker, and fails if the correct uses below are reported as leaking a lock or as calling without it.

#include <Windows.h>
#include <driverspecs.h>
#include <cstdio>

#ifndef STATUS_SUCCESS
#define STATUS_SUCCESS ((NTSTATUS)0x00000000L)
#endif
#ifndef STATUS_TIMEOUT
#define STATUS_TIMEOUT ((NTSTATUS)0x00000102L)
#endif
#ifndef PASSIVE_LEVEL
#define PASSIVE_LEVEL 0
#define APC_LEVEL 1
#define DISPATCH_LEVEL 2
#endif

#define WDFAPI
#define WDF_NO_HANDLE nullptr
#define WDF_NO_OBJECT_ATTRIBUTES nullptr

struct FakeLock
{
    int held = 0;
    int acquired = 0;
};

struct FakeSpinLock : FakeLock
{
};

using WDFOBJECT = void*;
using WDFWAITLOCK = FakeLock*;
using WDFSPINLOCK = FakeSpinLock*;
DECLARE_HANDLE(WDFQUEUE);
DECLARE_HANDLE(WDFTIMER);
DECLARE_HANDLE(WDFWORKITEM);
DECLARE_HANDLE(WDFMEMORY);
DECLARE_HANDLE(WDFDMAENABLER);
DECLARE_HANDLE(WDFDMATRANSACTION);
DECLARE_HANDLE(WDFCOMMONBUFFER);
DECLARE_HANDLE(WDFKEY);
DECLARE_HANDLE(WDFSTRING);
DECLARE_HANDLE(WDFCOLLECTION);
DECLARE_HANDLE(WDFREQUEST);
struct WDF_OBJECT_ATTRIBUTES;

inline void WdfObjectDelete(WDFOBJECT) noexcept
{
}
inline void WdfObjectReferenceActual(WDFOBJECT, void*, LONG, char*) noexcept
{
}
inline void WdfObjectDereferenceWithTag(WDFOBJECT, void*) noexcept
{
}
inline void WdfRequestSetInformation(WDFREQUEST, ULONG_PTR) noexcept
{
}
inline void WdfRequestComplete(WDFREQUEST, NTSTATUS) noexcept
{
}
inline void WdfRequestCompleteWithInformation(WDFREQUEST, NTSTATUS, ULONG_PTR) noexcept
{
}
inline void WdfRequestCompleteWithPriorityBoost(WDFREQUEST, NTSTATUS, CCHAR) noexcept
{
}

NTSTATUS WdfWaitLockCreate(_In_opt_ WDF_OBJECT_ATTRIBUTES*, _Out_ WDFWAITLOCK* lock) noexcept;
NTSTATUS WdfSpinLockCreate(_In_opt_ WDF_OBJECT_ATTRIBUTES*, _Out_ WDFSPINLOCK* lock) noexcept;

_Always_(_When_(timeout == nullptr, _Acquires_lock_(lock))) _When_(timeout != nullptr && return == STATUS_SUCCESS, _Acquires_lock_(lock))
NTSTATUS WdfWaitLockAcquire(_In_ _Requires_lock_not_held_(_Curr_) WDFWAITLOCK lock, _In_opt_ LONGLONG* timeout) noexcept;
void WdfWaitLockRelease(_In_ _Requires_lock_held_(_Curr_) _Releases_lock_(_Curr_) WDFWAITLOCK lock) noexcept;
void WdfSpinLockAcquire(_In_ _Requires_lock_not_held_(_Curr_) _Acquires_lock_(_Curr_) WDFSPINLOCK lock) noexcept;
void WdfSpinLockRelease(_In_ _Requires_lock_held_(_Curr_) _Releases_lock_(_Curr_) WDFSPINLOCK lock) noexcept;

#include <wil/resource.h>

namespace
{
struct Context
{
    WDFWAITLOCK waitLock;
    WDFSPINLOCK spinLock;
};

_Requires_lock_held_(context.waitLock)
bool WaitLockHeld(const Context& context) noexcept;
_Requires_lock_not_held_(context.waitLock)
bool WaitLockFree(const Context& context) noexcept;
_Requires_lock_held_(context.spinLock)
bool SpinLockHeld(const Context& context) noexcept;
_Requires_lock_not_held_(context.spinLock)
bool SpinLockFree(const Context& context) noexcept;

// Returns while the guard is alive on one path, and at the end of its scope on the other
bool WaitLockScope(const Context& context, bool returnEarly) noexcept
{
    const auto guard{wil::acquire_wdf_wait_lock(context.waitLock)};
    if (returnEarly)
    {
        return WaitLockHeld(context);
    }
    return WaitLockHeld(context) && guard;
}

bool WaitLockSequence(const Context& context) noexcept
{
    bool result = true;
    for (int i = 0; i < 2; ++i)
    {
        const auto guard = wil::acquire_wdf_wait_lock(context.waitLock);
        result = WaitLockHeld(context) && result;
    }
    return WaitLockFree(context) && result;
}

bool WaitLockReset(const Context& context) noexcept
{
    auto guard = wil::acquire_wdf_wait_lock(context.waitLock);
    const bool held = WaitLockHeld(context);
    guard.reset();
    return held && (context.waitLock->held == 0);
}

bool TryWaitLock(const Context& context, bool expected) noexcept
{
    const auto guard = wil::try_acquire_wdf_wait_lock(context.waitLock);
    return static_cast<bool>(guard) == expected;
}

// The lock is held where the test of the guard succeeded, and is free again after the guard
bool TryWaitLockThenUse(const Context& context) noexcept
{
    bool held = false;
    {
        const auto guard = wil::try_acquire_wdf_wait_lock(context.waitLock);
        if (!guard)
        {
            return false;
        }
        held = WaitLockHeld(context);
        if (guard)
        {
            held = WaitLockHeld(context) && held;
        }
    }
    return WaitLockFree(context) && held;
}

// The guards add nothing to unique_any but annotations: they move, assign, compare to nullptr and reset like it
template <typename guard_t, typename lock_t>
bool GuardOperations(lock_t lock) noexcept
{
    static_assert(sizeof(guard_t) == sizeof(lock_t), "the guard must hold nothing but the lock");
    static_assert(!wistd::is_copy_constructible<guard_t>::value, "the guard must not be copyable");
    static_assert(wistd::is_nothrow_move_constructible<guard_t>::value, "the guard must be nothrow movable");
    static_assert(wistd::is_nothrow_move_assignable<guard_t>::value, "the guard must be nothrow movable");

    lock->held = 1;
    guard_t first{lock};
    guard_t second{wistd::move(first)};
    bool result = !first && second && (first == nullptr) && (second != nullptr) && (lock->held == 1);
    first = wistd::move(second);
    result = first && !second && (lock->held == 1) && result;
    first.swap(second);
    result = !first && second && (lock->held == 1) && result;
    wil::swap(first, second);
    result = first && !second && (lock->held == 1) && result;
    first = nullptr;
    result = !first && (lock->held == 0) && result;

    lock->held = 1;
    second.reset(lock);
    result = second && (lock->held == 1) && result;
    second.reset(nullptr);
    result = !second && (lock->held == 0) && result;
    second.reset();

    guard_t empty{nullptr};
    return !empty && (lock->held == 0) && result;
}

bool SpinLockScope(const Context& context) noexcept
{
    bool held = false;
    {
        const auto guard = wil::acquire_wdf_spin_lock(context.spinLock);
        held = SpinLockHeld(context);
    }
    return SpinLockFree(context) && held;
}

bool MemberFunctions(wil::unique_wdf_wait_lock& waitLock, wil::unique_wdf_spin_lock& spinLock) noexcept
{
    bool result = true;
    {
        const auto guard = waitLock.acquire();
        result = (waitLock.get()->held == 1) && result;
    }
    {
        const auto guard = waitLock.try_acquire();
        result = guard && (waitLock.get()->held == 1) && result;
    }
    {
        const auto guard = spinLock.acquire();
        result = (spinLock.get()->held == 1) && result;
    }
    return result && (waitLock.get()->held == 0) && (spinLock.get()->held == 0);
}
} // namespace

int main()
{
    FakeLock wait;
    FakeSpinLock spin;
    const Context context{&wait, &spin};

    if (!WaitLockScope(context, true) || !WaitLockScope(context, false) || wait.held != 0 || wait.acquired != 2)
    {
        return 1;
    }
    if (!WaitLockSequence(context) || !WaitLockReset(context) || wait.held != 0 || wait.acquired != 5)
    {
        return 2;
    }
    if (!TryWaitLock(context, true) || !TryWaitLockThenUse(context) || wait.held != 0 || wait.acquired != 7)
    {
        return 3;
    }
    wait.held = 1; // Owned by someone else: the attempt must fail, and must not release it
    if (!TryWaitLock(context, false) || wait.held != 1 || wait.acquired != 7)
    {
        return 4;
    }
    wait.held = 0;
    if (!SpinLockScope(context) || spin.held != 0 || spin.acquired != 1)
    {
        return 5;
    }

    wil::unique_wdf_wait_lock uniqueWait{&wait};
    wil::unique_wdf_spin_lock uniqueSpin{&spin};
    if (!MemberFunctions(uniqueWait, uniqueSpin) || wait.acquired != 9 || spin.acquired != 2)
    {
        return 6;
    }

    if (!GuardOperations<wil::wdf_wait_lock_release_scope_exit>(&wait) || !GuardOperations<wil::wdf_spin_lock_release_scope_exit>(&spin))
    {
        return 7;
    }

    std::puts("WDF lock guards acquire and release exactly once");
}

// These are not themselves under test: they only count, and report the count
#pragma warning(push)
#pragma warning(disable : 26110 26111 26115 26116 26117 26160 26165 26166 26167)
_Use_decl_annotations_
NTSTATUS WdfWaitLockCreate(WDF_OBJECT_ATTRIBUTES*, WDFWAITLOCK* lock) noexcept
{
    *lock = nullptr;
    return STATUS_SUCCESS;
}

_Use_decl_annotations_
NTSTATUS WdfSpinLockCreate(WDF_OBJECT_ATTRIBUTES*, WDFSPINLOCK* lock) noexcept
{
    *lock = nullptr;
    return STATUS_SUCCESS;
}

_Use_decl_annotations_
NTSTATUS WdfWaitLockAcquire(WDFWAITLOCK lock, LONGLONG* timeout) noexcept
{
    if (timeout && lock->held)
    {
        return STATUS_TIMEOUT;
    }
    ++lock->held;
    ++lock->acquired;
    return STATUS_SUCCESS;
}

_Use_decl_annotations_
void WdfWaitLockRelease(WDFWAITLOCK lock) noexcept
{
    --lock->held;
}

_Use_decl_annotations_
void WdfSpinLockAcquire(WDFSPINLOCK lock) noexcept
{
    ++lock->held;
    ++lock->acquired;
}

_Use_decl_annotations_
void WdfSpinLockRelease(WDFSPINLOCK lock) noexcept
{
    --lock->held;
}

namespace
{
_Use_decl_annotations_
bool WaitLockHeld(const Context& context) noexcept
{
    return context.waitLock->held == 1;
}

_Use_decl_annotations_
bool WaitLockFree(const Context& context) noexcept
{
    return context.waitLock->held == 0;
}

_Use_decl_annotations_
bool SpinLockHeld(const Context& context) noexcept
{
    return context.spinLock->held == 1;
}

_Use_decl_annotations_
bool SpinLockFree(const Context& context) noexcept
{
    return context.spinLock->held == 0;
}
} // namespace
#pragma warning(pop)
