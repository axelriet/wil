// Copyright (c) Microsoft Corporation. All rights reserved.
// Licensed under the MIT License.

#include <winsock2.h>
#include <windows.h>

// These helpers can be used before loading a C++/WinRT projection.
#include <wil/cppwinrt_authoring.h>
#include <wil/cppwinrt_helpers.h>
#include <wil/filesystem.h>
#include <wil/network.h>
#include <wil/win32_result_macros.h>

namespace
{
long ReturnLastError()
{
    ::SetLastError(ERROR_ACCESS_DENIED);
    WIN32_RETURN_LAST_ERROR();
}

bool CheckInheritance(bool inherit)
{
    auto result = wil::try_open_file(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, FILE_ATTRIBUTE_NORMAL, inherit);
    DWORD flags{};
    return result.file && ::GetHandleInformation(result.file.get(), &flags) && ((flags & HANDLE_FLAG_INHERIT) != 0) == inherit;
}
} // namespace

int main()
{
    wil::single_threaded_rw_property<int> property{1};
    property(2);
    if (property() != 2)
    {
        return 1;
    }

    wil::network::socket_address address(AF_INET);
    address.set_port(1234);
    address.set_address_loopback(AF_INET6);
    if (address.port() != 1234)
    {
        return 2;
    }

    if (ReturnLastError() != ERROR_ACCESS_DENIED)
    {
        return 3;
    }

    return CheckInheritance(false) && CheckInheritance(true) ? 0 : 4;
}
