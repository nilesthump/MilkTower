#include "milk/presentation/ClientPlan.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <utility>

namespace milk::presentation
{
namespace
{
using Json = nlohmann::json;
using viewmodel::Action;
using viewmodel::Rect;

void require(bool valid, const char* error)
{
    if (!valid)
    {
        throw std::invalid_argument(error);
    }
}

int integer(const Json& value, int least, int most)
{
    require(value.is_number_integer() && value >= least && value <= most, "integer");
    return value.get<int>();
}

float scalar(const Json& value, float least = 0.01f, float most = 4.f)
{
    const auto number = value.get<float>();
    require(std::isfinite(number) && number >= least && number <= most, "range");
    return number;
}

std::string path(const Json& value, std::string_view prefix, std::string_view extension)
{
    auto file = value.get<std::string>();
    require(file.starts_with(prefix) && file.ends_with(extension) && file.size() <= 180 &&
                file.find("..") == file.npos && file.find("//") == file.npos &&
                file.find_first_not_of(
                    "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_./-") ==
                    file.npos,
            "asset path");
    return file;
}

Rect rectangle(const Json& array, int width, int height)
{
    require(array.is_array() && array.size() == 4, "rect");
    Rect rect{integer(array.at(0), 0, width),
              integer(array.at(1), 0, height),
              integer(array.at(2), 1, width),
              integer(array.at(3), 1, height)};
    require(rect.x + rect.w <= width && rect.y + rect.h <= height, "rect bounds");
    return rect;
}

void readControls(ClientPlan& plan, const Json& value)
{
    constexpr std::array names{std::pair{"skip", Interaction::Skip},
                               std::pair{"speed", Interaction::Speed}};
    require(value.is_array() && value.size() <= names.size(), "controls");
    std::set<Interaction> used;
    for (const auto& control : value)
    {
        const auto name = control.at("action").get<std::string>();
        const auto it = std::ranges::find_if(names,
                                             [&](const auto& entry)
                                             {
                                                 return name == entry.first;
                                             });
        require(it != names.end() && used.insert(it->second).second, "control binding");
        const auto r = rectangle(control.at("rect"), 1280, 720);
        const auto label = control.at("label").get<std::string>();
        require(!label.empty() && label.size() <= 72 && r.w >= 46 && r.h >= 40 && r.y >= 510 &&
                    (r.x + r.w <= 194 || r.x >= 1086),
                "control layout");
        for (const auto& prior : plan.toolbar)
        {
            const auto& q = prior.rect;
            require(q.x + q.w <= r.x || r.x + r.w <= q.x || q.y + q.h <= r.y || r.y + r.h <= q.y,
                    "overlap");
        }
        plan.toolbar.push_back({it->second, r, label});
    }
    require(used.contains(Interaction::Skip), "skip missing");
}

void readPackages(ClientPlan& plan, const Json& root)
{
    const std::map<std::string, Scope> scopes{{"process", Scope::Process},
                                              {"run", Scope::Run},
                                              {"chapter", Scope::Chapter},
                                              {"encounter", Scope::Encounter},
                                              {"effect", Scope::Effect}};
    const auto& pictures = root.at("pictures");
    require(pictures.is_object() && pictures.size() <= 128, "pictures");
    for (const auto& [name, entry] : pictures.items())
    {
        Picture p{path(entry.at("file"), "art/", ".png"),
                  scopes.at(entry.at("scope").get<std::string>()),
                  {},
                  entry.value("flip", false)};
        if (entry.contains("contactY"))
        {
            p.contactY = scalar(entry.at("contactY"), 0.1f, 1.f);
        }
        if (entry.contains("rect"))
        {
            p.region = rectangle(entry.at("rect"), 16384, 16384);
        }
        plan.pictures.emplace(name, std::move(p));
    }
    for (const auto* key : {"tower", "arena", "cap", "king", "bat"})
    {
        require(plan.pictures.contains(key), "required picture");
    }
    for (const auto& hero : viewmodel::kHeroes)
    {
        require(plan.pictures.contains(hero.sprite), "required hero");
    }
    plan.font = path(root.at("font"), "fonts/", ".otf");
    if (root.contains("captions"))
    {
        const auto& captions = root.at("captions");
        require(captions.is_object() && captions.size() <= 1024, "captions");
        for (const auto& [id, label] : captions.items())
        {
            const auto text = label.get<std::string>();
            require(!text.empty() && text.size() <= 1024, "caption");
            plan.captions.emplace(id, text);
        }
    }
    if (root.contains("audio"))
    {
        const auto& audio = root.at("audio");
        require(audio.is_object(), "audio");
        for (const auto& [id, file] : audio.items())
        {
            constexpr std::array<std::string_view, 10> cues{"strike",
                                                            "cast",
                                                            "fall",
                                                            "hit",
                                                            "block",
                                                            "pick",
                                                            "deal",
                                                            "join",
                                                            "win",
                                                            "lose"};
            const bool theme = id == "map" || id == "battle" || id == "boss";
            require(theme || std::ranges::find(cues, id) != cues.end(), "audio event");
            plan.audio.emplace(id, path(file, "audio/", theme ? ".ogg" : ".wav"));
        }
    }
}

Transform fit(Rect safe, int inset, float scale)
{
    const float w = static_cast<float>(safe.w - 2 * inset);
    const float h = static_cast<float>(safe.h - 2 * inset);
    if (scale <= 0)
    {
        scale = std::max(.001f, std::min(w / 1280.f, h / 720.f));
    }
    return {safe.x + (safe.w - 1280 * scale) * .5f, safe.y + (safe.h - 720 * scale) * .5f, scale};
}

bool cast(const viewmodel::Beat& beat)
{
    return beat.impacts.empty() || beat.impacts.front().revived;
}
} // namespace

std::string themeFor(viewmodel::Ambience mood)
{
    using viewmodel::Ambience;
    return mood == Ambience::Boss ? "boss" : (mood == Ambience::Battle ? "battle" : "map");
}

std::string impactCue(const viewmodel::Beat& beat)
{
    if (cast(beat))
    {
        return "cast";
    }
    if (std::ranges::any_of(beat.impacts, &viewmodel::Impact::died))
    {
        return "fall";
    }
    return std::ranges::any_of(beat.impacts,
                               [](const auto& hit)
                               {
                                   return hit.loss > 0;
                               })
               ? "hit"
               : "block";
}

std::string ClientPlan::translate(const std::string& value) const
{
    const auto it = captions.find(value);
    return it == captions.end() ? value : it->second;
}

std::variant<ClientPlan, std::string> parseClientPlan(std::string_view json,
                                                      std::string_view platform)
{
    try
    {
        require(!json.empty() && json.size() <= 512 * 1024, "file size");
        const auto root = Json::parse(json);
        require(root.at("schemaVersion") == 1, "schemaVersion");
        ClientPlan plan;
        plan.version = root.at("version").get<std::string>();
        require(!plan.version.empty() && plan.version.size() <= 80, "version");
        const auto& p = root.at("platforms").at(platform);
        plan.layout = {integer(p.at("inset"), 0, 48),
                       integer(p.at("dialogInset"), 0, 72),
                       scalar(p.at("snapTolerance"), 0, .2f),
                       scalar(p.at("swipe"), 4, 96),
                       static_cast<std::size_t>(integer(p.at("budgetMiB"), 8, 1024)) * 1024 * 1024};
        const auto& t = root.at("playback");
        plan.timing = {scalar(t.at("windup")),
                       scalar(t.at("flight")),
                       scalar(t.at("cast")),
                       scalar(t.at("chainGap"), 0, 1),
                       scalar(t.at("chainWindup")),
                       scalar(t.at("chainFlight")),
                       scalar(t.at("recovery")),
                       scalar(t.at("fall"), .15f, 3.f),
                       scalar(t.at("fast"), 1, 4)};
        readControls(plan, root.at("controls"));
        readPackages(plan, root);
        return plan;
    }
    catch (const std::exception& error)
    {
        return std::string("ui/client.json: ") + error.what();
    }
}

Point Transform::project(Point local) const
{
    return {x + local.x * scale, y + local.y * scale};
}

Point Transform::unproject(Point display) const
{
    return {(display.x - x) / scale, (display.y - y) / scale};
}

Viewport fitViewport(const Layout& layout, Rect safe, float pixelScale)
{
    const Rect whole{0, 0, 1280, 720};
    if (safe.w <= 2 * std::max(layout.inset, layout.dialogInset) ||
        safe.h <= 2 * std::max(layout.inset, layout.dialogInset))
    {
        safe = whole;
    }
    // 只在黑边开销可控时使用整数像素倍率，防止窄屏战位被压入手牌区域。
    float scale = 1.f;
    if (std::isfinite(pixelScale) && pixelScale >= 1.f)
    {
        const float ratio = std::floor(pixelScale) / pixelScale;
        if (1 - ratio <= layout.snapTolerance)
        {
            scale = ratio;
        }
    }
    return {fit(whole, 0, scale), fit(safe, layout.inset, 0), fit(safe, layout.dialogInset, 0)};
}

HandGesture classifyHand(Point delta, float threshold, bool onCard, bool canSlide)
{
    if (std::max(std::abs(delta.x), std::abs(delta.y)) < threshold)
    {
        return HandGesture::Pending;
    }
    if (onCard && delta.y < 0.f && (!canSlide || -delta.y > std::abs(delta.x)))
    {
        return HandGesture::Play;
    }
    return canSlide && std::abs(delta.x) >= std::abs(delta.y) ? HandGesture::Slide
                                                              : HandGesture::Cancel;
}

std::optional<std::uint32_t> dropTarget(const Viewport& viewport,
                                        const viewmodel::Screen& screen,
                                        std::uint32_t instance,
                                        Point display)
{
    if (!screen.battle || screen.overlayStart < screen.items.size())
    {
        return {};
    }
    const auto card = std::ranges::find(screen.hand, instance, &viewmodel::HandCard::id);
    if (card == screen.hand.end())
    {
        return {};
    }
    const auto world = viewport.world.unproject(display);
    const auto page = viewport.page.unproject(display);
    // 转盘与战场使用不同变换。拖回手牌优先取消。
    if (page.y >= 390)
    {
        return {};
    }
    const int x = static_cast<int>(std::floor(world.x));
    const int y = static_cast<int>(std::floor(world.y));
    if (!card->needsTarget && kPlayArea.contains(x, y))
    {
        return 0;
    }
    if (card->needsTarget)
    {
        for (auto it = screen.dropTargets.rbegin(); it != screen.dropTargets.rend(); ++it)
        {
            if (it->rect.contains(x, y))
            {
                return it->id;
            }
        }
    }
    return {};
}

std::optional<Point>
mapTap(const Viewport& viewport, const viewmodel::Screen& screen, Point display)
{
    const auto page = viewport.page.unproject(display);
    if (screen.overlayStart < screen.items.size())
    {
        return viewport.overlay.unproject(display);
    }
    const auto world = viewport.world.unproject(display);
    const auto contains = [](const auto& button, Point p)
    {
        return button.contains(static_cast<int>(std::floor(p.x)),
                               static_cast<int>(std::floor(p.y)));
    };
    bool inVoid = false;
    for (auto it = screen.buttons.rbegin(); it != screen.buttons.rend(); ++it)
    {
        if (it->action == Action::Target)
        {
            if (contains(*it, world))
            {
                const auto& r = it->rect;
                return Point{r.x + .5f * r.w, r.y + .5f * r.h};
            }
            inVoid = inVoid || contains(*it, page);
        }
        else if (contains(*it, page))
        {
            return page;
        }
    }
    if (inVoid)
    {
        return {};
    }
    return page;
}

Interaction playbackInput(const ClientPlan& plan, const viewmodel::Screen& current, int x, int y)
{
    for (const auto& control : plan.toolbar)
    {
        if (control.rect.contains(x, y))
        {
            return control.action;
        }
    }
    for (const auto& button : current.buttons)
    {
        if (!button.contains(x, y))
        {
            continue;
        }
        switch (button.action)
        {
            case Action::Draw:
            case Action::Discard:
            case Action::Exhaust:
            case Action::Deck:
                return Interaction::Inspect;
            default:
                return Interaction::Ignore;
        }
    }
    return Interaction::Ignore;
}

bool discardPlayback(std::size_t pending,
                     viewmodel::Ambience destination,
                     const viewmodel::Screen& latest)
{
    return pending > 4 || (!latest.battle && destination != latest.ambience);
}

std::vector<Stage> sequence(const std::vector<viewmodel::Beat>& beats, const Timing& timing)
{
    std::vector<Stage> nodes;
    nodes.reserve(beats.size());
    for (std::size_t i = 0; i < beats.size(); ++i)
    {
        const auto& beat = beats[i];
        const bool chain = i && !cast(beat) && !cast(beats[i - 1]) &&
                           beats[i - 1].source == beat.source &&
                           !std::ranges::any_of(beats[i - 1].impacts, &viewmodel::Impact::died);
        Stage node{};
        if (i)
        {
            node.after = i - 1;
            node.start = chain ? nodes.back().hit + timing.chainGap : nodes.back().finish;
            node.strike = chain ? nodes.back().strike + 1 : 0;
        }
        node.launch = node.start + (chain ? timing.chainWindup : timing.windup);
        node.hit = cast(beat) ? node.start + timing.cast
                              : node.launch + (chain ? timing.chainFlight : timing.flight);
        const bool died = std::ranges::any_of(beat.impacts, &viewmodel::Impact::died);
        node.finish = node.hit + (died ? timing.fall + .16f : timing.recovery);
        nodes.push_back(node);
    }
    return nodes;
}

Residency::Files Residency::replace(Scope scope, const Files& files)
{
    for (auto& [name, entry] : mEntries)
    {
        entry.owners.erase(scope);
    }
    Files requests;
    for (const auto& file : files)
    {
        auto [it, added] = mEntries.try_emplace(file);
        if (added)
        {
            requests.insert(file);
        }
        it->second.owners.insert(scope);
        it->second.used = ++mClock;
    }
    return requests;
}

void Residency::complete(const std::string& file, std::size_t bytes)
{
    const auto it = mEntries.find(file);
    if (it != mEntries.end() && !it->second.bytes)
    {
        it->second.bytes = bytes;
    }
}

bool Residency::settled() const
{
    return std::ranges::all_of(mEntries,
                               [](const auto& pair)
                               {
                                   return pair.second.owners.empty() ||
                                          pair.second.bytes.has_value();
                               });
}

bool Residency::available(const std::string& file) const
{
    const auto it = mEntries.find(file);
    return it != mEntries.end() && it->second.bytes.value_or(0) > 0;
}

std::vector<std::string> Residency::trim(std::size_t budget, const Files& pinned)
{
    std::size_t total = 0;
    std::vector<std::pair<std::uint64_t, std::string>> candidates;
    for (const auto& [name, entry] : mEntries)
    {
        total += entry.bytes.value_or(0);
        if (entry.owners.empty() && entry.bytes && !pinned.contains(name))
        {
            candidates.emplace_back(entry.used, name);
        }
    }
    std::ranges::sort(candidates);
    std::vector<std::string> evicted;
    for (const auto& [time, name] : candidates)
    {
        if (total <= budget)
        {
            break;
        }
        total -= *mEntries.at(name).bytes;
        mEntries.erase(name);
        evicted.push_back(name);
    }
    return evicted;
}
} // namespace milk::presentation
