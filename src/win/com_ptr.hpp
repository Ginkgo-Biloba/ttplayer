#pragma once

#include <wrl/client.h>

namespace tt::win {

template <typename T>
using ComPtr = Microsoft::WRL::ComPtr<T>;

} // namespace tt::win
