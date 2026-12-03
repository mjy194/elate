#include <windows.h>

#include <cstdlib>

int counter_main(int argc, char **argv);

int WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR, int) {
    return counter_main(__argc, __argv);
}
