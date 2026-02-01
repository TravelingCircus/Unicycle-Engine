#include "test.h"
#include "stdio.h"

int main(int argc, char* argv[])
{
    printf(ImGui::GetVersion());
    printf(SDL_GetBasePath());
    return 0;
}