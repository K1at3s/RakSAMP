// Included at the end of netrpc.cpp: read-only views of the bot state for the window.
UiWarState CollectUiWar() {
    UiWarState war = { g_inZoneWar, -1, "" };
    if(!war.active) return war;
    war.remaining = WarRemainingSeconds();
    if(g_zwWarZone[0]) war.title = std::string("#") + g_zwWarZone;
    if(!g_zwWarTeamLeft.empty() && !g_zwWarTeamRight.empty())
        war.title += (war.title.empty() ? "" : "  ") + GameChatToUtf8((g_zwWarTeamLeft + " vs " + g_zwWarTeamRight).c_str());
    return war;
}

void CollectUiZones(std::vector<UiZoneRow> &rows) {
    rows.clear();
    for(int id = 0; id < g_zoneCount && id < MAX_GANG_ZONES; id++) {
        if(g_zoneMaxX[id] == g_zoneMinX[id]) continue; // the server never created this one
        UiZoneRow row = { id, GameChatToUtf8(g_zoneOwnerName[id]), false, g_zoneFlash[id],
            g_zoneMinX[id], g_zoneMinY[id], g_zoneMaxX[id], g_zoneMaxY[id] };
        row.ours = !g_myGroupName.empty() && !_stricmp(g_zoneOwnerName[id], g_myGroupName.c_str());
        rows.push_back(row);
    }
}

bool CollectUiMembers(std::vector<UiMemberRow> &rows) {
    rows.clear();
    const auto lower = [](std::string name) { for(char &c : name) c = (char)tolower((unsigned char)c); return name; };
    std::map<std::string, int> online; // lower-case name -> player id
    for(int id = 0; id < MAX_PLAYERS; id++)
        if(playerInfo[id].iIsConnected && playerInfo[id].szPlayerName[0]) online[lower(playerInfo[id].szPlayerName)] = id;
    for(int i = 0; i < g_gmCount && i < GM_MAX_MEMBERS; i++) {
        const GmMemberRow &from = g_gmRows[i];
        const auto seen = online.find(lower(from.szName));
        UiMemberRow row = { GameChatToUtf8(from.szName), GameChatToUtf8(from.szRank), GameChatToUtf8(from.szVip),
            GameChatToUtf8(from.szAccount), GameChatToUtf8(from.szLast), seen != online.end() };
        rows.push_back(row);
        if(row.online) online.erase(seen);
    }
    // Members seen in group chat are known before the first collected list.
    for(const auto &entry : online) if(g_knownGroupMembers[entry.second]) {
        const UiMemberRow row = { GameChatToUtf8(playerInfo[entry.second].szPlayerName), "", "", "", "", true };
        rows.push_back(row);
    }
    return g_gmPhase != 0;
}
