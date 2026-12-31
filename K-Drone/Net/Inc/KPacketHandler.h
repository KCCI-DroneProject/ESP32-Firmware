#pragma once

namespace KDrone
{
// 받은 패킷을 messageId에 맞는 함수로 넘긴다. 패킷을 추가할 때는 .cpp에 On 함수를 만들고 표에 한 줄 적는다.
class KPacketHandler final
{
  public:
    KPacketHandler() = delete;

    // 기다리지 않고 패킷 하나를 꺼내 처리한다. On 함수도 부른 Task에서 실행되므로 오래 걸리는 일을 하지 않는다.
    // 커맨드가 KCmd를 실행하므로 KCmd::Update와 같은 Task에서 부른다.
    static void ProcessPacket();
};
} // namespace KDrone
