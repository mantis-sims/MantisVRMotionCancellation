#include "../src/games.h"
#include <cassert>
#include <cstdlib>
using namespace games;
static void put(const std::string& f, const std::string& s) { std::ofstream(f) << s; }
int main() {
    assert(!system("rm -rf /tmp/fs && mkdir -p /tmp/fs/config /tmp/fs/steamapps"));
    put("/tmp/fs/config/steamapps.vrmanifest", "{\"applications\":[{\"app_key\":\"steam.app.244210\"},{\"app_key\":\"steam.app.250820\"},{\"app_key\":\"steam.app.999\"}]}");
    put("/tmp/fs/steamapps/appmanifest_244210.acf", "\"AppState\" { \"name\"\t\"Assetto Corsa\" \"installdir\"\t\"assettocorsa\" }");
    auto lib = steamLibrary("/tmp/fs", '/');
    assert(lib.size() == 1 && lib[0].name == "Assetto Corsa");  // SteamVR and uninstalled games skipped
    Game folder{true, "C:\\Steam\\steamapps\\common\\assettocorsa\\", "Assetto Corsa", "Steam library"};
    Game exe{false, "c:/steam/steamapps/common/AssettoCorsa/acs.exe", "acs", "", "strength=80"};
    Game other{true, "D:\\iRacing\\iRacingSim64DX11.exe", "iRacing"};
    auto all = merge({exe, other}, {folder});
    assert(all.size() == 2 && all[0].name == "Assetto Corsa" && !all[0].use);
    assert(!allowed(all, "C:\\Steam\\steamapps\\common\\assettocorsa\\acs.exe"));
    assert(allowed(all, other.path) && allowed(all, "C:\\new\\game.exe") && !known(all, "C:\\new\\game.exe"));
    assert(save("/tmp/fs/games.txt", all));
    auto back = load("/tmp/fs/games.txt");
    assert(back.size() == 2 && !back[0].use && back[1].path == other.path && back[0].opts == "strength=80");
    assert(nameFor("C:\\S\\steamapps\\common\\Le Mans Ultimate\\bin\\LMU.exe") == "Le Mans Ultimate");
    assert(nameFor("D:\\x\\game.exe") == "game");
    puts("GAME LIST TESTS PASSED");
}
