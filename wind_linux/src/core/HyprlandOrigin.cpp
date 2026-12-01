// Hyprland 活动窗口原点：解析 `j/activewindow` 与一条 UDS 往返。不依赖 Fcitx5，单测直接编。
#include "HyprlandOrigin.h"

#include <sys/socket.h>
#include <sys/time.h>
#include <sys/un.h>
#include <unistd.h>

#include <cstdlib>
#include <cstring>

namespace windlinux {

namespace {

/// 坐标绝对值上限。Hyprland 给的 at/size 是逻辑像素，十万已经远超任何真实桌面；
/// 越界（解析错位、字段串味）当失败，宁可让调用方退回原样发送。
constexpr long kMaxCoord = 100000;

/// 从 `i` 处读一个十进制整数（可带负号），成功时 `i` 移到数字之后。
bool readInt(const std::string& s, size_t& i, int& out)
{
    while (i < s.size() && (s[i] == ' ' || s[i] == '\t' || s[i] == '\n' || s[i] == '\r')) {
        ++i;
    }
    bool negative = false;
    if (i < s.size() && s[i] == '-') {
        negative = true;
        ++i;
    }
    long value = 0;
    bool any = false;
    while (i < s.size() && s[i] >= '0' && s[i] <= '9') {
        value = value * 10 + (s[i] - '0');
        if (value > kMaxCoord) {
            return false;
        }
        any = true;
        ++i;
    }
    if (!any) {
        return false;
    }
    out = int(negative ? -value : value);
    return true;
}

/// 取 `"key": [a, b]`。字段缺失或不是二元数组一律失败。
bool readPair(const std::string& json, const char* key, int& first, int& second)
{
    const std::string needle = std::string("\"") + key + "\":";
    const size_t at = json.find(needle);
    if (at == std::string::npos) {
        return false;
    }
    size_t i = at + needle.size();
    while (i < json.size() && (json[i] == ' ' || json[i] == '\t')) {
        ++i;
    }
    if (i >= json.size() || json[i] != '[') {
        return false;
    }
    ++i;
    if (!readInt(json, i, first)) {
        return false;
    }
    while (i < json.size() && (json[i] == ' ' || json[i] == '\t' || json[i] == ',')) {
        ++i;
    }
    if (!readInt(json, i, second)) {
        return false;
    }
    return true;
}

} // namespace

std::string hyprlandIpcSocketPath(const char* runtimeDir, const char* signature)
{
    if (!runtimeDir || !*runtimeDir || !signature || !*signature) {
        return {};
    }
    return std::string(runtimeDir) + "/hypr/" + signature + "/.socket.sock";
}

WindowRect parseHyprActiveWindow(const std::string& json)
{
    WindowRect win;
    int x = 0;
    int y = 0;
    int w = 0;
    int h = 0;
    if (!readPair(json, "at", x, y) || !readPair(json, "size", w, h)) {
        return win;
    }
    // 空工作区时 `j/activewindow` 是 `{}`，already 在 readPair 里落空；尺寸非正也不可信。
    if (w <= 0 || h <= 0) {
        return win;
    }
    win.x = x;
    win.y = y;
    win.w = w;
    win.h = h;
    // class 用于确认窗口与上报 caret 的 IC 是同一个应用；取不到就留空，调用方按不匹配处理。
    // 注意 Hyprland 的 JSON 是 `"class": "xxx"`（冒号后有空格），不能直接找 `"class":"`。
    if (const auto key = json.find("\"class\""); key != std::string::npos)
    {
        if (const auto colon = json.find(':', key); colon != std::string::npos)
        {
            if (const auto begin = json.find('"', colon); begin != std::string::npos)
            {
                if (const auto end = json.find('"', begin + 1); end != std::string::npos)
                {
                    win.cls = json.substr(begin + 1, end - begin - 1);
                }
            }
        }
    }
    win.valid = true;
    return win;
}

bool caretBeforeWindowOrigin(int left, int top, const WindowRect& win)
{
    if (!win.valid) {
        return false;
    }
    // 全局坐标不可能落在窗口左上角之前；落在之前只能是「窗口内坐标」。
    // 落在窗口范围内的那半截与全局坐标重叠，判不出，保持原样（不猜）。
    return left < win.x || top < win.y;
}

WindowRect queryHyprActiveWindow(int timeoutMs)
{
    const std::string path = hyprlandIpcSocketPath(std::getenv("XDG_RUNTIME_DIR"),
                                                   std::getenv("HYPRLAND_INSTANCE_SIGNATURE"));
    if (path.empty()) {
        return {};
    }
    sockaddr_un addr{};
    if (path.size() >= sizeof(addr.sun_path)) {
        return {};
    }
    addr.sun_family = AF_UNIX;
    std::memcpy(addr.sun_path, path.c_str(), path.size());

    const int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) {
        return {};
    }
    const int ms = timeoutMs > 0 ? timeoutMs : 1;
    timeval tv{};
    tv.tv_sec = ms / 1000;
    tv.tv_usec = (ms % 1000) * 1000;
    ::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    ::setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
    if (::connect(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
        ::close(fd);
        return {};
    }
    // Hyprland 读到 EOF 才处理请求，写完要 shutdown 写端，否则一直等。
    const char request[] = "j/activewindow";
    const ssize_t sent = ::send(fd, request, sizeof(request) - 1, MSG_NOSIGNAL);
    ::shutdown(fd, SHUT_WR);
    std::string buf;
    if (sent > 0) {
        char chunk[2048];
        // 响应是单行 JSON（几百字节）；上界 8 次读 = 16KB，异常时长响应也不至于卡住主线程。
        for (int i = 0; i < 8; ++i) {
            const ssize_t n = ::recv(fd, chunk, sizeof(chunk), 0);
            if (n <= 0) {
                break;
            }
            buf.append(chunk, size_t(n));
        }
    }
    ::close(fd);
    return parseHyprActiveWindow(buf);
}

} // namespace windlinux
