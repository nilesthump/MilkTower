#include "milk/network/Channel.hpp"

#include "milk/network/Link.hpp"
#include "milk/protocol/Frame.hpp"

namespace milk::network
{
namespace
{
constexpr std::uint32_t kVersion = 2;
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
                             p.intent.target,
                             p.epoch,
                             p.resource,
                             p.actor,
                             p.flags},
                            p.payload);
}

std::optional<ports::Packet> unpack(std::string_view bytes)
{
    std::string payload;
    const auto fields = protocol::decode(bytes, payload);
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
                 target,
                 epoch,
                 resource,
                 actor,
                 flags] = *fields;
    if (version != kVersion || kind > static_cast<unsigned>(ports::Message::Fragment) || seat > 1 ||
        choice > static_cast<unsigned>(ports::Choice::Refresh))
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
                          static_cast<std::uint32_t>(target)},
                         epoch,
                         resource,
                         static_cast<unsigned>(actor),
                         static_cast<unsigned>(flags),
                         payload};
}
} // namespace

ports::Channel makeChannel()
{
    return {makeThreadedLink(), pack, unpack};
}
} // namespace milk::network
