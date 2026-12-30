// Copyright (c) Microsoft Corporation. All rights reserved.
// Licensed under the MIT License.

// Tests the SRW lock and critical section guards. The '.prefast' flavor of this test compiles this file with the concurrency
// checker, and fails if the correct uses below are reported as leaking a lock or as calling without it.

#include <Windows.h>
#include <cstdio>

#include <wil/resource.h>

namespace
{
struct Context
{
    SRWLOCK lock = SRWLOCK_INIT;
    CRITICAL_SECTION section;
    wil::srwlock rwlock;
    wil::critical_section cs;
    wil::condition_variable changed;
};

_Requires_exclusive_lock_held_(context.lock)
bool ExclusiveHeld(Context& context) noexcept;
_Requires_shared_lock_held_(context.lock)
bool SharedHeld(Context& context) noexcept;
_Requires_lock_not_held_(context.lock)
bool Free(Context& context) noexcept;
_Requires_lock_held_(context.section)
bool SectionHeld(Context& context) noexcept;
_Requires_lock_held_(context.rwlock)
bool MemberHeld(Context& context) noexcept;
_Requires_lock_held_(context.cs)
bool MemberSectionHeld(Context& context) noexcept;

// Returns while the guard is alive on one path, and at the end of its scope on the other
bool ExclusiveScope(Context& context, bool returnEarly) noexcept
{
    const auto guard = wil::AcquireSRWLockExclusive(&context.lock);
    if (returnEarly)
    {
        return ExclusiveHeld(context);
    }
    return ExclusiveHeld(context) && guard;
}

bool SharedThenExclusive(Context& context) noexcept
{
    bool result = true;
    {
        const auto guard = wil::AcquireSRWLockShared(&context.lock);
        result = SharedHeld(context) && result;
    }
    result = Free(context) && result;
    {
        const auto guard = wil::AcquireSRWLockExclusive(&context.lock);
        result = ExclusiveHeld(context) && result;
    }
    return Free(context) && result;
}

bool TryThenWait(Context& context) noexcept
{
    auto guard = wil::TryAcquireSRWLockExclusive(&context.lock);
    if (!guard)
    {
        guard = wil::AcquireSRWLockExclusive(&context.lock);
    }
    return static_cast<bool>(guard);
}

bool WaitForChange(Context& context) noexcept
{
    const auto guard = wil::AcquireSRWLockExclusive(&context.lock);
    return !context.changed.wait_for(guard, 1) && ExclusiveHeld(context);
}

// A critical section can be acquired again by the thread that holds it. The analysis sees the lock released when the first of
// the nested guards is destroyed, so the end of this function looks at the count instead of calling SectionHeld.
bool RecursiveSection(Context& context) noexcept
{
    const auto guard = wil::EnterCriticalSection(&context.section);
    {
        const auto again = wil::EnterCriticalSection(&context.section);
        if (!SectionHeld(context) || (context.section.RecursionCount != 2))
        {
            return false;
        }
    }
    return context.section.RecursionCount == 1;
}

bool MemberFunctions(Context& context) noexcept
{
    bool result = true;
    {
        const auto guard = context.rwlock.lock_exclusive();
        result = MemberHeld(context) && result;
    }
    {
        const auto guard = context.rwlock.lock_shared();
        result = MemberHeld(context) && result;
    }
    {
        const auto guard = context.cs.lock();
        result = MemberSectionHeld(context) && result;
    }
    return result;
}

bool AllFree(Context& context) noexcept
{
    return Free(context) && context.rwlock.try_lock_exclusive();
}
} // namespace

int main()
{
    Context context;
    ::InitializeCriticalSection(&context.section);
    const auto cleanup = wil::scope_exit([&] {
        ::DeleteCriticalSection(&context.section);
    });

    if (!ExclusiveScope(context, true) || !ExclusiveScope(context, false) || !AllFree(context))
    {
        return 1;
    }
    if (!SharedThenExclusive(context) || !TryThenWait(context) || !WaitForChange(context) || !AllFree(context))
    {
        return 2;
    }
    if (!RecursiveSection(context) || (context.section.RecursionCount != 0))
    {
        return 3;
    }
    if (!MemberFunctions(context) || !AllFree(context))
    {
        return 4;
    }

    std::puts("Lock guards acquire and release exactly once");
}

// These are not themselves under test: they only look at the state of the locks
#pragma warning(push)
#pragma warning(disable : 26110 26111 26115 26116 26117 26160 26165 26166 26167)
namespace
{
_Use_decl_annotations_
bool ExclusiveHeld(Context& context) noexcept
{
    return !wil::TryAcquireSRWLockShared(&context.lock);
}

_Use_decl_annotations_
bool SharedHeld(Context& context) noexcept
{
    return !wil::TryAcquireSRWLockExclusive(&context.lock) && wil::TryAcquireSRWLockShared(&context.lock);
}

_Use_decl_annotations_
bool Free(Context& context) noexcept
{
    return static_cast<bool>(wil::TryAcquireSRWLockExclusive(&context.lock));
}

_Use_decl_annotations_
bool SectionHeld(Context& context) noexcept
{
    return context.section.RecursionCount > 0;
}

_Use_decl_annotations_
bool MemberHeld(Context& context) noexcept
{
    return !context.rwlock.try_lock_exclusive();
}

_Use_decl_annotations_
bool MemberSectionHeld(Context& context) noexcept
{
    return static_cast<bool>(context.cs.try_lock());
}
} // namespace
#pragma warning(pop)
