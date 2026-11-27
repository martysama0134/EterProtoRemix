#pragma once

#include "ConditionBuilderView.h"
#include "Statement.h"
#include "StatementText.h"

#include <eterproto/Model.h>

#include <cstddef>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace eterproto::gui {

class App;
struct ProtoTab;

// Form (A) builds a statement into the box (B); both share one preview, and nothing changes until Apply.
class MassUpdate
{
public:
    void Draw(App& app, bool& open);
    // Forget everything that points into the open folder's tabs; called when a folder is (re)opened.
    void Reset();

private:
    enum class Scope
    {
        Filtered,
        Selected,
    };

    void ResetForm(const ProtoTab& tab);
    void BuildStatement(const ProtoTab& tab);
    void Recompute(App& app);
    void DrawForm(App& app, ProtoTab& tab);
    void DrawStatement(App& app);
    void DrawPreview(App& app);

    const Proto* formProto_ = nullptr;
    app::Form form_;
    char value_[64] = "1.3";
    Scope scope_ = Scope::Filtered;
    bool formDriven_ = true;
    std::string builtFrom_;          // filter condition the form statement was built with

    char statement_[2048] = {};
    BuilderState where_;             // the "Where..." builder, added to the statement's WHERE
    std::string computedFor_;
    std::size_t computedVersion_ = static_cast<std::size_t>(-1);
    std::size_t computedSelection_ = 0;
    ProtoTab* target_ = nullptr;
    std::optional<app::Update> update_;
    std::optional<app::Preview> preview_;
    std::string status_;
    bool error_ = false;
    std::vector<std::pair<std::size_t, std::vector<std::size_t>>> rows_;   // table row -> indexes into preview changes
    std::vector<std::size_t> columns_;                                      // assigned columns, in statement order
};

}
