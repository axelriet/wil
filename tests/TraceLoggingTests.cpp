#include "pch.h"

#include "catch.hpp"

#define PROVIDER_CLASS_NAME TestProvider
#include "TraceLoggingTests.h"

TEST_CASE("TraceLoggingTests::TrySplitKeepsActivityRunningUntilLastStop", "[tracelogging]")
{
    auto root = TestProvider::TraceloggingActivity::Start();
    TestProvider::TraceloggingActivity first;
    TestProvider::TraceloggingActivity second;

    REQUIRE(root.TrySplit(&first));
    REQUIRE(root.TrySplit(&second));
    REQUIRE(IsEqualGUID(*root.Id(), *first.Id()));
    REQUIRE(IsEqualGUID(*root.Id(), *second.Id()));

    root.Stop(S_OK);
    REQUIRE(first.IsRunning());

    first.Stop(E_FAIL);
    REQUIRE(second.IsRunning());

    second.Stop(S_OK);
    REQUIRE_FALSE(root.IsRunning());
}

TEST_CASE("TraceLoggingTests::ProviderStart", "[tracelogging]")
{
    auto activity = TestProvider::Start("Test", "%hs %d", "context", 42);
    REQUIRE(activity.IsRunning());
    auto replacement = TestProvider::Start("Replacement");
    activity = wistd::move(replacement);
    REQUIRE(activity.IsRunning());
    REQUIRE_FALSE(replacement.IsRunning());
    activity.Stop();
}

TEST_CASE("TraceLoggingTests::ApiDataList", "[tracelogging]")
{
    using Logger = wil::details::ApiTelemetryLogger;
    Logger::ApiDataList list;
    volatile long counts[] = {1, 2, 3};
    REQUIRE(list.Insert(L"Windows.System.Power.Manager", L"Read", nullptr, &counts[0]));
    REQUIRE(list.Insert(L"Windows.System.UserProfile", L"Get", "custom", &counts[1]));
    REQUIRE(list.Insert(L"Windows.System.Launcher", L"Launch", nullptr, &counts[2]));
    unsigned batches = 0;
    list.Flush([&](PCWSTR nameSpace, PCWSTR apis, PCSTR specializations, UINT32* values, UINT16 count) {
        ++batches;
        if (wcscmp(nameSpace, L"Windows.System") == 0)
        {
            REQUIRE(count == 2);
            REQUIRE(wcscmp(apis, L"Launcher.Launch,UserProfile.Get") == 0);
            REQUIRE(strcmp(specializations, "-,custom") == 0);
            REQUIRE(values[0] == 3);
            REQUIRE(values[1] == 2);
        }
        else
        {
            REQUIRE(wcscmp(nameSpace, L"Windows.System.Power") == 0);
            REQUIRE(count == 1);
            REQUIRE(wcscmp(apis, L"Manager.Read") == 0);
            REQUIRE(values[0] == 1);
        }
    });
    REQUIRE(batches == 2);
    for (auto count : counts)
    {
        REQUIRE(count == 0);
    }
    volatile long high = LONG_MAX;
    REQUIRE_FALSE(Logger::IncrementCounter(&high));
    REQUIRE(high == LONG_MAX);
}

TEST_CASE("TraceLoggingTests::LargeNamespace", "[tracelogging]")
{
    constexpr size_t count = 65536;
    wistd::unique_ptr<long[]> counters(new long[count]);
    wil::details::ApiTelemetryLogger::ApiDataList list;
    for (size_t i = 0; i < count; ++i)
    {
        counters[i] = 1;
        if (!list.Insert(L"Namespace.Class", L"Api", nullptr, &counters[i]))
        {
            FAIL("Unable to register telemetry counter");
        }
    }

    size_t flushed = 0;
    list.Flush([&](PCWSTR, PCWSTR apis, PCSTR specializations, UINT32* values, UINT16 batch) {
        REQUIRE(batch > 0);
        REQUIRE(wcslen(apis) == batch * wcslen(L"Class.Api,") - 1);
        REQUIRE(strlen(specializations) == 2u * batch - 1);
        for (UINT16 i = 0; i < batch; ++i)
        {
            flushed += values[i];
        }
    });
    REQUIRE(flushed == count);
}

#if WINAPI_FAMILY_PARTITION(WINAPI_PARTITION_DESKTOP)
TEST_CASE("TraceLoggingTests::ThreadActivityResult", "[tracelogging]")
{
    auto stop = &TestProvider::ThreadActivity::Stop;
    auto successful = TestProvider::ThreadActivity::Start();
    (successful.*stop)(S_OK);
    REQUIRE(successful.RecordedResult() == S_OK);
    auto original = TestProvider::ThreadActivity::Start();
    auto activity = wistd::move(original);
    activity.StopWithResult(E_ACCESSDENIED);
    REQUIRE(activity.RecordedResult() == E_ACCESSDENIED);
}
#endif
