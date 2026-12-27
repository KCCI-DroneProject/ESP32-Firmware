#include "KCmd.h"

#include "esp_timer.h"
#include <algorithm>
#include <cctype>
#include <charconv>
#include <cstdarg>
#include <cstdio>
#include <unistd.h>

namespace KDrone
{
static bool IsSameName(std::string_view left, std::string_view right)
{
    const auto toLower = [](unsigned char c) { return std::tolower(c); };
    return std::ranges::equal(left, right, {}, toLower, toLower);
}

static std::int64_t GetTimeMs() { return esp_timer_get_time() / 1000; }

KCmdItem::KCmdItem(const char *group, const char *name, const char *usage, const char *desc, KHandler handler)
    : group(group), name(name), usage(usage), desc(desc), handler(handler)
{
    if (KCmd::first == nullptr)
    {
        KCmd::first = this;
    }
    else
    {
        KCmd::tail->next = this;
    }
    KCmd::tail = this;
}

KCmdItem::KCmdItem(const char *group, const char *desc) : KCmdItem(group, "<command>", "", desc, nullptr)
{
}

void KCmd::ProcessChar(char c)
{
    constexpr char K_ASCII_DELETE = 0x7F;

    if (c == '\r' || c == '\n')
    {
        Printf("\n");
        if (isLineOverflow)
        {
            Printf("command too long\n");
        }
        else if (lineLength > 0)
        {
            Execute({line.data(), lineLength});
        }
        lineLength = 0;
        isLineOverflow = false;
        return;
    }

    // 터미널에 따라 백스페이스가 0x08 또는 0x7F로 들어온다.
    if (c == '\b' || c == K_ASCII_DELETE)
    {
        if (lineLength > 0 && !isLineOverflow)
        {
            --lineLength;
            Printf("\b \b");
        }
        return;
    }
    if (std::iscntrl(static_cast<unsigned char>(c)))
    {
        return;
    }

    Printf("%c", c);
    if (lineLength < line.size())
    {
        line[lineLength++] = c;
    }
    else
    {
        // 넘치면 줄바꿈까지 버린다.
        isLineOverflow = true;
    }
}

void KCmd::Update()
{
    for (KRepeat &repeat : repeats)
    {
        const std::int64_t now = GetTimeMs();
        if (repeat.handler != nullptr && now - repeat.lastTimeMs >= repeat.periodMs)
        {
            repeat.lastTimeMs = now;
            repeat.handler();
        }
    }
}

void KCmd::ToggleRepeat(KRepeatHandler handler, std::uint32_t periodMs)
{
    KRepeat *empty = nullptr;
    for (KRepeat &repeat : repeats)
    {
        if (repeat.handler == handler)
        {
            repeat.handler = nullptr;
            return;
        }
        if (empty == nullptr && repeat.handler == nullptr)
        {
            empty = &repeat;
        }
    }

    if (empty == nullptr)
    {
        Printf("too many repeats (max %u)\n", static_cast<unsigned>(repeats.size()));
        return;
    }
    *empty = {handler, periodMs, GetTimeMs()};
}

void KCmd::Printf(const char *format, ...)
{
    va_list args;
    va_start(args, format);
    std::vprintf(format, args);
    va_end(args);
    // USB 콘솔은 줄바꿈이 없으면 보내지 않고 모아두므로, 입력한 글자가 바로 보이도록 밀어낸다.
    std::fflush(stdout);
    fsync(STDOUT_FILENO);
}

std::string_view KCmd::NextWord(std::string_view &args)
{
    const auto skipSpaces = [&args] { args.remove_prefix(std::min(args.find_first_not_of(' '), args.size())); };

    skipSpaces();
    const std::string_view word = args.substr(0, args.find(' '));
    args.remove_prefix(word.size());
    skipSpaces();
    return word;
}

std::optional<std::int32_t> KCmd::NextInt(std::string_view &args, std::int32_t min, std::int32_t max)
{
    std::string_view rest = args;
    const std::string_view word = NextWord(rest);
    const char *const wordEnd = word.data() + word.size();

    std::int32_t value = 0;
    const auto [parsedEnd, error] = std::from_chars(word.data(), wordEnd, value);
    if (error != std::errc{} || parsedEnd != wordEnd || value < min || value > max)
    {
        return std::nullopt;
    }
    args = rest;
    return value;
}

void KCmd::PrintItem(const char *prefix, const KCmdItem &item)
{
    const char *const separator = item.usage[0] == '\0' ? "" : " ";
    Printf("%s%s %s%s%s - %s\n", prefix, item.group, item.name, separator, item.usage, item.desc);
}

bool KCmd::HasCommand(std::string_view group)
{
    for (const KCmdItem *item = first; item != nullptr; item = item->next)
    {
        if (item->handler != nullptr && IsSameName(group, item->group))
        {
            return true;
        }
    }
    return false;
}

void KCmd::Execute(std::string_view args)
{
    const std::string_view group = NextWord(args);
    const std::string_view name = NextWord(args);
    bool isKnownGroup = false;
    for (const KCmdItem *item = first; item != nullptr; item = item->next)
    {
        if (item->handler == nullptr || !IsSameName(group, item->group))
        {
            continue;
        }
        isKnownGroup = true;
        if (IsSameName(name, item->name))
        {
            if (!item->handler(args))
            {
                PrintItem("usage: ", *item);
            }
            return;
        }
    }

    // 없는 명령이면 그 그룹의 명령을, 없는 그룹이면 그룹 목록을 보여준다.
    if (!isKnownGroup)
    {
        Printf("commands:\n");
    }
    for (const KCmdItem *item = first; item != nullptr; item = item->next)
    {
        const bool isGroupItem = item->handler == nullptr;
        // 명령이 모두 debug 전용인 그룹은 release에서 비어 있으므로 숨긴다.
        const bool isListed =
            isKnownGroup ? !isGroupItem && IsSameName(group, item->group) : isGroupItem && HasCommand(item->group);
        if (isListed)
        {
            PrintItem("  ", *item);
        }
    }
}
} // namespace KDrone
