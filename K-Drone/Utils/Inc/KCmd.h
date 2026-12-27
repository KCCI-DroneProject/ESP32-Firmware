#pragma once

#include "KDefine.h"
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

namespace KDrone
{
struct KCmdItem final
{
    using KHandler = bool (*)(std::string_view args);

    // 만들어지면서 KCmd::Register()로 자신을 목록에 추가한다.
    KCmdItem(const char *group, const char *name, const char *usage, const char *desc, KHandler handler);
    // 그룹 소개. 직접 만들지 말고 K_COMMAND_GROUP을 쓴다.
    KCmdItem(const char *group, const char *desc);
    KCmdItem(const KCmdItem &) = delete;
    KCmdItem &operator=(const KCmdItem &) = delete;

    const char *group;
    const char *name;
    const char *usage; // 인자 형식, 인자가 없으면 ""
    const char *desc;
    KHandler handler;         // 그룹 소개면 nullptr
    KCmdItem *next = nullptr; // 다음 명령, 마지막이면 nullptr
};

class KCmd final
{
  public:
    KCmd() = default;
    KCmd(const KCmd &) = delete;
    KCmd &operator=(const KCmd &) = delete;

    static void Register(KCmdItem &item);

    void ProcessChar(char c);

    [[gnu::format(printf, 1, 2)]] static void Printf(const char *format, ...);
    // args에서 단어 하나를 떼어낸다. 남은 단어가 없으면 빈 문자열
    static std::string_view NextWord(std::string_view &args);
    // args에서 정수 하나를 떼어낸다. 정수가 아니거나 범위를 벗어나면 std::nullopt이고 args는 그대로다.
    static std::optional<std::int32_t> NextInt(std::string_view &args, std::int32_t min, std::int32_t max);

  private:
    static void Execute(std::string_view args);

    static inline KCmdItem *first = nullptr;
    static inline KCmdItem *tail = nullptr;

    std::array<char, K_CMD_LINE_SIZE> line{};
    std::size_t lineLength = 0;
    bool isLineOverflow = false;
};
} // namespace KDrone

// 그룹 소개를 등록한다. help에 "<Group> <command> - <Desc>"로 보인다. 그룹마다 한 번 쓰고, 끝에 세미콜론을 붙이지 않는다.
// Debug와 Release 빌드 모두에 들어간다.
#define K_COMMAND_GROUP(Group, Desc) static KDrone::KCmdItem Group_##Group(#Group, Desc);

// 명령을 정의하면서 등록까지 한다. 바로 뒤에 { 본문 }을 쓴다. 입력 형식은 "<Group> <Name> <Usage>"다.
// 본문의 args는 명령 이름 뒤의 나머지 문자열이다. 인자가 잘못되면 false를 반환한다. 그러면 사용법이 출력된다.
// Debug와 Release 빌드 모두에 들어간다.
#define K_RELEASE_COMMAND(Group, Name, Usage, Desc)                                                                    \
    static bool Cmd_##Group##_##Name(std::string_view args);                                                           \
    static KDrone::KCmdItem Item_##Group##_##Name(#Group, #Name, Usage, Desc, Cmd_##Group##_##Name);                   \
    static bool Cmd_##Group##_##Name([[maybe_unused]] std::string_view args)

// Debug 빌드에만 들어간다. Release에서는 등록하지 않으므로 컴파일러가 쓰이지 않는 본문을 지운다.
#ifdef CONFIG_COMPILER_OPTIMIZATION_DEBUG
#define K_COMMAND(Group, Name, Usage, Desc)                                                                            \
    static bool Cmd_##Group##_##Name(std::string_view args);                                                           \
    static KDrone::KCmdItem Item_##Group##_##Name(#Group, #Name, Usage, Desc, Cmd_##Group##_##Name);                   \
    static bool Cmd_##Group##_##Name([[maybe_unused]] std::string_view args)
#else
#define K_COMMAND(Group, Name, Usage, Desc)                                                                            \
    [[maybe_unused]] static bool Cmd_##Group##_##Name([[maybe_unused]] std::string_view args)
#endif
