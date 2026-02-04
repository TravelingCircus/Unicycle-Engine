#include "test.h"
#include "stdio.h"

Application g_App;

int main(int argc, char* argv[])
{
    printf(ImGui::GetVersion());
    printf(SDL_GetBasePath());
    return 0;
}