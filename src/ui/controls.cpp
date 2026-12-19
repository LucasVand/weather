#include "controls.hpp"
#include <algorithm>
#include <filesystem>

namespace Controls {
namespace {
constexpr ImVec4 mint{0.40f, 0.90f, 0.78f, 1};
constexpr ImVec4 ink{0.055f, 0.085f, 0.12f, 1};
}

void configure() {
  auto& io = ImGui::GetIO();
  io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
  io.ConfigNavCaptureKeyboard = false;
  const char* face = "/System/Library/Fonts/Supplemental/Arial.ttf";
  if (io.Fonts->Fonts.empty() && std::filesystem::exists(face)) {
    ImFontConfig config;
    config.RasterizerDensity = 2;
    io.Fonts->AddFontFromFileTTF(face, 16, &config);
  }
  auto& s = ImGui::GetStyle();
  s.WindowRounding = 12;
  s.PopupRounding = 9;
  s.FrameRounding = s.GrabRounding = 6;
  s.WindowPadding = {16, 14};
  s.ItemSpacing = {9, 7};
  s.FramePadding = {9, 6};
  s.ScrollbarSize = 10;
  s.GrabMinSize = 7;
  s.WindowTitleAlign = {0.05f, 0.5f};
  s.WindowMenuButtonPosition = ImGuiDir_None;
  auto* c = s.Colors;
  c[ImGuiCol_MenuBarBg] = ink;
  c[ImGuiCol_WindowBg] = c[ImGuiCol_PopupBg] = {0.08f, 0.115f, 0.16f, 0.99f};
  c[ImGuiCol_TitleBg] = c[ImGuiCol_TitleBgActive] = {0.12f, 0.18f, 0.23f, 1};
  c[ImGuiCol_TextDisabled] = {0.68f, 0.75f, 0.81f, 1};
  c[ImGuiCol_Border] = c[ImGuiCol_Separator] = {0.29f, 0.37f, 0.43f, 0.6f};
  c[ImGuiCol_FrameBg] = c[ImGuiCol_Tab] = {0.15f, 0.21f, 0.27f, 1};
  c[ImGuiCol_Button] = c[ImGuiCol_FrameBgHovered] = {0.20f, 0.29f, 0.36f, 1};
  c[ImGuiCol_CheckMark] = c[ImGuiCol_TabSelectedOverline] = c[ImGuiCol_NavCursor] = mint;
  c[ImGuiCol_SliderGrab] = c[ImGuiCol_SliderGrabActive] = {0.12f, 0.44f, 0.41f, 1};
  for (auto index : {ImGuiCol_Header, ImGuiCol_HeaderActive, ImGuiCol_HeaderHovered,
                     ImGuiCol_ButtonHovered, ImGuiCol_ButtonActive, ImGuiCol_TabSelected,
                     ImGuiCol_TabHovered, ImGuiCol_FrameBgActive})
    c[index] = {0.11f, 0.36f, 0.37f, 1};
}

bool primary(const char* label, float width) {
  ImGui::PushStyleColor(ImGuiCol_Text, ink);
  ImGui::PushStyleColor(ImGuiCol_Button, mint);
  ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4{0.60f, 1, 0.89f, 1});
  ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4{0.32f, 0.77f, 0.67f, 1});
  bool clicked = ImGui::Button(label, {width, 0});
  ImGui::PopStyleColor(4);
  return clicked;
}

void hint(const char* text) {
  if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
    ImGui::SetTooltip("%s", text);
}

template <class T>
bool field(const char* label, ImGuiDataType type, T* value, T low, T high,
           const char* format, ImGuiSliderFlags flags) {
  ImGui::PushID(label);
  float labelX = ImGui::GetCursorPosX();
  ImGui::AlignTextToFramePadding();
  ImGui::TextUnformatted(label);
  ImGui::SameLine(labelX + 144);
  constexpr float readout = 78;
  auto start = ImGui::GetCursorScreenPos();
  float width = ImGui::GetContentRegionAvail().x - readout - ImGui::GetStyle().ItemSpacing.x;
  float y = start.y + ImGui::GetFrameHeight() / 2;
  auto* draw = ImGui::GetWindowDrawList();
  draw->AddLine({start.x, y}, {start.x + width, y}, IM_COL32(116, 143, 160, 255), 3);
  ImGui::SetNextItemWidth(width);
  ImGui::PushStyleVar(ImGuiStyleVar_GrabMinSize, 10);
  ImGui::PushStyleColor(ImGuiCol_FrameBg, IM_COL32_BLACK_TRANS);
  ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, IM_COL32(100, 220, 195, 32));
  ImGui::PushStyleColor(ImGuiCol_FrameBgActive, IM_COL32(100, 220, 195, 50));
  ImGui::PushStyleColor(ImGuiCol_SliderGrab, mint);
  ImGui::PushStyleColor(ImGuiCol_SliderGrabActive, mint);
  ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32_BLACK_TRANS);
  bool edited = ImGui::SliderScalar("##track", type, value, &low, &high, format,
                                    flags | ImGuiSliderFlags_NoInput);
  ImGui::PopStyleColor(6);
  ImGui::PopStyleVar();
  ImGui::SameLine();
  ImGui::SetNextItemWidth(readout);
  edited |= ImGui::DragScalar("##value", type, value, float(high - low) / 300,
                              &low, &high, format, flags);
  hint("Drag to adjust or double-click to type");
  ImGui::PopID();
  return edited;
}

bool slider(const char* label, float* value, float low, float high, const char* format,
            ImGuiSliderFlags flags) {
  return field(label, ImGuiDataType_Float, value, low, high, format, flags);
}

bool slider(const char* label, int* value, int low, int high, const char* format,
            ImGuiSliderFlags flags) {
  return field(label, ImGuiDataType_S32, value, low, high, format, flags);
}
} // namespace Controls
