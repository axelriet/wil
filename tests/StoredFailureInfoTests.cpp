// Copyright (c) Microsoft Corporation. All rights reserved.
// Licensed under the MIT License.

#include <Windows.h>
#include <array>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <thread>

namespace
{
std::atomic<unsigned int> allocations{0};
std::atomic<unsigned int> releases{0};
bool refuseAllocation = false;

void* AllocateStrings(size_t bytes) noexcept
{
    if (refuseAllocation)
    {
        refuseAllocation = false;
        return nullptr;
    }
    void* block = std::malloc(bytes);
    if (block != nullptr)
    {
        ++allocations;
    }
    return block;
}

void FreeStrings(void* block) noexcept
{
    ++releases;
    std::free(block);
}

void Check(bool condition, int line)
{
    if (!condition)
    {
        std::fprintf(stderr, "StoredFailureInfo regression failed at line %d\n", line);
        std::exit(EXIT_FAILURE);
    }
}
} // namespace

// Keep the allocator override in its own executable to avoid mixing WIL allocator configurations.
#define WIL_AllocateMemory(bytes) AllocateStrings(bytes)
#define WIL_FreeMemory(block) FreeStrings(block)
#include <wil/result_macros.h>

#define CHECK(condition) Check((condition), __LINE__)

namespace
{
wil::FailureInfo MakeFailure()
{
    wil::FailureInfo info{};
    info.hr = E_ACCESSDENIED;
    info.uLineNumber = 123;
    info.pszMessage = L"message";
    info.pszCode = "ab"; // Odd byte count including the terminator exposed the old wide-string alignment bug.
    info.pszFunction = "function";
    info.pszFile = "file";
    info.pszCallContext = "context";
    info.pszModule = "module";
    info.callContextCurrent.contextName = "current";
    info.callContextCurrent.contextMessage = L"current message";
    info.callContextOriginating.contextName = "origin";
    info.callContextOriginating.contextMessage = L"origin message";
    return info;
}

void CheckStrings(const wil::FailureInfo& actual, const wil::FailureInfo& expected)
{
    CHECK(actual.hr == expected.hr);
    CHECK(actual.uLineNumber == expected.uLineNumber);
    const std::array<const char*, 7> narrowActual{
        {actual.pszCode,
         actual.pszFunction,
         actual.pszFile,
         actual.pszCallContext,
         actual.pszModule,
         actual.callContextCurrent.contextName,
         actual.callContextOriginating.contextName}};
    const std::array<const char*, 7> narrowExpected{
        {expected.pszCode,
         expected.pszFunction,
         expected.pszFile,
         expected.pszCallContext,
         expected.pszModule,
         expected.callContextCurrent.contextName,
         expected.callContextOriginating.contextName}};
    for (size_t index = 0; index < narrowActual.size(); ++index)
    {
        CHECK(narrowActual[index] != nullptr);
        CHECK(std::strcmp(narrowActual[index], narrowExpected[index]) == 0);
    }
    const std::array<const wchar_t*, 3> wideActual{
        {actual.pszMessage, actual.callContextCurrent.contextMessage, actual.callContextOriginating.contextMessage}};
    const std::array<const wchar_t*, 3> wideExpected{
        {expected.pszMessage, expected.callContextCurrent.contextMessage, expected.callContextOriginating.contextMessage}};
    for (size_t index = 0; index < wideActual.size(); ++index)
    {
        CHECK(wideActual[index] != nullptr);
        CHECK((reinterpret_cast<ULONG_PTR>(wideActual[index]) % alignof(wchar_t)) == 0);
        CHECK(std::wcscmp(wideActual[index], wideExpected[index]) == 0);
    }
}

void CheckEmpty(const wil::FailureInfo& info)
{
    CHECK(info.pszMessage == nullptr && info.pszCode == nullptr && info.pszFunction == nullptr);
    CHECK(info.pszFile == nullptr && info.pszCallContext == nullptr && info.pszModule == nullptr);
    CHECK(info.callContextCurrent.contextName == nullptr && info.callContextCurrent.contextMessage == nullptr);
    CHECK(info.callContextOriginating.contextName == nullptr && info.callContextOriginating.contextMessage == nullptr);
}

void OwnershipAndAliases()
{
    const auto expected = MakeFailure();
    wil::StoredFailureInfo stored(expected);
    CheckStrings(stored.GetFailureInfo(), expected);
    const auto ownedMessage = stored.GetFailureInfo().pszMessage;
    CHECK(ownedMessage != expected.pszMessage);
    stored.SetFailureInfo(stored.GetFailureInfo());
    CHECK(stored.GetFailureInfo().pszMessage == ownedMessage);

    // All incoming fields alias the old allocation, with one pointing inside a string.
    auto alias = stored.GetFailureInfo();
    ++alias.pszCode;
    auto suffixExpected = expected;
    ++suffixExpected.pszCode;
    stored.SetFailureInfo(alias);
    CheckStrings(stored.GetFailureInfo(), suffixExpected);

    wil::StoredFailureInfo copied(stored);
    wil::StoredFailureInfo assigned;
    assigned = copied;
    stored.SetFailureInfo(expected);
    CheckStrings(copied.GetFailureInfo(), suffixExpected);
    CheckStrings(assigned.GetFailureInfo(), suffixExpected);

    wil::StoredFailureInfo moved(wistd::move(copied));
    CheckEmpty(copied.GetFailureInfo());
    copied.SetFailureInfo(expected); // A moved-from object remains reusable.
    CheckStrings(copied.GetFailureInfo(), expected);
    stored = wistd::move(moved); // Retires the destination's previous allocation.
    CheckEmpty(moved.GetFailureInfo());
    CheckStrings(stored.GetFailureInfo(), suffixExpected);
    auto& same = stored;
    stored = wistd::move(same);
    CheckStrings(stored.GetFailureInfo(), suffixExpected);
}

void AllocationRefusal()
{
    auto expected = MakeFailure();
    refuseAllocation = true;
    wil::StoredFailureInfo fresh(expected);
    CheckEmpty(fresh.GetFailureInfo());
    CHECK(fresh.GetFailureInfo().hr == expected.hr && fresh.GetFailureInfo().uLineNumber == expected.uLineNumber);

    wil::StoredFailureInfo stored(expected);
    wchar_t largeMessage[2048]{};
    std::wmemset(largeMessage, L'x', 2047);
    expected.pszMessage = largeMessage;
    refuseAllocation = true;
    stored.SetFailureInfo(expected);
    CheckEmpty(stored.GetFailureInfo());
    CHECK(stored.GetFailureInfo().hr == expected.hr);

    expected = MakeFailure();
    stored.SetFailureInfo(expected);
    auto alias = stored.GetFailureInfo();
    refuseAllocation = true;
    stored.SetFailureInfo(alias);
    CheckEmpty(stored.GetFailureInfo());
    CHECK(stored.GetFailureInfo().uLineNumber == expected.uLineNumber);

    stored.SetFailureInfo(expected);
    wil::StoredFailureInfo shared(stored);
    refuseAllocation = true;
    stored.SetFailureInfo(expected);
    CheckEmpty(stored.GetFailureInfo());
    CheckStrings(shared.GetFailureInfo(), expected);
}

void SharedOwnersAcrossThreads()
{
    const auto beforeAllocations = allocations.load();
    const auto beforeReleases = releases.load();
    {
        wil::details::shared_buffer owner;
        CHECK(owner.create(32));
        CHECK(owner.unique());
        std::array<std::thread, 4> workers;
        for (auto& worker : workers)
        {
            // Copies are handed off through thread construction; each thread mutates only its own owner.
            worker = std::thread([copy = owner]() mutable {
                for (int iteration = 0; iteration < 1000; ++iteration)
                {
                    wil::details::shared_buffer local(copy);
                    CHECK(!local.unique());
                }
                copy.reset();
            });
        }
        for (auto& worker : workers)
        {
            worker.join();
        }
        CHECK(owner.unique());
    }
    CHECK(allocations.load() == beforeAllocations + 1);
    CHECK(releases.load() == beforeReleases + 1);
}
} // namespace

int main()
{
    OwnershipAndAliases();
    AllocationRefusal();
    SharedOwnersAcrossThreads();
    CHECK(allocations.load() == releases.load());
    std::puts("StoredFailureInfo ownership, aliases, allocation refusal, alignment and threaded owners passed");
}
