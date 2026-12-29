#pragma once
#include <concepts>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace milk::ports
{
/// 有界值序列。整数固定小端，长度始终采用 uint32；只对已注册的值结构开放。
class Fields
{
public:
    Fields() = default;
    explicit Fields(std::string_view source)
        : mReading(true),
          mSource(source)
    {
    }
    // 归档中的嵌套记录继承外层格式。普通消息及旧领域记录沿用默认字段集。
    void version(unsigned value)
    {
        mVersion = value;
    }
    unsigned version() const
    {
        return mVersion;
    }
    bool reading() const
    {
        return mReading;
    }
    bool done() const
    {
        return mValid && mSource.empty();
    }
    std::string take()
    {
        return std::move(mBytes);
    }
    template <typename... T>
    void operator()(T&... values)
    {
        (field(values), ...);
    }

private:
    template <std::integral T>
    void field(T& value)
    {
        constexpr unsigned width = std::same_as<T, bool> ? 1 : (sizeof(T) > 4 ? 8 : 4);
        if (!mReading)
        {
            auto v = static_cast<std::uint64_t>(value);
            for (unsigned i = 0; i < width; ++i)
            {
                mBytes.push_back(static_cast<char>(v & 255));
                v >>= 8;
            }
            return;
        }
        if (mSource.size() < width)
        {
            mValid = false;
            return;
        }
        std::uint64_t v = 0;
        for (unsigned i = 0; i < width; ++i)
        {
            v |= static_cast<std::uint64_t>(static_cast<unsigned char>(mSource[i])) << (i * 8);
        }
        mSource.remove_prefix(width);
        if constexpr (std::same_as<T, bool>)
        {
            if (v > 1)
            {
                mValid = false;
            }
        }
        value = static_cast<T>(v);
    }
    template <typename T>
        requires std::is_enum_v<T>
    void field(T& item)
    {
        auto value = static_cast<std::underlying_type_t<T>>(item);
        field(value);
        if (mReading)
        {
            item = static_cast<T>(value);
        }
    }
    void field(std::string& value)
    {
        auto length = static_cast<std::uint32_t>(value.size());
        field(length);
        if (!mReading)
        {
            mBytes += value;
            return;
        }
        if (length > mSource.size())
        {
            mValid = false;
            return;
        }
        value = mSource.substr(0, length);
        mSource.remove_prefix(length);
    }
    template <typename T>
    void field(std::vector<T>& items)
    {
        auto count = static_cast<std::uint32_t>(items.size());
        field(count);
        if (mReading)
        {
            if (!mValid || count > 8192 || count > mSource.size())
            {
                mValid = false;
                return;
            }
            items.resize(count);
        }
        for (auto& item : items)
        {
            if (!mValid)
            {
                break;
            }
            field(item);
        }
    }
    template <typename T>
    void field(std::optional<T>& value)
    {
        bool present = value.has_value();
        field(present);
        if (mReading)
        {
            if (!present)
            {
                value.reset();
            }
            else
            {
                value.emplace();
            }
        }
        if (present)
        {
            field(*value);
        }
    }
    template <class T>
        requires requires(Fields& f, T& item) { serialize(f, item); }
    void field(T& item)
    {
        serialize(*this, item);
    }

    unsigned mVersion = 0;
    bool mReading = false;
    bool mValid = true;
    std::string_view mSource{};
    std::string mBytes;
};
/// 编码时使用值副本，字段遍历函数对外不保留可变引用。
template <typename... T>
std::string pack(T... items)
{
    Fields f;
    f(items...);
    return f.take();
}
template <typename... T>
bool unpack(std::string_view bytes, T&... items)
{
    Fields f(bytes);
    f(items...);
    return f.done();
}
} // namespace milk::ports
