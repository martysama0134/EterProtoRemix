#pragma once

namespace eterproto::gui {

class App;
struct ProtoTab;

// The current row's columns, grouped by the schema's "group" key; each commit is one undo step.
void DrawEditPanel(App& app, ProtoTab& tab);
// Commits a field edit whose widget is no longer active; call before saving or closing.
void FlushEditPanel(App& app);
bool EditPanelEditing();
// Forgets field state that points into the open folder's tabs.
void ResetEditPanel();

}
