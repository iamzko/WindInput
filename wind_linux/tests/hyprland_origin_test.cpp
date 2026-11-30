// Hyprland 原点的纯函数：socket 路径、`j/activewindow` 解析、窗口内坐标判定。

#include "HyprlandOrigin.h"
#include "TestHarness.h"

#include <cstdio>
#include <string>

using namespace windlinux;

namespace {

void testSocketPath()
{
    CASE("socket 路径按 XDG_RUNTIME_DIR 与实例签名拼");
    CHECK_EQ(hyprlandIpcSocketPath("/run/user/1000", "abc_1_2"), 
             std::string("/run/user/1000/hypr/abc_1_2/.socket.sock"));
    CHECK_EQ(hyprlandIpcSocketPath(nullptr, "abc"), std::string());
    CHECK_EQ(hyprlandIpcSocketPath("/run/user/1000", ""), std::string());
    CHECK_EQ(hyprlandIpcSocketPath("", "abc"), std::string());
}

void testParseActiveWindow()
{
    CASE("正常 JSON：取 at / size");
    const std::string json =
        R"({"address":"0x5b1935","mapped":true,"hidden":false,"at":[1924,4],)"
        R"("size":[2552,1390],"workspace":{"id":2},"class":"firefox"})";
    const WindowRect w = parseHyprActiveWindow(json);
    CHECK(w.valid);
    CHECK_EQ(w.x, 1924);
    CHECK_EQ(w.y, 4);
    CHECK_EQ(w.w, 2552);
    CHECK_EQ(w.h, 1390);

    CASE("负坐标（窗口拖出屏幕左侧）照收");
    const WindowRect neg = parseHyprActiveWindow(R"({"at":[-120,40],"size":[800,600]})");
    CHECK(neg.valid);
    CHECK_EQ(neg.x, -120);
    CHECK_EQ(neg.y, 40);

    CASE("无活动窗口（空对象）判无效");
    CHECK(!parseHyprActiveWindow("{}").valid);
    CHECK(!parseHyprActiveWindow("").valid);
    CHECK(!parseHyprActiveWindow("not json").valid);

    CASE("字段缺失判无效");
    CHECK(!parseHyprActiveWindow(R"({"at":[10,20]})").valid);
    CHECK(!parseHyprActiveWindow(R"({"size":[100,100]})").valid);

    CASE("尺寸非正（最小化 / 隐藏窗口）判无效");
    CHECK(!parseHyprActiveWindow(R"({"at":[10,20],"size":[0,0]})").valid);

    CASE("坐标越界判无效（不把候选窗钉到荒处）");
    CHECK(!parseHyprActiveWindow(R"({"at":[10,20],"size":[99999999,600]})").valid);

    CASE("字段乱序、带多余字段也不影响");
    const WindowRect shuffled =
        parseHyprActiveWindow(R"({"size":[300,200],"pid":6949,"at":[5,6],"floating":false})");
    CHECK(shuffled.valid);
    CHECK_EQ(shuffled.x, 5);
    CHECK_EQ(shuffled.w, 300);
}

void testCaretBeforeWindowOrigin()
{
    WindowRect win;
    win.x = 1924;
    win.y = 4;
    win.w = 2552;
    win.h = 1390;
    win.valid = true;

    CASE("窗口内坐标：落在窗口左上之前，判定要补原点");
    CHECK(caretBeforeWindowOrigin(800, 700, win));

    CASE("全局坐标：落在窗口范围内或之后，不动");
    CHECK(!caretBeforeWindowOrigin(2200, 700, win));
    CHECK(!caretBeforeWindowOrigin(1924, 4, win));

    CASE("窗口在原点时两支等价，不必补也不出错");
    WindowRect atOrigin;
    atOrigin.w = 1920;
    atOrigin.h = 1080;
    atOrigin.valid = true;
    CHECK(!caretBeforeWindowOrigin(800, 700, atOrigin));

    CASE("窗口部分在屏幕左侧时，负偏移照判");
    WindowRect offscreen;
    offscreen.x = -200;
    offscreen.y = 0;
    offscreen.w = 800;
    offscreen.h = 600;
    offscreen.valid = true;
    CHECK(!caretBeforeWindowOrigin(100, 100, offscreen));
    CHECK(caretBeforeWindowOrigin(-300, 100, offscreen));

    CASE("无效窗口几何：一律不补");
    CHECK(!caretBeforeWindowOrigin(-1, -1, WindowRect{}));
}

} // namespace

int main()
{
    testSocketPath();
    testParseActiveWindow();
    testCaretBeforeWindowOrigin();
    TEST_MAIN_END();
}
