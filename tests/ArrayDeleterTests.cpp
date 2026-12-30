// Copyright (c) Microsoft Corporation. All rights reserved.
// Licensed under the MIT License.

#include <windows.h>
#include <wil/result.h>

namespace
{
unsigned int elements;
unsigned int arrays;
unsigned int sizedArrays;
unsigned short lastSize;
unsigned int elementsAtDelete;

struct ElementDeleter
{
    void operator()(int) const noexcept
    {
        ++elements;
    }
};

struct SizedDeleter
{
    void operator()(int* values, unsigned short size) && noexcept
    {
        ++sizedArrays;
        lastSize = size;
        elementsAtDelete = elements;
        delete[] values;
    }
};

struct OverloadedDeleter : SizedDeleter
{
    using SizedDeleter::operator();

    void operator()(int* values) const noexcept
    {
        ++arrays;
        delete[] values;
    }
};

struct ReferenceDeleter
{
    void operator()(int*& values) const noexcept
    {
        ++arrays;
        delete[] values;
        values = nullptr;
    }
};
} // namespace

// Explicit instantiation must not require the unsupported form of either deleter.
template class wil::unique_any_array_ptr<int, SizedDeleter, ElementDeleter, unsigned short>;
template class wil::unique_any_array_ptr<int, ReferenceDeleter>;

int main()
{
    {
        wil::unique_any_array_ptr<int, SizedDeleter, ElementDeleter, unsigned short> values(new int[2]{1, 2}, 2);
        values.reset(new int[1]{3}, 1);
        if (elementsAtDelete != 2 || sizedArrays != 1 || lastSize != 2)
        {
            return 1;
        }
    }
    if (elementsAtDelete != 3 || sizedArrays != 2 || lastSize != 1)
    {
        return 2;
    }

    {
        wil::unique_any_array_ptr<int, OverloadedDeleter, wil::empty_deleter, unsigned short> values(new int[1]{}, 1);
        values.reset();
        values.reset();
        if (values || values.size() != 0 || arrays != 1 || sizedArrays != 2)
        {
            return 3;
        }
    }

    {
        wil::unique_any_array_ptr<int, ReferenceDeleter> values(new int[1]{}, 1);
    }
    return arrays == 2 ? 0 : 4;
}
