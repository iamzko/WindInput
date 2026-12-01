// Hyprland Wayland 光标：查活动窗口原点，补「窗口内坐标」。纯逻辑 + 一条 IPC，不碰 Fcitx5。
//
// 背景：Wayland 客户端报的光标矩形有两个流派——Ozone 系（Chromium）报的已是全局坐标，
// Gecko 系（Firefox / Zen / Floorp）报的是窗口内坐标。合成器不给窗口原点，GNOME 靠 Shell
// 扩展、KDE 靠 kdeglobals，Hyprland 两者都没有。于是候选窗把「窗口内 x」直接当绝对 x 用，
// 窗口不在原点时整块偏一个窗口 x。判据与实测见 docs/design/linux-port.md §7.14。
#pragma once

#include <string>

namespace windlinux {

/// 活动窗口的几何（Hyprland 逻辑坐标、左上原点，与 caret 矩形同一坐标系）。
struct WindowRect {
    int x = 0;
    int y = 0;
    int w = 0;
    int h = 0;
    bool valid = false;
    /// `j/activewindow` 的 `class`，用来确认这个窗口与上报 caret 的 IC 是同一个应用；
    /// 切窗口瞬间它会先返回旧窗口，不校验就会按旧窗口原点平移（候选窗飞出屏幕）。
    std::string cls;
};

/// `$XDG_RUNTIME_DIR/hypr/<signature>/.socket.sock`。任一环境变量缺失返回空串。
std::string hyprlandIpcSocketPath(const char* runtimeDir, const char* signature);

/// 解析 `j/activewindow` 的 JSON：取 `at` 与 `size`。空串、`{}`、字段缺失、数字不合理
/// （绝对值 > 100000）一律 `valid=false`——宁可不补，也别把候选窗钉到别处。
WindowRect parseHyprActiveWindow(const std::string& json);

/// 客户端报的是不是窗口内坐标。判据只取「绝不可能是全局坐标」的一半：
/// 全局坐标必落在窗口左上之后（`left >= win.x`），凡是落在它之前的只能是窗口内坐标。
/// 另一半（窗口内坐标正好落在窗口右半）与全局坐标重叠，判不出就保持原样，不猜。
/// 窗口恰在原点时两支等价，误判无副作用。
bool caretBeforeWindowOrigin(int left, int top, const WindowRect& win);

/// 走 IPC 取活动窗口几何。`timeoutMs` 是单次收发上限；连接 / 超时 / 解析任何一步失败都返回
/// `valid=false`（调用方退回原样发送，不引入新的失败面）。
WindowRect queryHyprActiveWindow(int timeoutMs);

} // namespace windlinux
