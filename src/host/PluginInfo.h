#pragma once

#include <imgui.h>
#include <reshade.hpp>

namespace GamePatchInfo
{
    constexpr const char *PROJECT_URL = "https://github.com/v4806/GamePatch";

    inline void draw_details()
    {
        ImGui::SeparatorText("项目信息");
        ImGui::TextUnformatted("项目地址：");
        ImGui::SameLine();
        ImGui::TextLinkOpenURL(PROJECT_URL, PROJECT_URL);
        ImGui::TextWrapped("可自行拉取项目源码进行开发，添加更多游戏支持。");
        ImGui::TextUnformatted("支持模式：DirectX 11");
        ImGui::TextWrapped("支持游戏列表：《绝区零》、《蓝色星原》、《明日方舟：终末地》");
    }
}
