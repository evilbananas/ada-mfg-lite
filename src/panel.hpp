// Draws the settings tab. Knows nothing about the rest of the addon: it gets the
// text to show in a View and reports what the user changed.
// Include imgui.h, and reshade.hpp in the addon, before this.
#pragma once

#include <string>
#include <vector>

namespace panel {

enum class Tone { kPlain, kGood, kProblem };

struct Note {
  std::string text;
  Tone tone = Tone::kPlain;
};

// What frame generation is doing, and why or what to do about it.
struct Summary {
  std::string headline, detail;
  Tone tone = Tone::kPlain;
};

struct Fact {
  const char* label;
  std::string value;
  Note note = {};
  std::string tooltip = {};
};

// A setting with a list to pick from.
struct Choice {
  const char* label;
  const char* options;  // separated by zeros, as for ImGui::Combo
  const char* help;     // when to use it, always shown
  const char* tooltip;
  int value = 0;
  Note note = {};        // shown only if it has text
  bool changed = false;  // set by Draw
};

struct View {
  Summary summary;
  std::vector<Fact> facts;
  std::vector<Choice> choices;
  std::string footer;
};

namespace detail {

inline void Text(const std::string& text, const ImVec4& color) {
  ImGui::PushStyleColor(ImGuiCol_Text, color);
  ImGui::TextWrapped("%s", text.c_str());
  ImGui::PopStyleColor();
}

inline ImVec4 Color(Tone tone) {
  switch (tone) {
    case Tone::kGood:    return ImVec4(0.45f, 0.85f, 0.45f, 1.0f);
    case Tone::kProblem: return ImVec4(1.0f, 0.70f, 0.25f, 1.0f);
    default:             return ImGui::GetStyleColorVec4(ImGuiCol_Text);
  }
}

inline ImVec4 Dim() { return ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled); }

inline void Tooltip(const char* text) {
  if (*text != '\0' && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", text);
}

inline void Row(const Fact& fact) {
  ImGui::TableNextRow();
  ImGui::TableNextColumn();
  Text(fact.label, Dim());
  Tooltip(fact.tooltip.c_str());
  ImGui::TableNextColumn();
  ImGui::TextUnformatted(fact.value.c_str());
  Tooltip(fact.tooltip.c_str());
  ImGui::TableNextColumn();
  Text(fact.note.text, Color(fact.note.tone));
  Tooltip(fact.tooltip.c_str());
}

inline void StatusBox(const Summary& summary, const std::vector<Fact>& facts) {
  ImGui::PushStyleColor(ImGuiCol_ChildBg, ImGui::GetStyleColorVec4(ImGuiCol_FrameBg));
  const bool visible = ImGui::BeginChild("Status", ImVec2(0.0f, 0.0f), ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY,
                                         ImGuiWindowFlags_None);
  ImGui::PopStyleColor();
  if (visible) {
    ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 1.5f);
    Text(summary.headline, Color(summary.tone));
    ImGui::PopFont();
    ImGui::TextWrapped("%s", summary.detail.c_str());
    if (!facts.empty()) {
      ImGui::Spacing();
      ImGui::Separator();
      ImGui::Spacing();
      if (ImGui::BeginTable("Facts", 3, ImGuiTableFlags_None, ImVec2(0.0f, 0.0f), 0.0f)) {
        const float unit = ImGui::GetFontSize();
        ImGui::TableSetupColumn("name", ImGuiTableColumnFlags_WidthFixed, 10.0f * unit, 0);
        ImGui::TableSetupColumn("value", ImGuiTableColumnFlags_WidthFixed, 6.0f * unit, 0);
        ImGui::TableSetupColumn("note", ImGuiTableColumnFlags_WidthStretch, 0.0f, 0);
        for (const Fact& fact : facts) Row(fact);
        ImGui::EndTable();
      }
    }
  }
  ImGui::EndChild();
}

inline void Setting(Choice& choice) {
  ImGui::PushID(choice.label);
  ImGui::TextUnformatted(choice.label);
  Tooltip(choice.tooltip);
  const float room = ImGui::GetContentRegionAvail().x, width = 20.0f * ImGui::GetFontSize();
  ImGui::SetNextItemWidth(room < width ? room : width);
  choice.changed = ImGui::Combo("##value", &choice.value, choice.options);
  Tooltip(choice.tooltip);
  if (!choice.note.text.empty()) Text(choice.note.text, Color(choice.note.tone));
  Text(choice.help, Dim());
  ImGui::PopID();
}

}  // namespace detail

inline void Draw(View& view) {
  detail::StatusBox(view.summary, view.facts);
  if (!view.choices.empty()) {
    ImGui::Spacing();
    ImGui::SeparatorText("Settings");
    for (Choice& choice : view.choices) {
      detail::Setting(choice);
      ImGui::Spacing();
      ImGui::Spacing();
    }
  }
  detail::Text(view.footer, detail::Dim());
}

}  // namespace panel
