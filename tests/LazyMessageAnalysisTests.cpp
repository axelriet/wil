// Copyright (c) Microsoft Corporation. All rights reserved.
// Licensed under the MIT License.

#include <Windows.h>
#include <cstdio>

#define WIL_LOCK_LAZY_MESSAGE_ARGUMENTS 1
#define WIL_RESULT_LAZY_MESSAGE_ARGUMENTS 1
#include <wil/result_macros.h>

namespace
{
int evaluations = 0;
HRESULT reported = S_OK;

void __stdcall Capture(const wil::FailureInfo& failure) noexcept
{
    reported = failure.hr;
}

int MessageArgument()
{
    ++evaluations;
    ::SetLastError(ERROR_INVALID_DATA);
    return evaluations;
}

_Ret_notnull_ int* VerifyPointer(_In_opt_ int* pointer)
{
    FAIL_FAST_IF_NULL_MSG(pointer, "%d", MessageArgument());
    return pointer;
}
} // namespace

int main()
{
    wil::SetResultLoggingCallback(Capture);
    if (LOG_IF_FAILED_MSG(S_OK, "%d", MessageArgument()) != S_OK || evaluations != 0)
    {
        return 1;
    }
    int value = 0;
    if (VerifyPointer(&value) != &value || evaluations != 0)
    {
        return 2;
    }
    if (LOG_IF_FAILED_MSG(E_INVALIDARG, "%d", MessageArgument()) != E_INVALIDARG || evaluations != 1 || reported != E_INVALIDARG)
    {
        return 3;
    }
    ::SetLastError(ERROR_ACCESS_DENIED);
    if (LOG_IF_WIN32_BOOL_FALSE_MSG(FALSE, "%d", MessageArgument()) != FALSE || evaluations != 2 ||
        reported != HRESULT_FROM_WIN32(ERROR_ACCESS_DENIED) || ::GetLastError() != ERROR_ACCESS_DENIED)
    {
        return 4;
    }

    std::puts("Lazy message success/failure evaluation, last-error ordering and fail-fast postcondition passed");
}
