// A light SteamWorks stub. A recomp has no Steam client, and Steam's CEG
// runtime cannot run either, so the stub reports an initialized, empty Steam
// session: titles whose own startup guard requires SteamAPI_Init to succeed
// proceed, while the flat interface getters return null until a title needs
// them backed by real shims.
#include "../runtime/imports.h"

namespace {

// (app_id): false - do not restart through Steam, continue in place.
void restart_if_necessary(X86 *c) {
    set_eax(c, 0);
}
void api_init(X86 *c) {
    set_eax(c, 1);
}
void api_shutdown(X86 *c) {
    set_eax(c, 0);
}
void no_op(X86 *c) {}
// SteamUser, SteamUtils, SteamFriends, SteamUserStats, SteamRemoteStorage.
void interface_null(X86 *c) {
    set_eax(c, 0);
}

// Steam's flat API is cdecl: its callers clean the stack (`add esp, 4` after
// a call with one argument, 8 after two), so a shim that popped its arguments
// would skew it by that much per call. Zero-argument entries pop only the
// return address either way.
const ImportShim shims[] = {
    {"steam_api.dll", "SteamAPI_RestartAppIfNecessary", ARGC_CDECL, restart_if_necessary},
    {"steam_api.dll", "SteamAPI_Init", 0, api_init},
    {"steam_api.dll", "SteamAPI_Shutdown", 0, api_shutdown},
    {"steam_api.dll", "SteamAPI_RunCallbacks", 0, no_op},
    {"steam_api.dll", "SteamAPI_RegisterCallback", ARGC_CDECL, no_op},
    {"steam_api.dll", "SteamAPI_UnregisterCallback", ARGC_CDECL, no_op},
    // (callback, apicall): the 64-bit API call handle takes two dwords.
    {"steam_api.dll", "SteamAPI_RegisterCallResult", ARGC_CDECL, no_op},
    {"steam_api.dll", "SteamAPI_UnregisterCallResult", ARGC_CDECL, no_op},
    {"steam_api.dll", "SteamUser", 0, interface_null},
    {"steam_api.dll", "SteamUtils", 0, interface_null},
    {"steam_api.dll", "SteamFriends", 0, interface_null},
    {"steam_api.dll", "SteamUserStats", 0, interface_null},
    {"steam_api.dll", "SteamRemoteStorage", 0, interface_null},
};

} // namespace

void steam_api_register() {
    imports_register(shims, sizeof shims / sizeof shims[0]);
}
