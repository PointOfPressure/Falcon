#pragma once

// Android only: what the game needs from the app around it, beyond what the GLFW calls cover (src/platform/android/glfw_android.cpp).

#include <functional>
#include <string>

struct ANativeWindow;

namespace falcon::android {

enum class Touch { Down, Move, Up };

// ---- called by the app (Java, through android/native/game_jni.cpp), from its own thread ----

// The surface the game draws on, or null when it is taken away. The window reference is handed over. Taking it away waits (briefly) until the game
// thread has let go of it.
void setSurface(ANativeWindow* window);
void pushTouch(Touch phase, int finger, double x, double y);  // in surface pixels
void pushKey(int glfwKey, bool down, int glfwMods);
void pushChar(unsigned int codePoint);
void requestClose();

// What the game asks of the app. Set once, before the game starts.
struct Host {
    std::function<void(bool)> showKeyboard;
    std::function<void(const std::string&)> openUrl;
    std::function<void(const std::string&)> setClipboard;
    std::function<std::string()> getClipboard;
    std::function<void(const std::string&)> showError;
};
void setHost(Host host);

// ---- called by the game ----

// Which surface the app has handed over: it counts up each time one is given or taken away, so a Vulkan surface made before knows it is stale.
[[nodiscard]] unsigned surfaceGeneration();
[[nodiscard]] bool hasSurface();

void setTouchHandler(std::function<void(int phase, int finger, double x, double y)> handler);  // phase: a Touch
void showKeyboard(bool show);
void openUrl(const std::string& url);
void showError(const std::string& message);

}  // namespace falcon::android
