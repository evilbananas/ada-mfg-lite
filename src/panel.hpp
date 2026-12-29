// Draws the settings tab. Knows nothing about the rest of the addon: it gets the
// text to show in a View and reports what the user changed.
// Include imgui.h, and reshade.hpp in the addon, before this.
#pragma once

#include <string>

namespace panel {

enum class Tone { kPlain, kGood, kProblem };

struct Status {
  std::string text;
  Tone tone = Tone::kPlain;
};

// A setting with a list to pick from.
struct Choice {
  const char* label;
  const char* options;  // separated by zeros, as for ImGui::Combo
  const char* tooltip;
  int value = 0;
  Status status = {};
  bool changed = false;  // set by Draw
};

struct Fact {
  const char* label;
  std::string value;
  Status status = {};
  std::string tooltip = {};
};

struct View {
  Choice multiplier, software_pacing, timing_fix, hud_images;
  Fact frame_generation, streamline;
};

namespace detail {

inline void Text(const Status& status) {
  const ImVec4 good(0.45f, 0.85f, 0.45f, 1.0f), problem(1.0f, 0.70f, 0.25f, 1.0f);
  if (status.tone == Tone::kPlain) {
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
  } else {
    ImGui::PushStyleColor(ImGuiCol_Text, status.tone == Tone::kGood ? good : problem);
  }
  ImGui::TextWrapped("%s", status.text.c_str());
  ImGui::PopStyleColor();
}

// Every section uses the same columns, so the settings and versions line up.
inline bool Begin(const char* title) {
  ImGui::SeparatorText(title);
  if (!ImGui::BeginTable(title, 3)) return false;
  const float unit = ImGui::GetFontSize();
  ImGui::TableSetupColumn("name", ImGuiTableColumnFlags_WidthFixed, 10.0f * unit);
  ImGui::TableSetupColumn("value", ImGuiTableColumnFlags_WidthFixed, 13.0f * unit);
  ImGui::TableSetupColumn("status", ImGuiTableColumnFlags_WidthStretch);
  return true;
}

inline void Tooltip(const char* text) {
  if (*text != '\0' && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", text);
}

inline void Row(Choice& choice) {
  ImGui::PushID(choice.label);
  ImGui::TableNextRow();
  ImGui::TableNextColumn();
  ImGui::AlignTextToFramePadding();
  ImGui::TextUnformatted(choice.label);
  Tooltip(choice.tooltip);
  ImGui::TableNextColumn();
  ImGui::SetNextItemWidth(-1.0f);
  choice.changed = ImGui::Combo("##value", &choice.value, choice.options);
  Tooltip(choice.tooltip);
  ImGui::TableNextColumn();
  ImGui::AlignTextToFramePadding();
  Text(choice.status);
  ImGui::PopID();
}

inline void Row(const Fact& fact) {
  ImGui::TableNextRow();
  ImGui::TableNextColumn();
  ImGui::TextUnformatted(fact.label);
  Tooltip(fact.tooltip.c_str());
  ImGui::TableNextColumn();
  ImGui::TextUnformatted(fact.value.c_str());
  Tooltip(fact.tooltip.c_str());
  ImGui::TableNextColumn();
  Text(fact.status);
  Tooltip(fact.tooltip.c_str());
}

}  // namespace detail

inline void Draw(View& view) {
  if (detail::Begin("General")) {
    detail::Row(view.multiplier);
    ImGui::EndTable();
  }
  ImGui::Spacing();
  if (detail::Begin("Fixes")) {
    detail::Row(view.software_pacing);
    detail::Row(view.timing_fix);
    ImGui::EndTable();
  }
  ImGui::Spacing();
  if (detail::Begin("RenoDX and other HDR mods")) {
    detail::Row(view.hud_images);
    ImGui::EndTable();
  }
  ImGui::Spacing();
  if (detail::Begin("Info")) {
    detail::Row(view.frame_generation);
    detail::Row(view.streamline);
    ImGui::EndTable();
  }
}

}  // namespace panel
