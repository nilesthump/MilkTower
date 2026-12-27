#include "milk/application/Portraits.hpp"
#include "milk/application/Room.hpp"

#include "milk/ports/Fields.hpp"
#include "milk/ports/Store.hpp"

namespace milk::application
{
std::uint32_t Portraits::missing() const
{
    std::uint32_t result = 0;
    for (std::size_t i = 0; i < pixels.size(); ++i)
    {
        if (pixels[i].size() != kBytes)
        {
            result |= 1u << i;
        }
    }
    return result;
}
std::string Portraits::offer(std::uint32_t mask) const
{
    std::vector<std::string> data(pixels.size());
    for (std::size_t i = 0; i < data.size(); ++i)
    {
        if ((mask & (1u << i)) && pixels[i].size() == kBytes)
        {
            data[i] = pixels[i];
        }
    }
    auto payload = ports::pack(std::uint32_t{1}, data);
    return ports::pack(ports::digest(payload), payload);
}
std::optional<Portraits> Portraits::read(std::string_view bytes)
{
    if (bytes.size() > kBytes * 5 + 128)
    {
        return {};
    }
    std::string digest, payload;
    std::uint32_t schema = 0;
    std::vector<std::string> data;
    Portraits result;
    if (!ports::unpack(bytes, digest, payload) || ports::digest(payload) != digest ||
        !ports::unpack(payload, schema, data) || schema != 1 || data.size() != result.pixels.size())
    {
        return {};
    }
    for (std::size_t i = 0; i < data.size(); ++i)
    {
        if (!data[i].empty() && data[i].size() != kBytes)
        {
            return {};
        }
        result.pixels[i] = std::move(data[i]);
    }
    return result;
}
void Portraits::fill(const Portraits& other)
{
    for (std::size_t i = 0; i < pixels.size(); ++i)
    {
        if (pixels[i].empty() && other.pixels[i].size() == kBytes)
        {
            pixels[i] = other.pixels[i];
        }
    }
}
} // namespace milk::application

namespace milk::application
{
void Room::art(Portraits data, SaveArt save)
{
    mArt = std::make_shared<const Portraits>(std::move(data));
    mSaveArt = std::move(save);
}
std::shared_ptr<const Portraits> Room::pictures() const
{
    return mArt;
}

bool Room::offerContent(const ports::Packet& hello)
{
    const auto mask = static_cast<std::uint32_t>(hello.resource);
    const bool rules = hello.checksum != mRules;
    if (hello.resource > 31 || (mask && (!mArt || (mask & mArt->missing()))) ||
        (rules && mPackage.empty()))
    {
        return false;
    }
    if (!rules && !mask)
    {
        acceptGuest(hello.intent.object);
        return true;
    }
    mAvatars[1] = hello.intent.object;
    ports::Packet packet{ports::Message::Rules, mSession.value};
    packet.checksum = mRules;
    packet.payload =
        ports::pack(rules ? mPackage : std::string{}, mask ? mArt->offer(mask) : std::string{});
    mInstalling = true;
    return send(std::move(packet));
}

bool Room::installContent(const ports::Packet& packet)
{
    std::string rules, art;
    if (!ports::unpack(packet.payload, rules, art))
    {
        return false;
    }
    const auto mask = mArt ? mArt->missing() : 0;
    if (mask)
    {
        const auto incoming = Portraits::read(art);
        if (!incoming || incoming->missing() != (31u ^ mask) || !mSaveArt)
        {
            return false;
        }
        auto merged = *mArt;
        merged.fill(*incoming);
        if (!mSaveArt(merged))
        {
            return false;
        }
        mArt = std::make_shared<const Portraits>(std::move(merged));
    }
    else if (!art.empty())
    {
        return false;
    }
    if (packet.checksum != mRules)
    {
        if (!mInstall || !mInstall(rules, packet.checksum))
        {
            return false;
        }
        mPackage = std::move(rules);
        mRules = packet.checksum;
    }
    else if (!rules.empty())
    {
        return false;
    }
    return true;
}
} // namespace milk::application
