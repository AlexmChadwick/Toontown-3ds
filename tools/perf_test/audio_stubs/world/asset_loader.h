#pragma once
namespace tt::world {
using LoadTicket = unsigned;
constexpr LoadTicket kNoTicket = 0;
enum class LoadStatus { Pending };
struct AssetLoader {
    static LoadTicket requestOpen(const char*) { return kNoTicket; }
    static LoadStatus poll(LoadTicket) { return LoadStatus::Pending; }
    static int takeOpen(LoadTicket) { return -1; }
    static void cancel(LoadTicket) {}
};
}
