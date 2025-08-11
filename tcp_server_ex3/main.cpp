#include "WebServer.h"

int main() {
    try {
        WebServer server;
        server.run();
    }
    catch (const exception& e) {
        cerr << "Fatal: " << e.what() << endl;
    }
    return 0;
}
