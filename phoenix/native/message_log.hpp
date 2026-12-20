#pragma once
#include <string>
namespace wess::native::messages {
struct View {
    bool running = false;
    int count = 0;
    std::string status, channel, kind, previous, current;
};
void start();
void stop();
View view(int index);
bool refreshed();
} // namespace wess::native::messages
