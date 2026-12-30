#ifndef UI_PANELS_H
#define UI_PANELS_H
#include <string>
#include <vector>

// What the zone and member windows show. Filled on the game thread, all text is UTF-8.
struct UiZoneRow { int id; std::string owner; bool ours, flashing; float minX, minY, maxX, maxY; };
struct UiMemberRow { std::string name, rank, vip, account, lastActive; bool online; };
struct UiWarState { bool active; int remaining; std::string title; }; // remaining: seconds, -1 = unknown

UiWarState CollectUiWar();
void CollectUiZones(std::vector<UiZoneRow> &rows);
bool CollectUiMembers(std::vector<UiMemberRow> &rows); // true while the full list is being collected
#endif
