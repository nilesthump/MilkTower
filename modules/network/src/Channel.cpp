#include "milk/network/Channel.hpp"

#include "milk/network/Link.hpp"
#include "milk/protocol/Frame.hpp"

namespace milk::network
{
namespace
{
constexpr std::uint32_t kVersion = 1;
std::string pack(const ports::Packet& p)
{
    return protocol::encode({kVersion,
                             static_cast<std::uint32_t>(p.kind),
                             p.session,
                             p.sequence,
                             p.revision,
                             p.window,
                             p.checksum,
                             p.seat,
                             static_cast<std::uint32_t>(p.intent.choice),
                             p.intent.object,
                             p.intent.target});
}

std::optional<ports::Packet> unpack(std::string_view bytes)
{
    const auto fields = protocol::decode(bytes);
    if (!fields)
    {
        return {};
    }
    const auto& [version,
                 kind,
                 session,
                 sequence,
                 revision,
                 window,
                 checksum,
                 seat,
                 choice,
                 object,
                 target] = *fields;
    if (version != kVersion || kind > static_cast<unsigned>(ports::Message::Incompatible) ||
        seat > 1 || choice > static_cast<unsigned>(ports::Choice::Skip))
    {
        return {};
    }
    return ports::Packet{static_cast<ports::Message>(kind),
                         session,
                         sequence,
                         revision,
                         window,
                         checksum,
                         static_cast<std::uint32_t>(seat),
                         {static_cast<ports::Choice>(choice),
                          static_cast<std::uint32_t>(object),
                          static_cast<std::uint32_t>(target)}};
}
} // namespace

ports::Channel makeChannel()
{
    return {makeLink(), pack, unpack};
}
} // namespace milk::network
