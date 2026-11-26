#pragma once

namespace eterproto::gui {

class App;
struct ProtoTab;

// The rows of one proto: clipped, sortable, columns hideable and reorderable (kept in imgui.ini). Cells are edited in
// place: double-click, F2, Enter or typing; enum, subtype and flags cells have a list under their arrow.
void DrawGrid(App& app, ProtoTab& tab);
// Commits a cell edit whose field is gone (row scrolled away, tab switched); call at the end of the frame.
void FlushGridEdit(App& app);
bool GridEditing();
// Forgets the edited cell; call when the tabs change.
void ResetGridEdit();

// Search, vnum/level ranges, enum dropdowns, "changed only" and the Where line.
void DrawFilterBar(App& app, ProtoTab& tab);

// Display columns, then the row order for the current sort.
void SortView(const App& app, ProtoTab& tab);

}
