#pragma once

namespace eterproto::gui {

class App;
struct ProtoTab;

// The rows of one proto: clipped, sortable, columns hideable and reorderable (kept in imgui.ini).
void DrawGrid(App& app, ProtoTab& tab);

// Search, vnum/level ranges, enum dropdowns, "changed only" and the Where line.
void DrawFilterBar(App& app, ProtoTab& tab);

// Display columns, then the row order for the current sort.
void SortView(const App& app, ProtoTab& tab);

}
