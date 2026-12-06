#pragma once
// The game's side of the Bunker pane. bunker-window listens on the socket the
// launcher names in REINCOMP_VIEW_SOCKET; lines go both ways:
//   game -> window: toggle | screen W H | page JSON | pad JSON
//   window -> game: visible 0|1 | event ID@EVENT@PAYLOAD | status JSON | keys 0|1 | escape
// The pane and the game's pages are in the game's window and take the keyboard as WebView2 does on Windows:
// `keys 1` while they have it (the game is still the window in use, though Unity sees no keys), and
// `escape` for Escape pressed in a page, which hands the keyboard back: the game's Back.
// Everything here runs on Unity's main thread, once a frame, and never blocks.
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <string>
#include <string_view>
#include <utility>
#include <fcntl.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

struct BunkerViewPort {
    virtual ~BunkerViewPort()=default;
    // Sends one line; false when the window is not there.
    virtual bool send(std::string_view line)=0;
    // Reads what has arrived and returns whether the pane covers the game.
    virtual bool poll()=0;
    // After poll: whether the pane or a page has the keyboard, and whether Escape was pressed in a page since the last take.
    virtual bool hasKeys() const { return false; }
    virtual bool takeEscape() { return false; }
};

class BunkerViewLink : public BunkerViewPort {
    std::string path,in,out;
    int fd=-1,wait=0;
    bool covered=false,keys=false,escaped=false;

    void drop() {
        if (fd>=0) close(fd);
        fd=-1; in.clear(); out.clear();
        covered=false;  // A window that went away covers nothing.
        keys=escaped=false;
        wait=120;       // Frames before the next attempt.
    }
    bool connected() {
        if (fd>=0) return true;
        if (path.empty() || path.size()>=sizeof(sockaddr_un::sun_path)) return false;
        if (wait>0) { --wait; return false; }
        fd=socket(AF_UNIX,SOCK_STREAM|SOCK_CLOEXEC|SOCK_NONBLOCK,0);
        if (fd<0) { wait=120; return false; }
        sockaddr_un address{};
        address.sun_family=AF_UNIX;
        std::memcpy(address.sun_path,path.data(),path.size());
        // A local stream socket connects at once or not at all.
        if (connect(fd,reinterpret_cast<sockaddr *>(&address),sizeof address)) { drop(); return false; }
        return true;
    }
    void flush() {
        while (fd>=0 && !out.empty()) {
            auto n=::send(fd,out.data(),out.size(),MSG_NOSIGNAL);
            if (n>0) out.erase(0,size_t(n));
            else if (n<0 && (errno==EAGAIN || errno==EWOULDBLOCK)) break;
            else if (n<0 && errno==EINTR) continue;
            else drop();
        }
    }
public:
    std::deque<std::string> events,statuses;

    explicit BunkerViewLink(std::string socket) : path(std::move(socket)) {}
    static std::string fromEnvironment() {
        const char *value=std::getenv("REINCOMP_VIEW_SOCKET");
        return value ? value : "";
    }
    bool send(std::string_view line) override {
        if (!connected()) return false;
        // A window that stopped reading must not grow the game's memory.
        if (out.size()>(1u<<20)) { drop(); return false; }
        out.append(line); out.push_back('\n');
        flush();
        return fd>=0;
    }
    bool poll() override {
        if (!connected()) return false;
        flush();
        char buffer[4096];
        while (fd>=0) {
            auto n=recv(fd,buffer,sizeof buffer,0);
            if (n>0) in.append(buffer,size_t(n));
            else if (n<0 && (errno==EAGAIN || errno==EWOULDBLOCK)) break;
            else if (n<0 && errno==EINTR) continue;
            else { drop(); return false; }
        }
        for (size_t end; (end=in.find('\n'))!=std::string::npos; in.erase(0,end+1)) {
            std::string_view line(in.data(),end);
            if (line=="visible 1") covered=true;
            else if (line=="visible 0") covered=false;
            else if (line=="keys 1") keys=true;
            else if (line=="keys 0") keys=false;
            else if (line=="escape") escaped=true;
            else if (line.substr(0,6)=="event ") events.emplace_back(line.substr(6));
            else if (line.substr(0,7)=="status ") statuses.emplace_back(line.substr(7));
        }
        return covered;
    }
    bool hasKeys() const override { return keys; }
    bool takeEscape() override { return std::exchange(escaped,false); }
};
