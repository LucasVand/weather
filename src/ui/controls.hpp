#pragma once
#include <imgui.h>

namespace Controls {
void configure();
void brand(bool compact);
bool primary(const char* label, float width);
bool inspector(const char* title, bool& open, bool right = false);
bool slider(const char* label, float* value, float low, float high, const char* format,
            ImGuiSliderFlags flags = ImGuiSliderFlags_AlwaysClamp);
bool slider(const char* label, int* value, int low, int high, const char* format,
            ImGuiSliderFlags flags = ImGuiSliderFlags_AlwaysClamp);
void hint(const char* text);
} // namespace Controls
