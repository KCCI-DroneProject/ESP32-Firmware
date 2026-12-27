#include "KCmd.h"
#include "KNetworkManager.h"

namespace KDrone
{
static KCmdItem netGroup("net", "Wi-Fi connection");

K_RELEASE_COMMAND(net, status, "", "print Wi-Fi and IP state")
{
    const KNetworkManager &manager = KNetworkManager::GetInstance();
    KCmd::Printf("wifi=%s ip=%s\n", manager.IsWIFIConnected() ? "connected" : "disconnected",
                 manager.IsIPReady() ? "ready" : "none");
    return true;
}

K_RELEASE_COMMAND(net, disconnect, "", "drop Wi-Fi to test auto reconnect")
{
    const esp_err_t result = KNetworkManager::GetInstance().WIFIDisconnect();
    KCmd::Printf("wifi disconnect: %s\n", esp_err_to_name(result));
    return true;
}
} // namespace KDrone
