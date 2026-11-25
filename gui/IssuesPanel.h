#pragma once

namespace eterproto::gui {

class App;
struct ProtoTab;

// Load issues and range problems of edited cells; clicking one selects its row.
void DrawIssues(App& app, ProtoTab& tab, bool& open);

}
